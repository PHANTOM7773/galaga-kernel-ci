#include <dlfcn.h>
#include <link.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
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
static int g_trace_budget = 200;

static uintptr_t g_ac4_base = 0;
static int phdr_cb(struct dl_phdr_info* info, size_t, void*) {
    if (info->dlpi_name && strstr(info->dlpi_name, "libstagefright_soft_ac4dec.so")) {
        g_ac4_base = (uintptr_t)info->dlpi_addr;
        return 1;
    }
    return 0;
}

typedef int (*DecFn)(void*, void*, void*, uint32_t*);
typedef int (*TocFeedFn)(void*, void*, size_t, int);
typedef int (*TocPresFn)(void*, void*);
typedef int (*PsSelFn)(void*, void*, int*);
typedef void* (*CchCtrlFn)(void*);
typedef int (*MdVarFn)(void*, int, int, void*, void*);
typedef __uint128_t (*FrSetFn)(int, int, int);
typedef int (*SetChCfgFn)(void*, int);

static DecFn orig_v2_dec;
static TocFeedFn orig_toc_feed;
static TocPresFn orig_toc_pres;
static PsSelFn orig_ps_sel;
static CchCtrlFn orig_cch_ctrl;
static MdVarFn orig_md_var;
static FrSetFn orig_fr_set;
static SetChCfgFn orig_v2_ch_cfg;
static SetChCfgFn orig_dec_ch_cfg;

static int hook_v2_dec(void* d, void* o, void* c, uint32_t* ns) {
    int r = orig_v2_dec(d, o, c, ns);
    if (g_trace_budget > 0) {
        g_trace_budget--;
        printf("  [TRACE] dlb_ac4dec_v2_decode -> ret=%d nsamp=%u\n", r, ns ? *ns : 999);
        fflush(stdout);
    }
    return r;
}
static int hook_v2_ch_cfg(void* d, int cfg) {
    int r = orig_v2_ch_cfg(d, cfg);
    printf("  [TRACE] v2_set_output_channel_config(0x%x) -> ret=%d\n", cfg, r);
    fflush(stdout);
    return r;
}
static int hook_dec_ch_cfg(void* d, int cfg) {
    int r = orig_dec_ch_cfg(d, cfg);
    printf("  [TRACE] decoder_set_output_channel_config(0x%x) -> ret=%d\n", cfg, r);
    fflush(stdout);
    return r;
}
static int hook_toc_feed(void* t, void* b, size_t sz, int m) {
    int r = orig_toc_feed(t, b, sz, m);
    if (g_trace_budget > 0) {
        g_trace_budget--;
        printf("  [TRACE] ac4toc_reader_feed(sz=%zu, m=%d) -> ret=%d\n", sz, m, r);
        fflush(stdout);
    }
    return r;
}
static int hook_v2_ch_cfg(void* d, int cfg) {
    int r = orig_v2_ch_cfg(d, cfg);
    printf("  [TRACE] v2_set_output_channel_config(0x%x) -> ret=%d\n", cfg, r);
    fflush(stdout);
    return r;
}
static int hook_dec_ch_cfg(void* d, int cfg) {
    int r = orig_dec_ch_cfg(d, cfg);
    printf("  [TRACE] decoder_set_output_channel_config(0x%x) -> ret=%d\n", cfg, r);
    fflush(stdout);
    return r;
}
static int hook_toc_pres(void* t, void* info) {
    int r = orig_toc_pres(t, info);
    if (g_trace_budget > 0) {
        g_trace_budget--;
        printf("  [TRACE] ac4toc_get_pres_info -> ret=%d\n", r);
        fflush(stdout);
    }
    return r;
}
static int hook_v2_ch_cfg(void* d, int cfg) {
    int r = orig_v2_ch_cfg(d, cfg);
    printf("  [TRACE] v2_set_output_channel_config(0x%x) -> ret=%d\n", cfg, r);
    fflush(stdout);
    return r;
}
static int hook_dec_ch_cfg(void* d, int cfg) {
    int r = orig_dec_ch_cfg(d, cfg);
    printf("  [TRACE] decoder_set_output_channel_config(0x%x) -> ret=%d\n", cfg, r);
    fflush(stdout);
    return r;
}
static int hook_ps_sel(void* info, void* cfg, int* pid) {
    int r = orig_ps_sel(info, cfg, pid);
    if (g_trace_budget > 0) {
        g_trace_budget--;
        printf("  [TRACE] ps_select -> ret=%d pres_id=%d\n", r, pid ? *pid : -1);
        fflush(stdout);
    }
    return r;
}
static int hook_v2_ch_cfg(void* d, int cfg) {
    int r = orig_v2_ch_cfg(d, cfg);
    printf("  [TRACE] v2_set_output_channel_config(0x%x) -> ret=%d\n", cfg, r);
    fflush(stdout);
    return r;
}
static int hook_dec_ch_cfg(void* d, int cfg) {
    int r = orig_dec_ch_cfg(d, cfg);
    printf("  [TRACE] decoder_set_output_channel_config(0x%x) -> ret=%d\n", cfg, r);
    fflush(stdout);
    return r;
}
static void* hook_cch_ctrl(void* cch) {
    void* p = orig_cch_ctrl(cch);
    if (g_trace_budget > 0) {
        g_trace_budget--;
        uint32_t subf = p ? *((uint32_t*)p + 2) : 0xdead;
        printf("  [TRACE] cch_get_control_data -> %p num_subframes=%u\n", p, subf);
        fflush(stdout);
    }
    return p;
}
static int hook_md_var(void* m, int a, int b, void* c, void* d) {
    int r = orig_md_var(m, a, b, c, d);
    if (g_trace_budget > 0) {
        g_trace_budget--;
        printf("  [TRACE] md_get_buffer_var(t=%d, i=%d) -> ret=%d\n", a, b, r);
        fflush(stdout);
    }
    return r;
}
static int hook_v2_ch_cfg(void* d, int cfg) {
    int r = orig_v2_ch_cfg(d, cfg);
    printf("  [TRACE] v2_set_output_channel_config(0x%x) -> ret=%d\n", cfg, r);
    fflush(stdout);
    return r;
}
static int hook_dec_ch_cfg(void* d, int cfg) {
    int r = orig_dec_ch_cfg(d, cfg);
    printf("  [TRACE] decoder_set_output_channel_config(0x%x) -> ret=%d\n", cfg, r);
    fflush(stdout);
    return r;
}
static __uint128_t hook_fr_set(int a, int b, int c) {
    __uint128_t r = orig_fr_set(a, b, c);
    uint64_t r0 = (uint64_t)r;
    uint64_t r1 = (uint64_t)(r >> 64);
    if (g_trace_budget > 0) {
        g_trace_budget--;
        printf("  [TRACE] get_frame_rate_setting(%d, %d, %d) -> lo=%u hi=%u x1_lo=%u x1_hi=%u\n",
               a, b, c, (uint32_t)r0, (uint32_t)(r0 >> 32),
               (uint32_t)r1, (uint32_t)(r1 >> 32));
        fflush(stdout);
    }
    return r;
}
static int hook_v2_ch_cfg(void* d, int cfg) {
    int r = orig_v2_ch_cfg(d, cfg);
    printf("  [TRACE] v2_set_output_channel_config(0x%x) -> ret=%d\n", cfg, r);
    fflush(stdout);
    return r;
}
static int hook_dec_ch_cfg(void* d, int cfg) {
    int r = orig_dec_ch_cfg(d, cfg);
    printf("  [TRACE] decoder_set_output_channel_config(0x%x) -> ret=%d\n", cfg, r);
    fflush(stdout);
    return r;
}

template <typename T>
static void hook_got(uintptr_t off, T hook_fn, T* orig_out) {
    uintptr_t slot = g_ac4_base + off;
    uintptr_t page = slot & ~(uintptr_t)0xFFF;
    mprotect((void*)page, 4096, PROT_READ | PROT_WRITE);
    *orig_out = *(T*)slot;
    *(T*)slot = hook_fn;
}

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
    printf("[FillDone #%d] len=%u ts=%lld flags=0x%x nonzero=%u/%u peak=%d\n",
           g_fill_done, buf->nFilledLen, (long long)buf->nTimeStamp, buf->nFlags,
           nonzero, nsamp, peak);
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
    typedef android::OMXPluginBase* (*CreateFn)();
    CreateFn createPlugin = (CreateFn)dlsym(h_plug, "createOMXPlugin");
    android::OMXPluginBase* plugin = createPlugin();

    OMX_CALLBACKTYPE cbs = {onEvent, onEmptyDone, onFillDone};
    OMX_COMPONENTTYPE* comp = nullptr;
    OMX_ERRORTYPE err = plugin->makeComponentInstance("OMX.dolby.ac4.decoder", &cbs, nullptr, &comp);
    printf("makeComponentInstance err=0x%x comp=%p\n", err, comp);
    if (err != OMX_ErrorNone || !comp) return 1;

    dl_iterate_phdr(phdr_cb, nullptr);
    printf("ac4dec base=0x%lx\n", (unsigned long)g_ac4_base);
    if (g_ac4_base) {
        hook_got(0x23cb38, hook_v2_dec, &orig_v2_dec);
        hook_got(0x23d7b8, hook_toc_feed, &orig_toc_feed);
        hook_got(0x23d7c0, hook_toc_pres, &orig_toc_pres);
        hook_got(0x23d820, hook_ps_sel, &orig_ps_sel);
        hook_got(0x23dfd0, hook_cch_ctrl, &orig_cch_ctrl);
        hook_got(0x23d9c8, hook_md_var, &orig_md_var);
        hook_got(0x23dbf0, hook_fr_set, &orig_fr_set);
        hook_got(0x23cad0, hook_v2_ch_cfg, &orig_v2_ch_cfg);
        hook_got(0x23d7c8, hook_dec_ch_cfg, &orig_dec_ch_cfg);
    }

    if (argc > 2 && strcmp(argv[2], "speaker") == 0) {
        struct DolbyConfig {
            uint32_t nSize;
            uint8_t nVersion[4];
            uint32_t nPortIndex;
            char name[140];
            char key[136];
            int32_t value;
            uint8_t pad[64];
        } cfg{};
        cfg.nSize = sizeof(cfg);
        cfg.nVersion[0] = 1;
        strcpy(cfg.name, "dolby");
        strcpy(cfg.key, "dax-state");
        cfg.value = 1;
        OMX_ERRORTYPE e1 = comp->SetConfig(comp, (OMX_INDEXTYPE)0x6f100004, &cfg);
        strcpy(cfg.key, "active-device");
        cfg.value = 2; // AUDIO_DEVICE_OUT_SPEAKER -> endp=1 (0x211)
        OMX_ERRORTYPE e2 = comp->SetConfig(comp, (OMX_INDEXTYPE)0x6f100004, &cfg);
        printf("SetConfig(dax-state=1)=0x%x SetConfig(active-device=2)=0x%x\n", e1, e2);
        fflush(stdout);
    }

    OMX_PARAM_PORTDEFINITIONTYPE inDef{}, outDef{};
    inDef.nSize = sizeof(inDef); inDef.nPortIndex = 0;
    outDef.nSize = sizeof(outDef); outDef.nPortIndex = 1;
    comp->GetParameter(comp, OMX_IndexParamPortDefinition, &inDef);
    comp->GetParameter(comp, OMX_IndexParamPortDefinition, &outDef);

    comp->SendCommand(comp, OMX_CommandStateSet, OMX_StateIdle, nullptr);
    OMX_BUFFERHEADERTYPE* inHdrs[8]{};
    OMX_BUFFERHEADERTYPE* outHdrs[8]{};
    uint8_t* outMem[8]{};
    for (uint32_t i = 0; i < inDef.nBufferCountActual && i < 8; ++i) {
        comp->UseBuffer(comp, &inHdrs[i], 0, (OMX_PTR)1, inDef.nBufferSize, (uint8_t*)malloc(inDef.nBufferSize));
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
    int reconf_handled = 0;
    for (uint32_t f = 0; f < nframes; ++f) {
        if (g_port_changed && !reconf_handled) {
            reconf_handled = 1;
            comp->SendCommand(comp, OMX_CommandPortDisable, 1, nullptr);
            usleep(50000);
            for (uint32_t i = 0; i < outDef.nBufferCountActual && i < 8; ++i) {
                comp->FreeBuffer(comp, 1, outHdrs[i]);
                free(outMem[i]);
            }
            for (int t = 0; t < 100 && !g_port_disabled; ++t) usleep(5000);
            comp->GetParameter(comp, OMX_IndexParamPortDefinition, &outDef);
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
    fclose(fp);
    return 0;
}
