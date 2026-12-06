#include <android/log.h>
#include <dlfcn.h>
#include <jni.h>
#include <pthread.h>
#include <cstdio>
#include <cstdarg>
#include <string>

static void proxy_log(int prio, const char* fmt, ...) {
    char buf[512];
    va_list ap;
    va_start(ap, fmt);
    std::vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    __android_log_print(prio, "ComfortBatman", "%s", buf);
    FILE* f = std::fopen("/sdcard/Android/data/com.camouflaj.manta/files/comfort_teleport.log", "a");
    if (f) {
        std::fprintf(f, "[proxy] %s\n", buf);
        std::fclose(f);
    }
}
#define LOGI(...) proxy_log(ANDROID_LOG_INFO, __VA_ARGS__)
#define LOGE(...) proxy_log(ANDROID_LOG_ERROR, __VA_ARGS__)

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
    std::string mod_path = dir->empty() ? "libcomfort_batman.so" : (*dir + "/libcomfort_batman.so");
    delete dir;
    void* h = dlopen(mod_path.c_str(), RTLD_NOW | RTLD_LOCAL);
    if (!h) {
        LOGE("Failed to dlopen %s: %s", mod_path.c_str(), dlerror());
        return nullptr;
    }
    using InitFn = void(*)();
    auto init = reinterpret_cast<InitFn>(dlsym(h, "ComfortMod_Init"));
    if (init) {
        LOGI("Calling ComfortMod_Init from %s", mod_path.c_str());
        init();
    } else {
        LOGI("Loaded %s (no ComfortMod_Init export)", mod_path.c_str());
    }
    return nullptr;
}

extern "C" JNIEXPORT jint JNICALL JNI_OnLoad(JavaVM* vm, void* reserved) {
    LOGI("libmain.so proxy JNI_OnLoad entered");
    std::string dir = get_self_dir();
    std::string orig_path = dir.empty() ? "libmain_orig.so" : (dir + "/libmain_orig.so");

    void* orig = dlopen(orig_path.c_str(), RTLD_NOW | RTLD_GLOBAL);
    if (!orig) {
        LOGE("CRITICAL: failed to dlopen %s: %s", orig_path.c_str(), dlerror());
        return JNI_ERR;
    }
    using OnLoadFn = jint(*)(JavaVM*, void*);
    auto orig_onload = reinterpret_cast<OnLoadFn>(dlsym(orig, "JNI_OnLoad"));
    if (!orig_onload) {
        LOGE("CRITICAL: libmain_orig.so missing JNI_OnLoad");
        return JNI_ERR;
    }

    jint res = orig_onload(vm, reserved);
    LOGI("libmain_orig.so JNI_OnLoad returned %d", res);

    pthread_t tid;
    auto* dir_copy = new std::string(dir);
    if (pthread_create(&tid, nullptr, load_mod_thread, dir_copy) == 0) {
        pthread_detach(tid);
    } else {
        delete dir_copy;
    }
    return res;
}
