#include <dlfcn.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <OMX_Audio.h>
#include <OMX_Component.h>
#include <OMX_Core.h>
#include <media/stagefright/omx/OMXPluginBase.h>

static int g_empty_done = 0;
static int g_fill_done = 0;
static int g_state = 0;
static int g_port_changed = 0;

static OMX_ERRORTYPE onEvent(OMX_HANDLETYPE, OMX_PTR, OMX_EVENTTYPE ev,
                             OMX_U32 d1, OMX_U32 d2, OMX_PTR) {
    printf("[OMX Event] ev=%d d1=0x%x d2=0x%x\n", (int)ev, d1, d2);
    fflush(stdout);
    if (ev == OMX_EventCmdComplete && d1 == OMX_CommandStateSet) g_state = (int)d2;
    if (ev == OMX_EventPortSettingsChanged) g_port_changed++;
    return OMX_ErrorNone;
}

static OMX_ERRORTYPE onEmptyDone(OMX_HANDLETYPE, OMX_PTR, OMX_BUFFERHEADERTYPE* buf) {
    g_empty_done++;
    buf->pAppPrivate = (OMX_PTR)1;  // mark available
    return OMX_ErrorNone;
}

static OMX_ERRORTYPE onFillDone(OMX_HANDLETYPE, OMX_PTR, OMX_BUFFERHEADERTYPE* buf) {
    g_fill_done++;
    const int16_t* pcm = (const int16_t*)(buf->pBuffer + buf->nOffset);
    uint32_t nsamp = buf->nFilledLen / 2;
    uint32_t nonzero = 0;
    for (uint32_t i = 0; i < nsamp; ++i) {
        if (pcm[i] != 0) nonzero++;
    }
    printf("[FillDone #%d] len=%u ts=%lld nonzero=%u/%u s0..7=%d,%d,%d,%d,%d,%d,%d,%d\n",
           g_fill_done, buf->nFilledLen, (long long)buf->nTimeStamp, nonzero, nsamp,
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
    CreateFn createPlugin = (CreateFn)dlsym(h_plug, "createSoftOMXPlugin");
    if (!createPlugin) { printf("dlsym createSoftOMXPlugin failed\n"); return 1; }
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
    for (uint32_t i = 0; i < inDef.nBufferCountActual && i < 8; ++i) {
        uint8_t* p = (uint8_t*)malloc(inDef.nBufferSize);
        comp->UseBuffer(comp, &inHdrs[i], 0, (OMX_PTR)1, inDef.nBufferSize, p);
    }
    for (uint32_t i = 0; i < outDef.nBufferCountActual && i < 8; ++i) {
        uint8_t* p = (uint8_t*)malloc(outDef.nBufferSize);
        comp->UseBuffer(comp, &outHdrs[i], 1, (OMX_PTR)1, outDef.nBufferSize, p);
    }
    for (int t = 0; t < 100 && g_state != OMX_StateIdle; ++t) usleep(10000);
    printf("State=%d (Idle=%d)\n", g_state, (int)OMX_StateIdle);

    comp->SendCommand(comp, OMX_CommandStateSet, OMX_StateExecuting, nullptr);
    for (int t = 0; t < 100 && g_state != OMX_StateExecuting; ++t) usleep(10000);
    printf("State=%d (Executing=%d)\n", g_state, (int)OMX_StateExecuting);

    for (uint32_t i = 0; i < outDef.nBufferCountActual && i < 8; ++i) {
        outHdrs[i]->pAppPrivate = (OMX_PTR)0;
        comp->FillThisBuffer(comp, outHdrs[i]);
    }

    uint32_t nframes = 0;
    fread(&nframes, 4, 1, fp);
    printf("Feeding %u frames...\n", nframes);
    for (uint32_t f = 0; f < nframes; ++f) {
        uint32_t sz = 0;
        if (fread(&sz, 4, 1, fp) != 1 || sz > inDef.nBufferSize) break;
        // Wait for an input buffer
        int idx = -1;
        for (int w = 0; w < 200; ++w) {
            for (uint32_t i = 0; i < inDef.nBufferCountActual; ++i) {
                if (inHdrs[i]->pAppPrivate == (OMX_PTR)1) { idx = (int)i; break; }
            }
            if (idx >= 0) break;
            usleep(5000);
        }
        if (idx < 0) { printf("Timeout waiting for input buffer at frame %u\n", f); break; }
        fread(inHdrs[idx]->pBuffer, 1, sz, fp);
        inHdrs[idx]->nOffset = 0;
        inHdrs[idx]->nFilledLen = sz;
        inHdrs[idx]->nTimeStamp = (OMX_TICKS)f * 21333;
        inHdrs[idx]->nFlags = (f + 1 == nframes) ? OMX_BUFFERFLAG_EOS : 0;
        inHdrs[idx]->pAppPrivate = (OMX_PTR)0;
        comp->EmptyThisBuffer(comp, inHdrs[idx]);
        usleep(5000);
        for (uint32_t i = 0; i < outDef.nBufferCountActual; ++i) {
            if (outHdrs[i]->pAppPrivate == (OMX_PTR)1) {
                outHdrs[i]->pAppPrivate = (OMX_PTR)0;
                comp->FillThisBuffer(comp, outHdrs[i]);
            }
        }
    }
    usleep(300000);
    printf("DONE: empty_done=%d fill_done=%d port_changed=%d\n",
           g_empty_done, g_fill_done, g_port_changed);
    fclose(fp);
    return 0;
}
