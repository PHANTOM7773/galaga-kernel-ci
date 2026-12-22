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
#include <string.h>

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
