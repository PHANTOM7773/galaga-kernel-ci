#include <android/log.h>
#include <cstdlib>
#include <cstring>
#include <new>
#include <stdint.h>
#include <string>
#include <vector>

#define LOG_TAG "vendor.dolby.omx"
#define ALOGI(...) __android_log_print(ANDROID_LOG_INFO, LOG_TAG, __VA_ARGS__)
#define ALOGE(...) __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, __VA_ARGS__)

namespace android {
namespace hardware {
void configureRpcThreadpool(size_t maxThreads, bool callerWillJoin);
void joinRpcThreadpool();
}
}

extern "C" int _ZN7android8hardware7details25registerAsServiceInternalERKNS_2spINS_4hidl4base4V1_05IBaseEEERKNSt3__112basic_stringIcNSA_11char_traitsIcEENSA_9allocatorIcEEEE(
    const void* spIBase,
    const std::string& name);

extern "C" void* HIDL_FETCH_IOmx(const char* name);

// OmxStore constructor in VNDK v34 libstagefright_omx.so:
// OmxStore(const sp<IOmx>& omx, const char* owner,
//          const std::vector<std::string>& searchDirs,
//          const std::vector<std::string>& xmlFiles,
//          const char* xmlProfilingResultsPath)
extern "C" void _ZN7android8hardware5media3omx4V1_014implementation8OmxStoreC1ERKNS_2spINS3_4IOmxEEEPKcRKNSt3__16vectorINSD_12basic_stringIcNSD_11char_traitsIcEENSD_9allocatorIcEEEENSI_ISK_EEEESO_SC_(
    void* self,
    const void* spOmx,
    const char* owner,
    const std::vector<std::string>& searchDirs,
    const std::vector<std::string>& xmlFiles,
    const char* profilingXml);

// android::RefBase::incStrong(const void* id) const
extern "C" void _ZNK7android7RefBase9incStrongEPKv(const void* self, const void* id);

struct RawSp {
    void* ptr;
};

static void* getVBasePtr(void* obj) {
    // In Itanium C++ ABI on AArch64, vbase_offset for first virtual base (IBase)
    // is at vptr[-3] (offset -0x18 from vtable pointer).
    const ssize_t* vptr = *reinterpret_cast<const ssize_t* const*>(obj);
    ssize_t vbase_off = vptr[-3];
    return reinterpret_cast<uint8_t*>(obj) + vbase_off;
}

int main() {
    ALOGI("Starting vendor.dolby.omx@1.0-service");
    android::hardware::configureRpcThreadpool(16, true);

    void* omx = HIDL_FETCH_IOmx("default");
    if (!omx) {
        ALOGE("HIDL_FETCH_IOmx returned null");
        return 1;
    }

    // Increment RefBase strong count on Omx before wrapping in sp<IOmx> / sp<IBase>
    void* omxBase = getVBasePtr(omx);
    _ZNK7android7RefBase9incStrongEPKv(omxBase, omx);

    RawSp spOmx{omx};
    RawSp spOmxBase{omxBase};

    std::string defaultName("default");
    int st1 = _ZN7android8hardware7details25registerAsServiceInternalERKNS_2spINS_4hidl4base4V1_05IBaseEEERKNSt3__112basic_stringIcNSA_11char_traitsIcEENSA_9allocatorIcEEEE(
        &spOmxBase, defaultName);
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
        "/data/vendor/media/media_codecs_profiling_results.xml");

    void* storeBase = getVBasePtr(storeMem);
    _ZNK7android7RefBase9incStrongEPKv(storeBase, storeMem);
    RawSp spStoreBase{storeBase};

    int st2 = _ZN7android8hardware7details25registerAsServiceInternalERKNS_2spINS_4hidl4base4V1_05IBaseEEERKNSt3__112basic_stringIcNSA_11char_traitsIcEENSA_9allocatorIcEEEE(
        &spStoreBase, defaultName);
    ALOGI("register IOmxStore/default status=%d", st2);

    ALOGI("vendor.dolby.omx@1.0-service entering threadpool");
    android::hardware::joinRpcThreadpool();
    return 0;
}
