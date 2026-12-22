#include <android/log.h>
#include <dlfcn.h>
#include <hidl/HidlSupport.h>
#include <hidl/Status.h>
#include <sys/mman.h>
#include <unistd.h>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <new>
#include <stdint.h>
#include <string>
#include <vector>

#define LOG_TAG "vendor.dolby.omx"
#define ALOGI(...) __android_log_print(ANDROID_LOG_INFO, LOG_TAG, __VA_ARGS__)
#define ALOGE(...) __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, __VA_ARGS__)

using android::hardware::Return;
using android::hardware::hidl_vec;

namespace android {
namespace hardware {
void configureRpcThreadpool(size_t maxThreads, bool callerWillJoin);
void joinRpcThreadpool();
}
}

extern "C" void* HIDL_FETCH_IOmx(const char* name);

// IOmx::registerAsService(const std::string& name)
extern "C" int _ZN7android8hardware5media3omx4V1_04IOmx17registerAsServiceERKNSt3__112basic_stringIcNS5_11char_traitsIcEENS5_9allocatorIcEEEE(
    void* self,
    const std::string& name);

// IOmxStore::registerAsService(const std::string& name)
extern "C" int _ZN7android8hardware5media3omx4V1_09IOmxStore17registerAsServiceERKNSt3__112basic_stringIcNS5_11char_traitsIcEENS5_9allocatorIcEEEE(
    void* self,
    const std::string& name);

// OmxStore constructor in VNDK v34 libstagefright_omx.so
extern "C" void _ZN7android8hardware5media3omx4V1_014implementation8OmxStoreC1ERKNS_2spINS3_4IOmxEEEPKcRKNSt3__16vectorINSD_12basic_stringIcNSD_11char_traitsIcEENSD_9allocatorIcEEEENSI_ISK_EEEESO_SC_(
    void* self,
    const void* spOmx,
    const char* owner,
    const std::vector<std::string>& searchDirs,
    const std::vector<std::string>& xmlFiles,
    const char* profilingXml);

// android::RefBase::incStrong(const void* id) const
extern "C" void _ZNK7android7RefBase9incStrongEPKv(const void* self, const void* id);

static constexpr uint32_t kOmxIndexParamPortDefinition = 0x02000001u;
static constexpr size_t kPortDefSizeA17 = 96;
static constexpr size_t kPortDefSizeVndk34 = 112;

using GetParamFn = Return<void>(*)(void*, uint32_t, const hidl_vec<uint8_t>&,
                                   std::function<void(int32_t, const hidl_vec<uint8_t>&)>);
using SetParamFn = Return<int32_t>(*)(void*, uint32_t, const hidl_vec<uint8_t>&);

static GetParamFn gOrigGetParameter = nullptr;
static SetParamFn gOrigSetParameter = nullptr;

static uint32_t readU32(const uint8_t* p, size_t off) {
    uint32_t v = 0;
    std::memcpy(&v, p + off, 4);
    return v;
}

static void writeU32(uint8_t* p, size_t off, uint32_t v) {
    std::memcpy(p + off, &v, 4);
}

// Convert Android 17 (96-byte) OMX_PARAM_PORTDEFINITIONTYPE -> VNDK v34 (112-byte)
static void convertPortDef96To112(const uint8_t* src96, uint8_t* dst112) {
    std::memset(dst112, 0, kPortDefSizeVndk34);
    std::memcpy(dst112, src96, 40);
    writeU32(dst112, 0, kPortDefSizeVndk34);
    uint32_t eDomain = readU32(src96, 36);
    if (eDomain == 0) {
        // Audio: bFlagErrorConcealment (0x30->0x38), eEncoding (0x34->0x3c)
        std::memcpy(dst112 + 0x38, src96 + 0x30, 8);
    } else if (eDomain == 1) {
        // Video: middle 36 bytes (0x30..0x53 -> 0x38..0x5b)
        std::memcpy(dst112 + 0x38, src96 + 0x30, 36);
    } else if (eDomain == 2) {
        // Image: middle 24 bytes (0x30..0x47 -> 0x38..0x4f)
        std::memcpy(dst112 + 0x38, src96 + 0x30, 24);
    } else {
        writeU32(dst112, 0x28, readU32(src96, 0x28));
    }
    writeU32(dst112, 0x68, readU32(src96, 0x58)); // bBuffersContiguous
    writeU32(dst112, 0x6c, readU32(src96, 0x5c)); // nBufferAlignment
}

// Convert VNDK v34 (112-byte) OMX_PARAM_PORTDEFINITIONTYPE -> Android 17 (96-byte)
static void convertPortDef112To96(const uint8_t* src112, uint8_t* dst96) {
    std::memset(dst96, 0, kPortDefSizeA17);
    std::memcpy(dst96, src112, 40);
    writeU32(dst96, 0, kPortDefSizeA17);
    uint32_t eDomain = readU32(src112, 36);
    if (eDomain == 0) {
        std::memcpy(dst96 + 0x30, src112 + 0x38, 8);
    } else if (eDomain == 1) {
        std::memcpy(dst96 + 0x30, src112 + 0x38, 36);
    } else if (eDomain == 2) {
        std::memcpy(dst96 + 0x30, src112 + 0x38, 24);
    } else {
        writeU32(dst96, 0x28, readU32(src112, 0x28));
    }
    writeU32(dst96, 0x58, readU32(src112, 0x68)); // bBuffersContiguous
    writeU32(dst96, 0x5c, readU32(src112, 0x6c)); // nBufferAlignment
}

static Return<void> wrappedGetParameter(
    void* self,
    uint32_t index,
    const hidl_vec<uint8_t>& params,
    std::function<void(int32_t, const hidl_vec<uint8_t>&)> cb) {
    if (index == kOmxIndexParamPortDefinition && params.size() == kPortDefSizeA17) {
        uint8_t buf112[kPortDefSizeVndk34];
        convertPortDef96To112(params.data(), buf112);
        hidl_vec<uint8_t> vec112;
        vec112.setToExternal(buf112, kPortDefSizeVndk34);
        return gOrigGetParameter(
            self, index, vec112,
            [&cb](int32_t status, const hidl_vec<uint8_t>& out112) {
                if (out112.size() == kPortDefSizeVndk34) {
                    uint8_t buf96[kPortDefSizeA17];
                    convertPortDef112To96(out112.data(), buf96);
                    hidl_vec<uint8_t> vec96;
                    vec96.setToExternal(buf96, kPortDefSizeA17);
                    cb(status, vec96);
                } else {
                    cb(status, out112);
                }
            });
    }
    return gOrigGetParameter(self, index, params, std::move(cb));
}

static Return<int32_t> wrappedSetParameter(
    void* self,
    uint32_t index,
    const hidl_vec<uint8_t>& params) {
    if (index == kOmxIndexParamPortDefinition && params.size() == kPortDefSizeA17) {
        uint8_t buf112[kPortDefSizeVndk34];
        convertPortDef96To112(params.data(), buf112);
        hidl_vec<uint8_t> vec112;
        vec112.setToExternal(buf112, kPortDefSizeVndk34);
        return gOrigSetParameter(self, index, vec112);
    }
    return gOrigSetParameter(self, index, params);
}

static void installPortDefCompatHooks() {
    gOrigGetParameter = reinterpret_cast<GetParamFn>(dlsym(
        RTLD_DEFAULT,
        "_ZN7android8hardware5media3omx4V1_014implementation9TWOmxNode12getParameterEjRKNS0_8hidl_vecIhEENSt3__18functionIFvNS3_6StatusES9_EEE"));
    gOrigSetParameter = reinterpret_cast<SetParamFn>(dlsym(
        RTLD_DEFAULT,
        "_ZN7android8hardware5media3omx4V1_014implementation9TWOmxNode12setParameterEjRKNS0_8hidl_vecIhEE"));
    void** vt = reinterpret_cast<void**>(dlsym(
        RTLD_DEFAULT,
        "_ZTVN7android8hardware5media3omx4V1_014implementation9TWOmxNodeE"));

    if (!gOrigGetParameter || !gOrigSetParameter || !vt) {
        ALOGE("dlsym TWOmxNode symbols failed (%p, %p, %p): %s",
              gOrigGetParameter, gOrigSetParameter, vt, dlerror());
        return;
    }

    size_t pageSize = static_cast<size_t>(sysconf(_SC_PAGESIZE));
    uintptr_t start = reinterpret_cast<uintptr_t>(vt) & ~(pageSize - 1);
    uintptr_t end = (reinterpret_cast<uintptr_t>(vt + 47) + pageSize - 1) & ~(pageSize - 1);
    if (mprotect(reinterpret_cast<void*>(start), end - start, PROT_READ | PROT_WRITE) != 0) {
        ALOGE("mprotect TWOmxNode vtable RW failed");
        return;
    }

    int patched = 0;
    for (int i = 0; i < 47; ++i) {
        if (vt[i] == reinterpret_cast<void*>(gOrigGetParameter)) {
            vt[i] = reinterpret_cast<void*>(&wrappedGetParameter);
            ++patched;
        } else if (vt[i] == reinterpret_cast<void*>(gOrigSetParameter)) {
            vt[i] = reinterpret_cast<void*>(&wrappedSetParameter);
            ++patched;
        }
    }
    mprotect(reinterpret_cast<void*>(start), end - start, PROT_READ);
    ALOGI("Installed PortDef 96<->112 compat hooks on TWOmxNode (slots=%d)", patched);
}

struct RawSp {
    void* ptr;
};

static void* getRefBasePtr(void* obj) {
    const ssize_t* vptr = *reinterpret_cast<const ssize_t* const*>(obj);
    ssize_t vbase_off = vptr[-3];
    return reinterpret_cast<uint8_t*>(obj) + vbase_off;
}

int main() {
    ALOGI("Starting vendor.dolby.omx@1.0-service");
    installPortDefCompatHooks();
    android::hardware::configureRpcThreadpool(16, true);

    void* omx = HIDL_FETCH_IOmx("default");
    if (!omx) {
        ALOGE("HIDL_FETCH_IOmx returned null");
        return 1;
    }

    _ZNK7android7RefBase9incStrongEPKv(getRefBasePtr(omx), omx);
    RawSp spOmx{omx};

    std::string defaultName("default");
    int st1 = _ZN7android8hardware5media3omx4V1_04IOmx17registerAsServiceERKNSt3__112basic_stringIcNS5_11char_traitsIcEENS5_9allocatorIcEEEE(
        omx, defaultName);
    ALOGI("register IOmx/default status=%d", st1);

    void* storeMem = ::operator new(1024);
    std::memset(storeMem, 0, 1024);

    std::vector<std::string> searchDirs = {"/vendor/etc", "/odm/etc"};
    std::vector<std::string> xmlFiles = {"media_codecs.xml", "media_codecs_performance.xml"};
    _ZN7android8hardware5media3omx4V1_014implementation8OmxStoreC1ERKNS_2spINS3_4IOmxEEEPKcRKNSt3__16vectorINSD_12basic_stringIcNSD_11char_traitsIcEENSD_9allocatorIcEEEENSI_ISK_EEEESO_SC_(
        storeMem,
        &spOmx,
        "default",
        searchDirs,
        xmlFiles,
        "");

    _ZNK7android7RefBase9incStrongEPKv(getRefBasePtr(storeMem), storeMem);

    int st2 = _ZN7android8hardware5media3omx4V1_09IOmxStore17registerAsServiceERKNSt3__112basic_stringIcNS5_11char_traitsIcEENS5_9allocatorIcEEEE(
        storeMem, defaultName);
    ALOGI("register IOmxStore/default status=%d", st2);

    ALOGI("vendor.dolby.omx@1.0-service entering threadpool");
    android::hardware::joinRpcThreadpool();
    return 0;
}
