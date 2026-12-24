/*
 * Copyright (C) 2011 The Android Open Source Project
 * Licensed under the Apache License, Version 2.0
 */

#define LOG_TAG "SoftOMXPlugin"
#include <utils/Log.h>

#include <media/stagefright/omx/SoftOMXPlugin.h>
#include <media/stagefright/omx/SoftOMXComponent.h>

#include <media/stagefright/foundation/ADebug.h>
#include <media/stagefright/foundation/AString.h>

#include <dlfcn.h>
#include <link.h>
#include <math.h>
#include <string.h>
#include <sys/mman.h>

namespace android {

static const struct {
    const char *mName;
    const char *mLibPath;
    const char *mRole;
} kComponents[] = {
    { "OMX.dolby.ac4.decoder", "/odm/lib64/libstagefright_soft_ac4dec.so", "audio_decoder.ac4" },
    { "OMX.dolby.ac3.decoder", "/odm/lib64/libstagefright_soft_ddpdec.so", "audio_decoder.ac3" },
    { "OMX.dolby.eac3.decoder", "/odm/lib64/libstagefright_soft_ddpdec.so", "audio_decoder.eac3" },
    { "OMX.dolby.eac3-joc.decoder", "/odm/lib64/libstagefright_soft_ddpdec.so", "audio_decoder.eac3_joc" },
};

static const size_t kNumComponents =
    sizeof(kComponents) / sizeof(kComponents[0]);

static uintptr_t g_ac4_base = 0;
static int dbg_phdr_cb(struct dl_phdr_info* info, size_t, void*) {
    if (info->dlpi_name && strstr(info->dlpi_name, "libstagefright_soft_ac4dec.so")) {
        g_ac4_base = (uintptr_t)info->dlpi_addr;
        return 1;
    }
    return 0;
}
typedef int (*TocFeedFn)(void*, const uint8_t*, size_t, int);
typedef void* (*CchCtrlFn)(void*);
typedef __uint128_t (*FrSetFn)(int, int, int);
typedef int (*OutOpenFn)(void*, void*, void*, void**);
static TocFeedFn g_orig_toc_feed = nullptr;
static CchCtrlFn g_orig_cch_ctrl = nullptr;
static FrSetFn g_orig_fr_set = nullptr;
static OutOpenFn g_orig_out_open = nullptr;
static int g_dbg_budget = 60;

static int dbg_toc_feed(void* t, const uint8_t* b, size_t sz, int m) {
    int r = g_orig_toc_feed(t, b, sz, m);
    if (g_dbg_budget > 0) {
        g_dbg_budget--;
        uint32_t b0 = (b && sz >= 4) ? ((b[0]<<24)|(b[1]<<16)|(b[2]<<8)|b[3]) : 0;
        uint32_t b1 = (b && sz >= 8) ? ((b[4]<<24)|(b[5]<<16)|(b[6]<<8)|b[7]) : 0;
        ALOGI("DBG toc_feed(sz=%zu, m=%d, head=%08x %08x) -> %d", sz, m, b0, b1, r);
    }
    return r;
}
static void* dbg_cch_ctrl(void* cch) {
    void* p = g_orig_cch_ctrl(cch);
    if (g_dbg_budget > 0) {
        g_dbg_budget--;
        ALOGI("DBG cch_ctrl -> %p subf=%u", p, p ? *((uint32_t*)p + 2) : 999u);
    }
    return p;
}
static __uint128_t dbg_fr_set(int a, int b, int c) {
    __uint128_t r = g_orig_fr_set(a, b, c);
    uint64_t r0 = (uint64_t)r;
    uint64_t r1 = (uint64_t)(r >> 64);
    if (g_dbg_budget > 0) {
        g_dbg_budget--;
        ALOGI("DBG fr_set(%d, %d, %d) -> lo=%u hi=%u x1=(%u,%u)",
              a, b, c, (uint32_t)r0, (uint32_t)(r0 >> 32), (uint32_t)r1, (uint32_t)(r1 >> 32));
    }
    return r;
}
static int dbg_out_open(void* a, void* b, void* c, void** d) {
    uint32_t* cfg = (uint32_t*)a;
    int r = g_orig_out_open(a, b, c, d);
    ALOGI("DBG out_open(cfg0=0x%x cfg1=0x%x cfg3=0x%x) -> %d",
          cfg ? cfg[0] : 0, cfg ? cfg[1] : 0, cfg ? cfg[3] : 0, r);
    return r;
}
template <typename T>
static void dbg_hook_got(uintptr_t off, T fn, T* orig) {
    uintptr_t slot = g_ac4_base + off;
    mprotect((void*)(slot & ~(uintptr_t)0xFFF), 4096, PROT_READ | PROT_WRITE);
    if (!*orig) *orig = *(T*)slot;
    *(T*)slot = fn;
}

extern "C" OMXPluginBase* createOMXPlugin() {
    ALOGI("Dolby SoftOMXPlugin createOMXPlugin");
    return new SoftOMXPlugin();
}

extern "C" void destroyOMXPlugin(OMXPluginBase* plugin) {
    ALOGI("Dolby SoftOMXPlugin destroyOMXPlugin");
    delete plugin;
}

SoftOMXPlugin::SoftOMXPlugin() {
}

OMX_ERRORTYPE SoftOMXPlugin::makeComponentInstance(
        const char *name,
        const OMX_CALLBACKTYPE *callbacks,
        OMX_PTR appData,
        OMX_COMPONENTTYPE **component) {
    ALOGI("Dolby makeComponentInstance '%s'", name ? name : "(null)");
    if (!name) return OMX_ErrorInvalidComponentName;

    for (size_t i = 0; i < kNumComponents; ++i) {
        if (strcmp(name, kComponents[i].mName) != 0) {
            continue;
        }

        void *libHandle = dlopen(kComponents[i].mLibPath, RTLD_NOW | RTLD_NODELETE);
        if (libHandle == nullptr) {
            ALOGE("unable to dlopen %s: %s", kComponents[i].mLibPath, dlerror());
            return OMX_ErrorComponentNotFound;
        }

        typedef SoftOMXComponent *(*CreateSoftOMXComponentFunc)(
                const char *, const OMX_CALLBACKTYPE *,
                OMX_PTR, OMX_COMPONENTTYPE **);

        CreateSoftOMXComponentFunc createSoftOMXComponent =
            (CreateSoftOMXComponentFunc)dlsym(
                    libHandle,
                    "_Z22createSoftOMXComponentPKcPK16OMX_CALLBACKTYPE"
                    "PvPP17OMX_COMPONENTTYPE");

        if (createSoftOMXComponent == nullptr) {
            ALOGE("dlsym createSoftOMXComponent failed for %s: %s",
                  kComponents[i].mLibPath, dlerror());
            dlclose(libHandle);
            return OMX_ErrorComponentNotFound;
        }

        sp<SoftOMXComponent> codec =
            (*createSoftOMXComponent)(name, callbacks, appData, component);

        if (codec == nullptr) {
            ALOGE("createSoftOMXComponent returned null for %s", name);
            dlclose(libHandle);
            return OMX_ErrorInsufficientResources;
        }

        OMX_ERRORTYPE err = codec->initCheck();
        if (err != OMX_ErrorNone) {
            ALOGE("codec->initCheck() failed (%d) for %s", err, name);
            dlclose(libHandle);
            return err;
        }

        codec->incStrong(this);
        codec->setLibHandle(libHandle);

        if (strcmp(name, "OMX.dolby.ac4.decoder") == 0) {
            static const uint8_t kScramble[256] = {
                0x05,0x92,0xaa,0x18,0xe4,0x3d,0x95,0xb9,0x9e,0x8e,0xc3,0x6f,0x69,0xfe,0x44,0x6c,
                0x56,0x93,0xcf,0x2d,0xd1,0xae,0x55,0x07,0x5f,0x01,0x94,0xf9,0x10,0x5d,0xdc,0x28,
                0x70,0x31,0xfc,0x0e,0x80,0xce,0x86,0x24,0x3a,0x68,0x4f,0x1a,0xbf,0xa9,0x7e,0xda,
                0xab,0x47,0x67,0xba,0x74,0x84,0xcc,0x65,0xaf,0x49,0x30,0x1b,0x0f,0x38,0x9d,0xd8,
                0xe3,0xe9,0x35,0x15,0xe6,0xac,0xd4,0xb4,0x58,0xeb,0xe2,0xbc,0x39,0x78,0x62,0xa7,
                0xf3,0x3c,0xcb,0x21,0x11,0xbd,0x52,0x2b,0x73,0xa1,0x23,0x90,0x51,0x3f,0x79,0xd9,
                0x7f,0x76,0xd3,0x22,0x7a,0xf1,0x87,0xf4,0x06,0x26,0xb0,0x40,0x0d,0x5c,0xd2,0x97,
                0xe7,0x4d,0x6e,0x2a,0xb3,0xdb,0x99,0xb6,0xa8,0x64,0x5a,0xb1,0xe0,0x00,0x9f,0x53,
                0xcd,0x19,0xea,0x43,0x17,0x46,0xc2,0x6d,0x27,0xc0,0x98,0x02,0xd6,0x3e,0xc1,0x50,
                0xd5,0x16,0x2c,0x6b,0x0b,0x71,0x13,0xdf,0xad,0x75,0xe5,0xbe,0xf5,0x63,0x48,0x96,
                0x7c,0x91,0x29,0xfb,0xb5,0x61,0x34,0xec,0x4a,0xb7,0x36,0xca,0xbb,0xa2,0x66,0x54,
                0xf6,0x04,0x81,0x08,0xb2,0x7b,0x8f,0x2f,0x33,0xf2,0x0c,0x9c,0x8c,0x7d,0x8b,0x20,
                0xa5,0x4e,0x1d,0x88,0x4c,0x14,0x77,0x60,0xef,0xa4,0x0a,0xff,0xe8,0x45,0xde,0x25,
                0x85,0x59,0xb8,0xdd,0xa6,0x09,0xd0,0x5e,0xed,0xc6,0xc5,0xc8,0xd7,0xf7,0x82,0x2e,
                0xfa,0xa3,0x72,0x41,0xf0,0xc4,0x6a,0x57,0x1e,0x8d,0xe1,0x37,0x4b,0x03,0x12,0xfd,
                0x1c,0x42,0xf8,0x5b,0x83,0x9a,0x1f,0x9b,0xc9,0xc7,0xa0,0x3b,0xee,0x8a,0x89,0x32,
            };
            static const int32_t kFrameRateSettings[16 * 4] = {
                1920, 15, 2, 2,  // 0: 23.976 fps
                1920, 15, 2, 1,  // 1: 24 fps
                2048,  8, 4, 0,  // 2: 25 fps
                1536,  6, 4, 2,  // 3: 29.97 fps
                1536,  6, 4, 1,  // 4: 30 fps
                 960, 15, 1, 2,  // 5: 47.952 fps
                 960, 15, 1, 1,  // 6: 48 fps
                1024,  8, 2, 0,  // 7: 50 fps
                 768,  6, 2, 2,  // 8: 59.94 fps
                 768,  6, 2, 1,  // 9: 60 fps
                 512,  8, 1, 0,  // 10: 100 fps
                 384,  6, 1, 2,  // 11: 119.88 fps
                 384,  6, 1, 1,  // 12: 120 fps
                2048, 32, 1, 5,  // 13: 23.4375 fps (48kHz)
                2048, 32, 1, 3,  // 14: 21.5332 fps (44.1kHz -> 48kHz)
                2048, 32, 1, 5,  // 15: fallback
            };
            static const int32_t kMddMaxFrames[21] = {
                4, 2, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 3, 3, 4
            };
            static const int32_t kMddMaxInstances[21] = {
                1, 1, 11, 11, 11, 6, 6, 1, 3, 1, 1, 2, 2, 1, 1, 1, 1, 11, 1, 1, 1
            };
            struct __attribute__((packed)) Ac4TablesParam {
                uint32_t size;
                uint8_t c0, c1, c2;
                uint8_t id0, id1, id2;
                uint8_t s0, s1, s2;
                uint8_t pad[3];
                uint32_t len0, len1, len2;
                uint8_t buf0[256];
                uint8_t buf1[84];
                uint8_t buf2[84];
            } tbl;
            memset(&tbl, 0, sizeof(tbl));
            tbl.size = sizeof(tbl);
            tbl.c0 = 0;
            tbl.c1 = 0x23;
            tbl.c2 = 0x47;
            tbl.id0 = 9;
            tbl.id1 = 10;
            tbl.id2 = 11;
            tbl.s0 = 0;
            tbl.s1 = 0x23;
            tbl.s2 = 0x47;
            tbl.len0 = 256;
            tbl.len1 = 84;
            tbl.len2 = 84;
            const uint8_t *p0 = reinterpret_cast<const uint8_t *>(kFrameRateSettings);
            const uint8_t *p1 = reinterpret_cast<const uint8_t *>(kMddMaxFrames);
            const uint8_t *p2 = reinterpret_cast<const uint8_t *>(kMddMaxInstances);
            for (size_t k = 0; k < 256; ++k) {
                tbl.buf0[k] = p0[k] ^ 0xff;
            }
            for (size_t k = 0; k < 84; ++k) {
                tbl.buf1[k] = (p1[k] ^ 0xff) ^ kScramble[(tbl.s1 + k) & 0xff] ^ kScramble[(tbl.s1 + k + 4) & 0xff];
                tbl.buf2[k] = (p2[k] ^ 0xff) ^ kScramble[(tbl.s2 + k) & 0xff] ^ kScramble[(tbl.s2 + k + 8) & 0xff];
            }
            OMX_ERRORTYPE tblErr = (*component)->SetParameter(
                    *component, (OMX_INDEXTYPE)0x6f400008, &tbl);
            ALOGI("Dolby AC4 tables SetParameter(0x6f400008) err=0x%x", tblErr);
            g_ac4_base = 0;
            dl_iterate_phdr(dbg_phdr_cb, nullptr);
            if (g_ac4_base) {
                dbg_hook_got(0x23d7b8, dbg_toc_feed, &g_orig_toc_feed);
                dbg_hook_got(0x23dfd0, dbg_cch_ctrl, &g_orig_cch_ctrl);
                dbg_hook_got(0x23dbf0, dbg_fr_set, &g_orig_fr_set);
                dbg_hook_got(0x23d718, dbg_out_open, &g_orig_out_open);
                ALOGI("DBG hooked ac4dec at base=0x%lx", (unsigned long)g_ac4_base);
            }
        }
        ALOGI("Dolby component %s initialized cleanly", name);
        return OMX_ErrorNone;
    }

    return OMX_ErrorInvalidComponentName;
}

OMX_ERRORTYPE SoftOMXPlugin::destroyComponentInstance(
        OMX_COMPONENTTYPE *component) {
    SoftOMXComponent *me =
        (SoftOMXComponent *)((OMX_COMPONENTTYPE *)component)->pComponentPrivate;

    me->prepareForDestruction();
    void *libHandle = me->libHandle();
    me->decStrong(this);
    if (libHandle) {
        dlclose(libHandle);
    }
    return OMX_ErrorNone;
}

OMX_ERRORTYPE SoftOMXPlugin::enumerateComponents(
        OMX_STRING name,
        size_t size,
        OMX_U32 index) {
    if (index >= kNumComponents) {
        return OMX_ErrorNoMore;
    }
    strlcpy(name, kComponents[index].mName, size);
    return OMX_ErrorNone;
}

OMX_ERRORTYPE SoftOMXPlugin::getRolesOfComponent(
        const char *name,
        Vector<String8> *roles) {
    for (size_t i = 0; i < kNumComponents; ++i) {
        if (strcmp(name, kComponents[i].mName) == 0) {
            roles->clear();
            roles->push(String8(kComponents[i].mRole));
            return OMX_ErrorNone;
        }
    }
    return OMX_ErrorInvalidComponentName;
}

}  // namespace android

extern "C" {

// Q10 fixed-point octaves helper for AC4DEC_update_subband_groups: round(1024 * log2(k_stop / k_start))
__attribute__((visibility("default")))
int32_t function_a(uint32_t k_start, uint32_t k_stop) {
    if (k_start == 0 || k_stop <= k_start) {
        return 0;
    }
    return (int32_t)llround(1024.0 * log2((double)k_stop / (double)k_start));
}

// AC4DEC_calc_sine_start_envelopes optional hook (Dolby returns cleanly when null)
__attribute__((visibility("default")))
void function_b(int /*n_env*/, int /*n_sb*/, int /*n_qmf*/,
                const int * /*sine_flags*/, int * /*start_env*/) {
}

// AC4DEC_cch_add_data frame/subframe control hook.
// On frame 0, caller initializes out3[1]=0 and branches `cbz out3[1], zero_subframes`
// when function_c returns 0 without populating out3, leaving num_subframes=0.
__attribute__((visibility("default")))
int function_c(
        int /*slot_f60*/, int /*n_substreams*/, int /*n_substreams_prev*/,
        int n_subframes, int /*prev_factor*/, int /*cur_factor*/,
        int * /*p_state*/, int * /*p_v210*/, int *p_v214,
        int * /*p_v20c*/, int * /*p_slot58*/, int *p_out3) {
    if (p_v214) {
        *p_v214 = 1;
    }
    if (p_out3) {
        p_out3[0] = 0;
        p_out3[1] = (n_subframes > 0) ? n_subframes : 1;
        p_out3[2] = 0;
    }
    return 0;
}

}  // extern "C"
