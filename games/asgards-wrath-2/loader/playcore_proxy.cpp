#include <android/log.h>
#include <dlfcn.h>
#include <pthread.h>
#include <cstdio>
#include <cstdarg>
#include <string>
#include <cstdint>

static void proxy_log(int prio, const char* fmt, ...) {
    char buf[512];
    va_list ap;
    va_start(ap, fmt);
    std::vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    __android_log_print(prio, "ComfortWrath2", "%s", buf);
    FILE* f = std::fopen("/sdcard/Android/data/com.Sanzaru.Wrath2/files/comfort_teleport.log", "a");
    if (f) {
        std::fprintf(f, "[proxy] %s\n", buf);
        std::fclose(f);
    }
}
#define LOGI(...) proxy_log(ANDROID_LOG_INFO, __VA_ARGS__)
#define LOGE(...) proxy_log(ANDROID_LOG_ERROR, __VA_ARGS__)

static void* g_orig = nullptr;
static pthread_once_t g_once = PTHREAD_ONCE_INIT;

static std::string get_self_dir() {
    Dl_info info{};
    if (dladdr((void*)&get_self_dir, &info) && info.dli_fname) {
        std::string p(info.dli_fname);
        auto pos = p.find_last_of('/');
        if (pos != std::string::npos) return p.substr(0, pos);
    }
    return "";
}

static void* load_mod_thread(void* arg) {
    auto* dir = reinterpret_cast<std::string*>(arg);
    std::string mod_path = dir->empty() ? "libcomfort_wrath2.so" : (*dir + "/libcomfort_wrath2.so");
    delete dir;
    void* h = dlopen(mod_path.c_str(), RTLD_NOW | RTLD_LOCAL);
    if (!h) {
        LOGE("Failed to dlopen %s: %s", mod_path.c_str(), dlerror());
        return nullptr;
    }
    using InitFn = void(*)();
    auto init = reinterpret_cast<InitFn>(dlsym(h, "ComfortWrath2_Init"));
    if (init) {
        LOGI("Calling ComfortWrath2_Init");
        init();
    }
    return nullptr;
}

static void init_orig_once() {
    std::string dir = get_self_dir();
    std::string orig_path = dir.empty() ? "libplaycore_orig.so" : (dir + "/libplaycore_orig.so");
    g_orig = dlopen(orig_path.c_str(), RTLD_NOW | RTLD_LOCAL);
    if (!g_orig) {
        LOGE("Failed to dlopen %s: %s", orig_path.c_str(), dlerror());
    } else {
        LOGI("Loaded libplaycore_orig.so handle=%p", g_orig);
    }
    pthread_t tid;
    auto* dir_copy = new std::string(dir);
    if (pthread_create(&tid, nullptr, load_mod_thread, dir_copy) == 0) {
        pthread_detach(tid);
    } else {
        delete dir_copy;
    }
}

__attribute__((constructor)) static void playcore_proxy_ctor() {
    LOGI("libplaycore.so proxy constructor entered");
    pthread_once(&g_once, init_orig_once);
}

static void* resolve_sym(const char* name) {
    pthread_once(&g_once, init_orig_once);
    return g_orig ? dlsym(g_orig, name) : nullptr;
}

// Generic 6-arg forwarding thunk (covers every C PlayCore function cleanly on AAPCS64)
using GenericFn = intptr_t(*)(intptr_t, intptr_t, intptr_t, intptr_t, intptr_t, intptr_t);
#define FWD(name) \
extern "C" __attribute__((visibility("default"))) \
intptr_t name(intptr_t a0, intptr_t a1, intptr_t a2, intptr_t a3, intptr_t a4, intptr_t a5) { \
    static GenericFn fn = nullptr; \
    if (!fn) fn = reinterpret_cast<GenericFn>(resolve_sym(#name)); \
    return fn ? fn(a0, a1, a2, a3, a4, a5) : 0; \
}

FWD(AssetPackDownloadState_destroy)
FWD(AssetPackDownloadState_getBytesDownloaded)
FWD(AssetPackDownloadState_getStatus)
FWD(AssetPackDownloadState_getTotalBytesToDownload)
FWD(AssetPackLocation_destroy)
FWD(AssetPackLocation_getAssetsPath)
FWD(AssetPackLocation_getStorageMethod)
FWD(AssetPackManager_cancelDownload)
FWD(AssetPackManager_destroy)
FWD(AssetPackManager_getAssetPackLocation)
FWD(AssetPackManager_getDownloadState)
FWD(AssetPackManager_getShowCellularDataConfirmationStatus)
FWD(AssetPackManager_init)
FWD(AssetPackManager_onPause)
FWD(AssetPackManager_onResume)
FWD(AssetPackManager_requestDownload)
FWD(AssetPackManager_requestInfo)
FWD(AssetPackManager_requestRemoval)
FWD(AssetPackManager_showCellularDataConfirmation)
