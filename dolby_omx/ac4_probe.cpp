#include <dlfcn.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <OMX_Audio.h>
#include <OMX_Component.h>
#include <OMX_Core.h>
#include <media/hardware/OMXPluginBase.h>

static volatile int g_empty_done = 0;
static volatile int g_fill_done = 0;
static volatile int g_state = 0;
static volatile int g_port_disabled = 0;
static volatile int g_port_enabled = 0;
static volatile int g_port_changed = 0;

static OMX_ERRORTYPE onEvent(OMX_HANDLETYPE, OMX_PTR, OMX_EVENTTYPE ev,
                             OMX_U32 d1, OMX_U32 d2, OMX_PTR) {
    printf("[OMX Event] ev=%d d1=0x%x d2=0x%x\n", (int)ev, d1, d2);
    fflush(stdout);
    if (ev == OMX_EventCmdComplete && d1 == OMX_CommandStateSet) g_state = (int)d2;
    if (ev == OMX_EventCmdComplete && d1 == OMX_CommandPortDisable && d2 == 1) g_port_disabled = 1;
    if (ev == OMX_EventCmdComplete && d1 == OMX_CommandPortEnable && d2 == 1) g_port_enabled = 1;
    if (ev == OMX_EventPortSettingsChanged) g_port_changed++;
    return OMX_ErrorNone;
}

static OMX_ERRORTYPE onEmptyDone(OMX_HANDLETYPE, OMX_PTR, OMX_BUFFERHEADERTYPE* buf) {
    g_empty_done++;
    buf->pAppPrivate = (OMX_PTR)1;
    return OMX_ErrorNone;
}

static OMX_ERRORTYPE onFillDone(OMX_HANDLETYPE, OMX_PTR, OMX_BUFFERHEADERTYPE* buf) {
    g_fill_done++;
    const int16_t* pcm = (const int16_t*)(buf->pBuffer + buf->nOffset);
    uint32_t nsamp = buf->nFilledLen / 2;
    uint32_t nonzero = 0;
    int32_t peak = 0;
    for (uint32_t i = 0; i < nsamp; ++i) {
        if (pcm[i] != 0) nonzero++;
        int32_t v = pcm[i] < 0 ? -pcm[i] : pcm[i];
        if (v > peak) peak = v;
    }
    printf("[FillDone #%d] len=%u ts=%lld flags=0x%x nonzero=%u/%u peak=%d s0..7=%d,%d,%d,%d,%d,%d,%d,%d\n",
           g_fill_done, buf->nFilledLen, (long long)buf->nTimeStamp, buf->nFlags,
           nonzero, nsamp, peak,
           nsamp > 0 ? pcm[0] : 0, nsamp > 1 ? pcm[1] : 0,
           nsamp > 2 ? pcm[2] : 0, nsamp > 3 ? pcm[3] : 0,
           nsamp > 4 ? pcm[4] : 0, nsamp > 5 ? pcm[5] : 0,
           nsamp > 6 ? pcm[6] : 0, nsamp > 7 ? pcm[7] : 0);
    fflush(stdout);
    buf->nFilledLen = 0;
    buf->pAppPrivate = (OMX_PTR)1;
    return OMX_ErrorNone;
}

int main(int argc, char** argv) {
    const char* path = argc > 1 ? argv[1] : "/data/local/tmp/ac4_frames.bin";
    FILE* fp = fopen(path, "rb");
    if (!fp) { perror("fopen"); return 1; }

    void* h_plug = dlopen("/odm/lib64/libstagefright_softomx_plugin.so", RTLD_NOW | RTLD_GLOBAL);
    if (!h_plug) { printf("dlopen plugin failed: %s\n", dlerror()); return 1; }
    typedef android::OMXPluginBase* (*CreateFn)();
    CreateFn createPlugin = (CreateFn)dlsym(h_plug, "createOMXPlugin");
    android::OMXPluginBase* plugin = createPlugin();

    OMX_CALLBACKTYPE cbs = {onEvent, onEmptyDone, onFillDone};
    OMX_COMPONENTTYPE* comp = nullptr;
    OMX_ERRORTYPE err = plugin->makeComponentInstance("OMX.dolby.ac4.decoder", &cbs, nullptr, &comp);
    printf("makeComponentInstance err=0x%x comp=%p\n", err, comp);
    if (err != OMX_ErrorNone || !comp) return 1;

    OMX_PARAM_PORTDEFINITIONTYPE inDef{}, outDef{};
    inDef.nSize = sizeof(inDef); inDef.nPortIndex = 0;
    outDef.nSize = sizeof(outDef); outDef.nPortIndex = 1;
    comp->GetParameter(comp, OMX_IndexParamPortDefinition, &inDef);
    comp->GetParameter(comp, OMX_IndexParamPortDefinition, &outDef);
    printf("Port0 count=%u size=%u | Port1 count=%u size=%u\n",
           inDef.nBufferCountActual, inDef.nBufferSize,
           outDef.nBufferCountActual, outDef.nBufferSize);

    comp->SendCommand(comp, OMX_CommandStateSet, OMX_StateIdle, nullptr);
    OMX_BUFFERHEADERTYPE* inHdrs[8]{};
    OMX_BUFFERHEADERTYPE* outHdrs[8]{};
    uint8_t* outMem[8]{};
    for (uint32_t i = 0; i < inDef.nBufferCountActual && i < 8; ++i) {
        uint8_t* p = (uint8_t*)malloc(inDef.nBufferSize);
        comp->UseBuffer(comp, &inHdrs[i], 0, (OMX_PTR)1, inDef.nBufferSize, p);
    }
    for (uint32_t i = 0; i < outDef.nBufferCountActual && i < 8; ++i) {
        outMem[i] = (uint8_t*)malloc(outDef.nBufferSize);
        comp->UseBuffer(comp, &outHdrs[i], 1, (OMX_PTR)1, outDef.nBufferSize, outMem[i]);
    }
    for (int t = 0; t < 100 && g_state != OMX_StateIdle; ++t) usleep(10000);

    comp->SendCommand(comp, OMX_CommandStateSet, OMX_StateExecuting, nullptr);
    for (int t = 0; t < 100 && g_state != OMX_StateExecuting; ++t) usleep(10000);

    for (uint32_t i = 0; i < outDef.nBufferCountActual && i < 8; ++i) {
        outHdrs[i]->pAppPrivate = (OMX_PTR)0;
        comp->FillThisBuffer(comp, outHdrs[i]);
    }

    uint32_t nframes = 0;
    fread(&nframes, 4, 1, fp);
    printf("Feeding %u frames...\n", nframes);
    int reconf_handled = 0;
    for (uint32_t f = 0; f < nframes; ++f) {
        if (g_port_changed && !reconf_handled) {
            reconf_handled = 1;
            printf("Handling PortSettingsChanged...\n");
            comp->SendCommand(comp, OMX_CommandPortDisable, 1, nullptr);
            usleep(50000);
            for (uint32_t i = 0; i < outDef.nBufferCountActual && i < 8; ++i) {
                comp->FreeBuffer(comp, 1, outHdrs[i]);
                free(outMem[i]);
                outHdrs[i] = nullptr;
                outMem[i] = nullptr;
            }
            for (int t = 0; t < 100 && !g_port_disabled; ++t) usleep(5000);
            comp->GetParameter(comp, OMX_IndexParamPortDefinition, &outDef);
            OMX_AUDIO_PARAM_PCMMODETYPE pcm{};
            pcm.nSize = sizeof(pcm); pcm.nPortIndex = 1;
            comp->GetParameter(comp, OMX_IndexParamAudioPcm, &pcm);
            printf("Reconfigured Port1: count=%u size=%u ch=%u sr=%u\n",
                   outDef.nBufferCountActual, outDef.nBufferSize, pcm.nChannels, pcm.nSamplingRate);
            comp->SendCommand(comp, OMX_CommandPortEnable, 1, nullptr);
            for (uint32_t i = 0; i < outDef.nBufferCountActual && i < 8; ++i) {
                outMem[i] = (uint8_t*)malloc(outDef.nBufferSize);
                comp->UseBuffer(comp, &outHdrs[i], 1, (OMX_PTR)1, outDef.nBufferSize, outMem[i]);
            }
            for (int t = 0; t < 100 && !g_port_enabled; ++t) usleep(5000);
            for (uint32_t i = 0; i < outDef.nBufferCountActual && i < 8; ++i) {
                outHdrs[i]->pAppPrivate = (OMX_PTR)0;
                comp->FillThisBuffer(comp, outHdrs[i]);
            }
        }
        uint32_t sz = 0;
        if (fread(&sz, 4, 1, fp) != 1 || sz > inDef.nBufferSize) break;
        int idx = -1;
        for (int w = 0; w < 200; ++w) {
            if (g_port_changed && !reconf_handled) break;
            for (uint32_t i = 0; i < inDef.nBufferCountActual; ++i) {
                if (inHdrs[i]->pAppPrivate == (OMX_PTR)1) { idx = (int)i; break; }
            }
            if (idx >= 0) break;
            usleep(5000);
        }
        if (idx < 0) {
            fseek(fp, -4, SEEK_CUR);
            if (g_port_changed && !reconf_handled) { --f; continue; }
            printf("Timeout waiting for input buffer at frame %u\n", f);
            break;
        }
        fread(inHdrs[idx]->pBuffer, 1, sz, fp);
        inHdrs[idx]->nOffset = 0;
        inHdrs[idx]->nFilledLen = sz;
        inHdrs[idx]->nTimeStamp = (OMX_TICKS)f * 21333;
        inHdrs[idx]->nFlags = (f + 1 == nframes) ? OMX_BUFFERFLAG_EOS : 0;
        inHdrs[idx]->pAppPrivate = (OMX_PTR)0;
        comp->EmptyThisBuffer(comp, inHdrs[idx]);
        usleep(5000);
        for (uint32_t i = 0; i < outDef.nBufferCountActual; ++i) {
            if (outHdrs[i] && outHdrs[i]->pAppPrivate == (OMX_PTR)1) {
                outHdrs[i]->pAppPrivate = (OMX_PTR)0;
                comp->FillThisBuffer(comp, outHdrs[i]);
            }
        }
    }
    usleep(300000);
    printf("DONE OMX: empty_done=%d fill_done=%d port_changed=%d\n",
           g_empty_done, g_fill_done, g_port_changed);
    fflush(stdout);

    // Direct dlb_ac4dec_v2_* probe on the exact same frames
    rewind(fp);
    fread(&nframes, 4, 1, fp);
    void* h_ac4 = dlopen("/odm/lib64/libstagefright_soft_ac4dec.so", RTLD_NOW);
    if (h_ac4) {
        typedef int (*QueryMemFn)(void*, void*);
        typedef int (*OpenFn)(void*, void*, void*);
        typedef void (*FeedFn)(void*, void*, int);
        typedef int (*DecFn)(void*, void*, void*, uint32_t*);
        typedef int (*SetModeFn)(void*, int);
        typedef int (*SetIdxFn)(void*, const int*);
        typedef int (*SetOutCfgFn)(void*, int);
        typedef int (*GetInfoFn)(void*, void*);
        auto qmem = (QueryMemFn)dlsym(h_ac4, "dlb_ac4dec_v2_query_mem");
        auto openf = (OpenFn)dlsym(h_ac4, "dlb_ac4dec_v2_open");
        auto feedf = (FeedFn)dlsym(h_ac4, "dlb_ac4dec_v2_feed");
        auto decf = (DecFn)dlsym(h_ac4, "dlb_ac4dec_v2_decode");
        auto setm = (SetModeFn)dlsym(h_ac4, "dlb_ac4dec_v2_presentation_selection_set_mode");
        auto seti = (SetIdxFn)dlsym(h_ac4, "dlb_ac4dec_v2_presentation_selection_set_index");
        auto setoc = (SetOutCfgFn)dlsym(h_ac4, "dlb_ac4dec_v2_dec_set_output_channel_config");
        auto ginfo = (GetInfoFn)dlsym(h_ac4, "dlb_ac4dec_v2_get_stream_info");

        struct V2Cfg {
            uint64_t f0;  // query_mem: (1, 767); open: overwritten with dec handle!
            uint32_t f8;  // 1
            uint32_t fc;  // 0
            uint64_t f10; // 1000000
            uint32_t f18; // 1
            uint32_t pad[9];
        } cfg{};
        cfg.f0 = 1ULL | (767ULL << 32);
        cfg.f8 = 1;
        cfg.f10 = 1000000;
        cfg.f18 = 1;
        size_t meminfo[4]{};
        int rq = qmem(&cfg, meminfo);
        printf("v2 query=%d mem=(%zu, %zu)\n", rq, meminfo[0], meminfo[1]);
        fflush(stdout);
        void* smem = memalign(64, meminfo[0] + 4096);
        void* dmem = memalign(64, meminfo[1] + 4096);
        memset(smem, 0, meminfo[0] + 4096);
        memset(dmem, 0, meminfo[1] + 4096);
        int ro = openf(&cfg, smem, dmem);
        void* dec = (void*)cfg.f0;
        printf("v2 open=%d dec=%p\n", ro, dec);
        fflush(stdout);
        if (ro == 0 && dec) {
            int idx_arr[4] = {0, -1, 0, 0};
            setm(dec, 0);
            seti(dec, idx_arr);
            setoc(dec, 0x200);
            int16_t* pcm_ch[8];
            int16_t* pcm_buf = (int16_t*)calloc(8 * 4096, sizeof(int16_t));
            for (int c = 0; c < 8; ++c) pcm_ch[c] = pcm_buf + c * 4096;
            struct OutDesc { uint32_t nch; uint32_t pad; uint64_t a; uint32_t b; uint32_t c; int16_t** ch; uint64_t x; } out_desc{};
            out_desc.nch = 2;
            out_desc.b = 4;  // bit depth enum? try 4 = 16bit (from ac4dec_wrapper_decode: w12=4 -> step 2 bytes)
            out_desc.c = 2;
            out_desc.ch = pcm_ch;
            for (uint32_t f = 0; f < 10 && f < nframes; ++f) {
                uint32_t sz = 0;
                if (fread(&sz, 4, 1, fp) != 1 || sz > 4096) break;
                uint8_t ibuf[4096];
                fread(ibuf, 1, sz, fp);
                struct InDesc { void* ptr; uint32_t sz; uint32_t pad; } in_desc{ibuf, sz, 0};
                feedf(dec, &in_desc, 0);
                uint32_t nsamp = 0;
                int rd = decf(dec, &out_desc, pcm_ch, &nsamp);
                uint32_t sinfo[8]{};
                int ri = ginfo ? ginfo(dec, sinfo) : -1;
                printf("  v2 frame %u (sz=%u): dec=%d nsamp=%u info=(%d: %u,%u,%u,%u) s0..3=%d,%d,%d,%d\n",
                       f, sz, rd, nsamp, ri, sinfo[0], sinfo[1], sinfo[2], sinfo[3],
                       pcm_ch[0][0], pcm_ch[0][1], pcm_ch[0][2], pcm_ch[0][3]);
                fflush(stdout);
            }
        }
    }
    fclose(fp);
    return 0;
}
