#include "CameraServiceExtFactory.h"
#include <dlfcn.h>
#include <log/log.h>

namespace android {

void* CameraServiceExtFactory::sFunctionTable = nullptr;
void* CameraServiceExtFactory::sExtObject = nullptr;
int (*CameraServiceExtFactory::sOnTransactFunc)(void*, uint32_t, const Parcel&, Parcel*, uint32_t) = nullptr;

void CameraServiceExtFactory::ensureLoaded() {
    if (sFunctionTable != nullptr) return;

    const char* libPath = "system_ext/lib64/libcsextimpl.so";
    void* handle = dlopen(libPath, RTLD_NOW);
    if (handle == nullptr) {
        ALOGE("CameraServiceExtFactory: dlopen failed: %s", dlerror());
        return;
    }
    ALOGI("CameraServiceExtFactory: dlopen succeeded, handle=%p", handle);

    typedef void* (*GetFactoryFunc)();
    GetFactoryFunc getExtFactoryImpl = (GetFactoryFunc)dlsym(handle, "getExtFactoryImpl");
    if (getExtFactoryImpl == nullptr) {
        ALOGE("CameraServiceExtFactory: dlsym getExtFactoryImpl failed: %s", dlerror());
        dlclose(handle);
        return;
    }
    ALOGI("CameraServiceExtFactory: getExtFactoryImpl at %p", getExtFactoryImpl);

    // getExtFactoryImpl returns the ExtFactory* singleton directly.
    // vtable[0] = getCameraServiceExt() -> returns CameraServiceExt* (the real extension object).
    void* extFactory = getExtFactoryImpl();
    if (extFactory == nullptr) {
        ALOGE("CameraServiceExtFactory: getExtFactoryImpl returned null");
        dlclose(handle);
        return;
    }
    ALOGI("CameraServiceExtFactory: ExtFactory singleton at %p", extFactory);

    // Invoke getCameraServiceExt via vtable[0] to get the real extension object.
    using GetCameraServiceExtFunc = void* (*)(void*);
    GetCameraServiceExtFunc getCameraServiceExt = *(GetCameraServiceExtFunc*)extFactory;
    if (getCameraServiceExt == nullptr) {
        ALOGE("CameraServiceExtFactory: vtable[0] (getCameraServiceExt) is null");
        dlclose(handle);
        return;
    }

    sExtObject = getCameraServiceExt(extFactory);
    if (sExtObject == nullptr) {
        ALOGE("CameraServiceExtFactory: getCameraServiceExt returned null");
        dlclose(handle);
        return;
    }
    ALOGI("CameraServiceExtFactory: real extension object (CameraServiceExt) at %p", sExtObject);

    // Store ExtFactory* as the function table (for compatibility with getInstance())
    sFunctionTable = extFactory;

    // Resolve onTransact for direct calls
    sOnTransactFunc = (int (*)(void*, uint32_t, const Parcel&, Parcel*, uint32_t))
        dlsym(handle, "_ZN7android20CameraServiceExtImpl10onTransactEjRKNS_6ParcelEPS1_j");
    if (sOnTransactFunc == nullptr) {
        ALOGE("CameraServiceExtFactory: dlsym onTransact failed: %s", dlerror());
    } else {
        ALOGI("CameraServiceExtFactory: onTransact found at %p", sOnTransactFunc);
    }
}

void* CameraServiceExtFactory::getInstance() {
    ensureLoaded();
    return sFunctionTable;  // returns ExtFactory* singleton (may be null)
}

int CameraServiceExtFactory::onTransact(uint32_t code, const Parcel& data, Parcel* reply, uint32_t flags) {
    ensureLoaded();
    if (sExtObject == nullptr) {
        ALOGE("CameraServiceExtFactory::onTransact: extension object not initialized");
        return -1;
    }

    if (sOnTransactFunc == nullptr) {
        ALOGE("CameraServiceExtFactory::onTransact: no function pointer");
        return -1;
    }
    return sOnTransactFunc(sExtObject, code, data, reply, flags);
}

CameraServiceExtFactory::~CameraServiceExtFactory() {
    // No cleanup needed – the extension library manages its own singleton.
    ALOGV("CameraServiceExtFactory destructor (stub)");
}

} // namespace android
