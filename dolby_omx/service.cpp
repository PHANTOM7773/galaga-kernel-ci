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

extern "C" void* HIDL_FETCH_IOmx(const char* name);

// IOmx::registerAsService(const std::string& name)
extern "C" int _ZN7android8hardware5media3omx4V1_04IOmx17registerAsServiceERKNSt3__112basic_stringIcNS5_11char_traitsIcEENS5_9allocatorIcEEEE(
    void* self,
    const std::string& name);

// IOmxStore::registerAsService(const std::string& name)
extern "C" int _ZN7android8hardware5media3omx4V1_09IOmxStore17registerAsServiceERKNSt3__112basic_stringIcNS5_11char_traitsIcEENS5_9allocatorIcEEEE(
    void* self,
    const std::string& name);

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

static void* getRefBasePtr(void* obj) {
    // In Itanium C++ ABI on AArch64, vbase_offset for virtual base (android::RefBase)
    // is stored at vptr[-3] (offset -0x18 from primary vtable pointer).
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
