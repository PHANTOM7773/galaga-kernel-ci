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

    // Direct ac4dec_wrapper_* probe on the exact same frames
    rewind(fp);
    fread(&nframes, 4, 1, fp);
    void* h_ac4 = dlopen("/odm/lib64/libstagefright_soft_ac4dec.so", RTLD_NOW);
    if (h_ac4) {
        typedef int (*WQMemFn)(void*, void*);
        typedef int (*WOpenFn)(void*, void*);
        typedef int (*WAddFn)(void*, const void*, uint32_t, int64_t, size_t*, int*);
        typedef int (*WDecFn)(void*, void*);
        auto wqmem = (WQMemFn)dlsym(h_ac4, "ac4dec_wrapper_query_memory");
        auto wopen = (WOpenFn)dlsym(h_ac4, "ac4dec_wrapper_open");
        auto wadd = (WAddFn)dlsym(h_ac4, "ac4dec_wrapper_addbytes");
        auto wdec = (WDecFn)dlsym(h_ac4, "ac4dec_wrapper_decode");

        uint32_t wcfg[4]{4, 1, 0, 0};  // ch=4, input_format=1 (raw)
        size_t wmem[4]{};
        int rq = wqmem(wcfg, wmem);
        printf("wrap query=%d mem=(%zu, %zu)\n", rq, wmem[0], wmem[1]);
        void* handle = memalign(64, wmem[0] + 4096);
        memset(handle, 0, wmem[0] + 4096);
        int ro = wopen(wcfg, handle);
        printf("wrap open=%d handle=%p\n", ro, handle);
        fflush(stdout);
        if (ro == 0) {
            int16_t* pcm_ch[8];
            int16_t* pcm_buf = (int16_t*)calloc(8 * 4096, sizeof(int16_t));
            for (int c = 0; c < 8; ++c) pcm_ch[c] = pcm_buf + c * 4096;
            struct IoBuf { uint32_t a, b, c, d, e, f; void* p; uint64_t x; } io_buf{};
            io_buf.p = pcm_ch;
            struct Io {
                IoBuf* out;
                int64_t ts;
                uint32_t ch;
                uint32_t nsamp;
                uint64_t sr;
            } io{};
            io.out = &io_buf;
            for (uint32_t f = 0; f < 15 && f < nframes; ++f) {
                uint32_t sz = 0;
                if (fread(&sz, 4, 1, fp) != 1 || sz > 4096) break;
                uint8_t ibuf[4096];
                fread(ibuf, 1, sz, fp);
                size_t consumed = 0;
                int ready = 0;
                int ra = wadd(handle, ibuf, sz, (int64_t)f * 21333, &consumed, &ready);
                int rd = ready ? wdec(handle, &io) : -99;
                int nonzero = 0, peak = 0;
                for (uint32_t i = 0; i < io.nsamp && i < 4096; ++i) {
                    if (pcm_ch[0][i] != 0) nonzero++;
                    int v = pcm_ch[0][i] < 0 ? -pcm_ch[0][i] : pcm_ch[0][i];
                    if (v > peak) peak = v;
                }
                printf("  wrap f%u (sz=%u): add=(%d cons=%zu rdy=%d) dec=%d ch=%u nsamp=%u sr=%llu nz=%d peak=%d\n",
                       f, sz, ra, consumed, ready, rd, io.ch, io.nsamp, (unsigned long long)io.sr, nonzero, peak);
                fflush(stdout);
            }
        }
    }
    fclose(fp);
    return 0;
}
