#include <android/log.h>
#include <dlfcn.h>
#include <pthread.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <atomic>

#include "../../../quest-common/arm64_hook.h"
#include "../../../quest-common/input_gate.h"
#include "../../../quest-common/teleport_math.h"
#include "../../../quest-common/live_roundtrip.h"
#include "runtime_ready.h"
#include "movement_policy.h"

namespace {

static constexpr const char* kLogPath = "/sdcard/Android/data/com.camouflaj.manta/files/comfort_teleport.log";
#ifdef COMFORT_TEST
static constexpr const char* kCmdPath = "inbox.txt";
static constexpr const char* kResPath = "result.txt";
#else
static constexpr const char* kCmdPath = "/sdcard/Android/data/com.camouflaj.manta/files/comfort_test_inbox.txt";
static constexpr const char* kResPath = "/sdcard/Android/data/com.camouflaj.manta/files/comfort_test_result.txt";
#endif

static double MonoSeconds() {
    struct timespec ts{};
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return static_cast<double>(ts.tv_sec) + static_cast<double>(ts.tv_nsec) * 1e-9;
}

static void ModLog(int prio, const char* level, const char* fmt, ...) {
    char buf[768];
    va_list ap;
    va_start(ap, fmt);
    std::vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
#ifndef COMFORT_TEST
    __android_log_print(prio, "ComfortBatman", "%s", buf);
    FILE* f = std::fopen(kLogPath, "a");
    if (f) {
        std::fprintf(f, "[%.2f][%s] %s\n", MonoSeconds(), level, buf);
        std::fclose(f);
    }
#endif
}

#define LOGI(...) ModLog(ANDROID_LOG_INFO,  "I", __VA_ARGS__)
#define LOGW(...) ModLog(ANDROID_LOG_WARN,  "W", __VA_ARGS__)
#define LOGE(...) ModLog(ANDROID_LOG_ERROR, "E", __VA_ARGS__)

using comfort::Vec3;
using comfort::RayHit;
using comfort::LandingResult;
using comfort::PhysicsCallbacks;
using comfort::TeleportSolver;
using comfort::InputGate;
using comfort::StickAction;
using comfort::TeleportMode;
using comfort::ModConfig;

struct Vec2 { float x, y; };
struct Quat { float x, y, z, w; };
struct Color { float r, g, b, a; };
struct UnityRay { Vec3 origin; Vec3 direction; };

// Unity 2022.3 RaycastHit (44 bytes)
struct UnityRaycastHit {
    Vec3 point;
    Vec3 normal;
    uint32_t face_id;
    float distance;
    Vec2 uv;
    int32_t collider_id;
};

static Vec3 QuatRotate(const Quat& q, const Vec3& v) {
    Vec3 u{q.x, q.y, q.z};
    float s = q.w;
    float uv = u.Dot(v);
    float uu = u.Dot(u);
    Vec3 cross{
        u.y * v.z - u.z * v.y,
        u.z * v.x - u.x * v.z,
        u.x * v.y - u.y * v.x
    };
    return u * (2.0f * uv) + v * (s * s - uu) + cross * (2.0f * s);
}

// ============================================================================
// IL2CPP Dynamic API Table
// ============================================================================
struct Il2CppApi {
    void* (*get_corlib)() = nullptr;
    void* (*domain_get)() = nullptr;
    void* (*thread_attach)(void*) = nullptr;
    void  (*thread_detach)(void*) = nullptr;
    void** (*domain_get_assemblies)(void*, size_t*) = nullptr;
    void* (*assembly_get_image)(void*) = nullptr;
    const char* (*image_get_name)(void*) = nullptr;
    void* (*class_from_name)(void*, const char*, const char*) = nullptr;
    const char* (*class_get_name)(void*) = nullptr;
    void* (*class_get_method_from_name)(void*, const char*, int) = nullptr;
    void* (*class_get_methods)(void*, void**) = nullptr;
    const char* (*method_get_name)(void*) = nullptr;
    uint32_t (*method_get_param_count)(void*) = nullptr;
    void* (*method_get_param)(void*, uint32_t) = nullptr;
    char* (*type_get_name)(void*) = nullptr;
    void* (*class_get_type)(void*) = nullptr;
    void* (*type_get_object)(void*) = nullptr;
    void* (*class_get_field_from_name)(void*, const char*) = nullptr;
    size_t (*field_get_offset)(void*) = nullptr;
    void (*field_static_get_value)(void*, void*) = nullptr;
    int32_t (*class_value_size)(void*, uint32_t*) = nullptr;
    void* (*object_get_class)(void*) = nullptr;
    void* (*object_new)(void*) = nullptr;
    void* (*object_unbox)(void*) = nullptr;
    void* (*string_new)(const char*) = nullptr;
    void* (*runtime_invoke)(void*, void*, void**, void**) = nullptr;
    void* (*resolve_icall)(const char*) = nullptr;
    uint32_t (*gchandle_new)(void*, bool) = nullptr;
    void* (*gchandle_get_target)(uint32_t) = nullptr;
    void (*gchandle_free)(uint32_t) = nullptr;
    void (*free_fn)(void*) = nullptr;

    bool Load(void* lib) {
        #define SYM(field, name) field = reinterpret_cast<decltype(field)>(dlsym(lib, name)); if (!field) { LOGE("Missing %s", name); return false; }
        SYM(get_corlib, "il2cpp_get_corlib");
        SYM(domain_get, "il2cpp_domain_get");
        SYM(thread_attach, "il2cpp_thread_attach");
        SYM(thread_detach, "il2cpp_thread_detach");
        SYM(domain_get_assemblies, "il2cpp_domain_get_assemblies");
        SYM(assembly_get_image, "il2cpp_assembly_get_image");
        SYM(image_get_name, "il2cpp_image_get_name");
        SYM(class_from_name, "il2cpp_class_from_name");
        SYM(class_get_name, "il2cpp_class_get_name");
        SYM(class_get_method_from_name, "il2cpp_class_get_method_from_name");
        SYM(class_get_methods, "il2cpp_class_get_methods");
        SYM(method_get_name, "il2cpp_method_get_name");
        SYM(method_get_param_count, "il2cpp_method_get_param_count");
        SYM(method_get_param, "il2cpp_method_get_param");
        SYM(type_get_name, "il2cpp_type_get_name");
        SYM(class_get_type, "il2cpp_class_get_type");
        SYM(type_get_object, "il2cpp_type_get_object");
        SYM(class_get_field_from_name, "il2cpp_class_get_field_from_name");
        SYM(field_get_offset, "il2cpp_field_get_offset");
        SYM(field_static_get_value, "il2cpp_field_static_get_value");
        SYM(class_value_size, "il2cpp_class_value_size");
        SYM(object_get_class, "il2cpp_object_get_class");
        SYM(object_new, "il2cpp_object_new");
        SYM(object_unbox, "il2cpp_object_unbox");
        SYM(string_new, "il2cpp_string_new");
        SYM(runtime_invoke, "il2cpp_runtime_invoke");
        SYM(resolve_icall, "il2cpp_resolve_icall");
        SYM(gchandle_new, "il2cpp_gchandle_new");
        SYM(gchandle_get_target, "il2cpp_gchandle_get_target");
        SYM(gchandle_free, "il2cpp_gchandle_free");
        free_fn = reinterpret_cast<decltype(free_fn)>(dlsym(lib, "il2cpp_free"));
        #undef SYM
        return true;
    }

    void* FindImage(void* domain, const char* target_name) {
        size_t count = 0;
        void** asms = domain_get_assemblies(domain, &count);
        if (!asms) return nullptr;
        for (size_t i = 0; i < count; ++i) {
            if (!asms[i]) continue;
            void* img = assembly_get_image(asms[i]);
            const char* n = img ? image_get_name(img) : nullptr;
            if (n && std::strcmp(n, target_name) == 0) return img;
        }
        return nullptr;
    }

    // Find method overload by name + exact param count + optional first param type substring
    void* FindMethod(void* klass, const char* name, int argc, const char* param0_sub = nullptr) {
        if (!klass) return nullptr;
        void* iter = nullptr;
        while (void* m = class_get_methods(klass, &iter)) {
            const char* mn = method_get_name(m);
            if (!mn || std::strcmp(mn, name) != 0) continue;
            if (static_cast<int>(method_get_param_count(m)) != argc) continue;
            if (param0_sub && argc > 0) {
                void* pt = method_get_param(m, 0);
                char* tn = pt ? type_get_name(pt) : nullptr;
                bool ok = (tn && std::strstr(tn, param0_sub) != nullptr);
                if (tn && free_fn) free_fn(tn);
                if (!ok) continue;
            }
            return m;
        }
        return nullptr;
    }

    static void* GetMethodPtr(void* method) {
        return method ? *reinterpret_cast<void**>(method) : nullptr;
    }

    int32_t FieldOffset(void* klass, const char* fname, bool is_valuetype = false) {
        if (!klass) return -1;
        void* f = class_get_field_from_name(klass, fname);
        if (!f) return -1;
        size_t off = field_get_offset(f);
        if (is_valuetype && off >= 0x10) off -= 0x10;
        return static_cast<int32_t>(off);
    }
};

static Il2CppApi g_il2cpp;
static ModConfig g_cfg;
static TeleportMode g_mode = TeleportMode::Normal;
static InputGate g_gate;
static TeleportSolver g_solver;

// Resolved classes, methods, offsets, and icalls
struct BatmanRefs {
    // Classes
    void* kGamePawn = nullptr;
    void* kPlayerPawn = nullptr;
    void* kTurnController = nullptr;
    void* kTeleportPlayerPawn = nullptr;
    void* kClimbMovement = nullptr;
    void* kDodgeMovement = nullptr;
    void* kInputMove = nullptr;
    void* kCharacterRig = nullptr;
    void* kComponent = nullptr;
    void* kTransform = nullptr;
    void* kGameObject = nullptr;
    void* kLineRenderer = nullptr;
    void* kRenderer = nullptr;
    void* kMaterial = nullptr;
    void* kShader = nullptr;
    void* kObject = nullptr;

    // Methods
    void* mGamePawn_InputMovementUpdate = nullptr;
    void* mGamePawn_get_CurrentMovement = nullptr;
    void* mGamePawn_get_StandardMovement = nullptr;
    void* mGamePawn_get_CharacterRig = nullptr;
    void* mGamePawn_get_GroundLayers = nullptr;
    void* mGamePawn_get_GroundPos = nullptr;
    void* mGamePawn_get_InDefeatedState = nullptr;
    void* mGamePawn_IsMovementChangeBlocked = nullptr;
    void* mGamePawn_StartMovement = nullptr;
    void* mGamePawn_get_GamePawnRefs = nullptr;
    void* mGamePawnRefs_get_DodgeMovement = nullptr;

    void* mPlayerPawn_get_PlayerHead = nullptr;
    void* mPlayerPawn_get_LeftHandTracker = nullptr;
    void* mPlayerPawn_get_TurnController = nullptr;
    void* mPlayerPawn_HapticRumble = nullptr;
    void* mPlayerPawn_SnapTrackers = nullptr;

    void* mTurnController_ApplyLocomotion = nullptr;
    void* mTurnController_UpdateSmoothTurn = nullptr;

    void* mTeleportPlayerPawn_Teleport3 = nullptr; // (PlayerPawn, Transform, bool)
    void* mClimbMovement_EndHold = nullptr;        // (Handedness)

    void* mCharacterRig_set_Velocity = nullptr;
    void* mCharacterRig_set_LandingBounceDisabled = nullptr;

    void* mComponent_get_transform = nullptr;
    void* mGameObject_ctor_name = nullptr;
    void* mGameObject_AddComponent = nullptr;
    void* mGameObject_SetActive = nullptr;
    void* mGameObject_get_transform = nullptr;
    void* mGameObject_set_layer = nullptr;
    void* mTransform_SetParent = nullptr;
    void* mObject_DontDestroyOnLoad = nullptr;
    void* mShader_Find = nullptr;
    void* mMaterial_ctor_shader = nullptr;
    void* mMaterial_SetColor_name = nullptr;
    void* mRenderer_set_sharedMaterial = nullptr;
    void* mRenderer_set_enabled = nullptr;
    void* mRenderer_set_shadowCastingMode = nullptr;
    void* mRenderer_set_receiveShadows = nullptr;
    void* mLine_set_useWorldSpace = nullptr;
    void* mLine_set_startWidth = nullptr;
    void* mLine_set_endWidth = nullptr;
    void* mLine_set_numCapVertices = nullptr;
    void* mLine_set_positionCount = nullptr;
    void* mLine_SetPosition = nullptr;
    void* mLine_set_startColor = nullptr;
    void* mLine_set_endColor = nullptr;

    // Direct Unity icalls (fast, zero-allocation!)
    void  (*icall_get_defaultPhysicsScene)(int32_t* out_scene) = nullptr;
    bool  (*icall_Raycast)(const int32_t* scene, const UnityRay* ray, float maxDist, UnityRaycastHit* hit, int32_t layerMask, int32_t qti) = nullptr;
    bool  (*icall_RaycastTest)(const int32_t* scene, const UnityRay* ray, float maxDist, int32_t layerMask, int32_t qti) = nullptr;
    void  (*icall_Transform_get_position)(void* tr, Vec3* out_pos) = nullptr;
    void  (*icall_Transform_set_position)(void* tr, const Vec3* pos) = nullptr;
    void  (*icall_Transform_get_rotation)(void* tr, Quat* out_rot) = nullptr;
    void  (*icall_Transform_set_rotation)(void* tr, const Quat* rot) = nullptr;
    float (*icall_Time_get_realtimeSinceStartup)() = nullptr;
    float (*icall_Time_get_timeScale)() = nullptr;

    // Field offsets
    int32_t input_move_size = 0;
    int32_t off_primaryJoystick = -1;
    int32_t off_primaryJoystickRaw = -1;
    int32_t off_primaryJoystickPress = -1;
    int32_t off_sprintTrigger = -1;
    int32_t off_sprintHeld = -1;

    int32_t off_tc_currTurnMethod = -1;
    int32_t snap_turn_method_val = 0;
    int32_t haptic_left_val = 1; // Manta.Handedness.Left = 1 (or ExclusiveHandedness.Left = 0, checked at init)
    int32_t climb_left_val = 0;
    int32_t climb_right_val = 1;

    int32_t off_tp_doTeleportOnEnable = -1;
    int32_t off_rig_ceilingLayers = -1;
    int32_t off_dodge_sideStepDur = -1;
    int32_t off_dodge_duckDur = -1;
};

static BatmanRefs g_refs;

// Persistent Unity scene helpers (GC-handle rooted so Unity GC never collects them)
struct UnityVisuals {
    uint32_t h_root = 0;
    uint32_t h_dest_tr = 0;
    uint32_t h_teleporter = 0;
    uint32_t h_material = 0;
    uint32_t h_arc_line = 0;
    uint32_t h_ring_line = 0;
    uint32_t h_ring_renderer = 0;
    uint32_t h_beacon_line = 0;
    bool created = false;
    bool visible = false;
    Vec3 arc_pts[TeleportSolver::kMaxArcPoints];
    int arc_count = 0;

    // A successful void IL2CPP method and an exception both return null.
    static bool InvokeVoid(void* method, void* obj, void** params) {
        if (!method) return false;
        void* exc = nullptr;
        g_il2cpp.runtime_invoke(method, obj, params, &exc);
        if (exc) LOGW("IL2CPP exception invoking %s", g_il2cpp.method_get_name(method));
        return exc == nullptr;
    }

    static void* Invoke(void* method, void* obj, void** params = nullptr) {
        if (!method) return nullptr;
        void* exc = nullptr;
        void* ret = g_il2cpp.runtime_invoke(method, obj, params, &exc);
        if (exc) {
            LOGW("IL2CPP exception invoking %s", g_il2cpp.method_get_name(method));
            return nullptr;
        }
        return ret;
    }

    static bool IsUnityAlive(void* obj) {
        if (!obj) return false;
        // UnityEngine.Object.m_CachedPtr is at offset +0x10 on 64-bit IL2CPP
        void* cached_ptr = *reinterpret_cast<void**>(reinterpret_cast<uint8_t*>(obj) + 0x10);
        return cached_ptr != nullptr;
    }

    void EnsureCreated() {
        if (created) {
            void* root = h_root ? g_il2cpp.gchandle_get_target(h_root) : nullptr;
            if (IsUnityAlive(root)) return;
            // Scene or teardown destroyed it; re-create cleanly
            if (h_root) g_il2cpp.gchandle_free(h_root);
            if (h_dest_tr) g_il2cpp.gchandle_free(h_dest_tr);
            if (h_teleporter) g_il2cpp.gchandle_free(h_teleporter);
            if (h_material) g_il2cpp.gchandle_free(h_material);
            if (h_arc_line) g_il2cpp.gchandle_free(h_arc_line);
            if (h_ring_line) g_il2cpp.gchandle_free(h_ring_line);
            if (h_ring_renderer) g_il2cpp.gchandle_free(h_ring_renderer);
            if (h_beacon_line) g_il2cpp.gchandle_free(h_beacon_line);
            h_root = h_dest_tr = h_teleporter = h_material = h_arc_line = h_ring_line = h_ring_renderer = h_beacon_line = 0;
            created = false;
            visible = false;
        }

        auto make_go = [](const char* name) -> void* {
            void* go = g_il2cpp.object_new(g_refs.kGameObject);
            if (!go) return nullptr;
            void* s = g_il2cpp.string_new(name);
            void* args[1] = {s};
            Invoke(g_refs.mGameObject_ctor_name, go, args);
            return go;
        };

        auto add_comp = [](void* go, void* klass) -> void* {
            if (!go || !klass) return nullptr;
            void* sys_type = g_il2cpp.type_get_object(g_il2cpp.class_get_type(klass));
            if (!sys_type) return nullptr;
            void* args[1] = {sys_type};
            return Invoke(g_refs.mGameObject_AddComponent, go, args);
        };

        void* root = make_go("ComfortTeleport_BatmanRoot");
        if (!IsUnityAlive(root)) return;
        {
            // Keep inactive while attaching TeleportPlayerPawn so OnEnable doesn't auto-teleport!
            bool act = false;
            void* a[1] = {&act};
            Invoke(g_refs.mGameObject_SetActive, root, a);
        }
        {
            void* a[1] = {root};
            Invoke(g_refs.mObject_DontDestroyOnLoad, nullptr, a);
        }

        // Attach TeleportPlayerPawn safely with _doTeleportOnEnable = false
        void* tp = add_comp(root, g_refs.kTeleportPlayerPawn);
        if (tp && g_refs.off_tp_doTeleportOnEnable >= 0) {
            *reinterpret_cast<uint8_t*>(reinterpret_cast<uint8_t*>(tp) + g_refs.off_tp_doTeleportOnEnable) = 0;
        }

        // Destination anchor child
        void* root_tr = Invoke(g_refs.mGameObject_get_transform, root);
        void* dest_go = make_go("ComfortTeleport_DestAnchor");
        void* dest_tr = dest_go ? Invoke(g_refs.mGameObject_get_transform, dest_go) : nullptr;
        if (dest_tr && root_tr && g_refs.mTransform_SetParent) {
            bool world_stays = false;
            void* a[2] = {root_tr, &world_stays};
            Invoke(g_refs.mTransform_SetParent, dest_tr, a);
        }

        // Find unlit stereo-safe shader
        const char* shader_names[] = {
            "Universal Render Pipeline/Particles/Unlit",
            "Universal Render Pipeline/Unlit",
            "Sprites/Default",
            "Unlit/Color",
            "Hidden/Internal-Colored"
        };
        void* shader = nullptr;
        for (const char* sn : shader_names) {
            void* s = g_il2cpp.string_new(sn);
            void* a[1] = {s};
            shader = Invoke(g_refs.mShader_Find, nullptr, a);
            if (IsUnityAlive(shader)) {
                LOGI("Aim shader selected: %s", sn);
                break;
            }
        }
        void* mat = nullptr;
        if (IsUnityAlive(shader) && g_refs.mMaterial_ctor_shader) {
            mat = g_il2cpp.object_new(g_refs.kMaterial);
            void* a[1] = {shader};
            Invoke(g_refs.mMaterial_ctor_shader, mat, a);
        }

        auto make_line = [&](const char* name, float width) -> void* {
            void* go = make_go(name);
            if (!go) return nullptr;
            int32_t layer = 2; // IgnoreRaycast
            if (g_refs.mGameObject_set_layer) {
                void* la[1] = {&layer};
                Invoke(g_refs.mGameObject_set_layer, go, la);
            }
            void* tr = Invoke(g_refs.mGameObject_get_transform, go);
            if (tr && root_tr && g_refs.mTransform_SetParent) {
                bool ws = false;
                void* pa[2] = {root_tr, &ws};
                Invoke(g_refs.mTransform_SetParent, tr, pa);
            }
            void* lr = add_comp(go, g_refs.kLineRenderer);
            if (!lr) return nullptr;
            if (IsUnityAlive(mat) && g_refs.mRenderer_set_sharedMaterial) {
                void* ma[1] = {mat};
                Invoke(g_refs.mRenderer_set_sharedMaterial, lr, ma);
            }
            bool btrue = true, bfalse = false;
            int32_t caps = 4, shadow_off = 0;
            if (g_refs.mLine_set_useWorldSpace) { void* a[1] = {&btrue}; Invoke(g_refs.mLine_set_useWorldSpace, lr, a); }
            if (g_refs.mLine_set_startWidth) { void* a[1] = {&width}; Invoke(g_refs.mLine_set_startWidth, lr, a); }
            if (g_refs.mLine_set_endWidth) { void* a[1] = {&width}; Invoke(g_refs.mLine_set_endWidth, lr, a); }
            if (g_refs.mLine_set_numCapVertices) { void* a[1] = {&caps}; Invoke(g_refs.mLine_set_numCapVertices, lr, a); }
            if (g_refs.mRenderer_set_shadowCastingMode) { void* a[1] = {&shadow_off}; Invoke(g_refs.mRenderer_set_shadowCastingMode, lr, a); }
            if (g_refs.mRenderer_set_receiveShadows) { void* a[1] = {&bfalse}; Invoke(g_refs.mRenderer_set_receiveShadows, lr, a); }
            return lr;
        };

        void* arc_lr = make_line("ComfortTeleport_Arc", 0.012f);
        void* ring_lr = make_line("ComfortTeleport_Ring", 0.018f);
        void* beacon_lr = make_line("ComfortTeleport_Beacon", 0.016f);

        h_root = g_il2cpp.gchandle_new(root, false);
        if (dest_tr) h_dest_tr = g_il2cpp.gchandle_new(dest_tr, false);
        if (tp) h_teleporter = g_il2cpp.gchandle_new(tp, false);
        if (mat) h_material = g_il2cpp.gchandle_new(mat, false);
        if (arc_lr) h_arc_line = g_il2cpp.gchandle_new(arc_lr, false);
        if (ring_lr) {
            h_ring_line = g_il2cpp.gchandle_new(ring_lr, false);
            h_ring_renderer = g_il2cpp.gchandle_new(ring_lr, false);
        }
        if (beacon_lr) h_beacon_line = g_il2cpp.gchandle_new(beacon_lr, false);
        created = true;
        visible = false;
        LOGI("UnityVisuals created: root=%p tp=%p arc=%p ring=%p beacon=%p", root, tp, arc_lr, ring_lr, beacon_lr);
    }

    void Hide() {
        if (!created || !visible) return;
        void* root = h_root ? g_il2cpp.gchandle_get_target(h_root) : nullptr;
        if (IsUnityAlive(root)) {
            bool act = false;
            void* a[1] = {&act};
            Invoke(g_refs.mGameObject_SetActive, root, a);
        }
        visible = false;
    }

    void Show(const LandingResult& landing, bool is_free_mode, float radius = 0.30f) {
        EnsureCreated();
        void* root = h_root ? g_il2cpp.gchandle_get_target(h_root) : nullptr;
        void* arc_lr = h_arc_line ? g_il2cpp.gchandle_get_target(h_arc_line) : nullptr;
        void* ring_lr = h_ring_line ? g_il2cpp.gchandle_get_target(h_ring_line) : nullptr;
        void* mat = h_material ? g_il2cpp.gchandle_get_target(h_material) : nullptr;
        if (!IsUnityAlive(root) || !IsUnityAlive(arc_lr)) return;

        if (!visible) {
            bool act = true;
            void* a[1] = {&act};
            Invoke(g_refs.mGameObject_SetActive, root, a);
            visible = true;
        }

        Color col = landing.valid
            ? (is_free_mode ? Color{0.15f, 0.85f, 1.0f, 1.0f} : Color{0.10f, 1.0f, 0.45f, 1.0f})
            : Color{1.0f, 0.20f, 0.12f, 1.0f};

        if (IsUnityAlive(mat) && g_refs.mMaterial_SetColor_name) {
            void* s1 = g_il2cpp.string_new("_BaseColor");
            void* a1[2] = {s1, &col};
            Invoke(g_refs.mMaterial_SetColor_name, mat, a1);
            void* s2 = g_il2cpp.string_new("_Color");
            void* a2[2] = {s2, &col};
            Invoke(g_refs.mMaterial_SetColor_name, mat, a2);
        }

        auto set_line_color = [&](void* lr) {
            if (g_refs.mLine_set_startColor) { void* a[1] = {&col}; Invoke(g_refs.mLine_set_startColor, lr, a); }
            if (g_refs.mLine_set_endColor) { void* a[1] = {&col}; Invoke(g_refs.mLine_set_endColor, lr, a); }
        };

        set_line_color(arc_lr);
        if (g_refs.mLine_set_positionCount && g_refs.mLine_SetPosition) {
            int32_t cnt = arc_count;
            void* ca[1] = {&cnt};
            Invoke(g_refs.mLine_set_positionCount, arc_lr, ca);
            for (int32_t i = 0; i < cnt; ++i) {
                Vec3 pt = arc_pts[i];
                void* pa[2] = {&i, &pt};
                Invoke(g_refs.mLine_SetPosition, arc_lr, pa);
            }
        }

        if (IsUnityAlive(ring_lr) && g_refs.mLine_set_positionCount && g_refs.mLine_SetPosition) {
            bool show_ring = (arc_count > 1);
            if (g_refs.mRenderer_set_enabled) {
                void* ea[1] = {&show_ring};
                Invoke(g_refs.mRenderer_set_enabled, ring_lr, ea);
            }
            if (show_ring) {
                set_line_color(ring_lr);
                constexpr int32_t kSegs = 37;
                int32_t cnt = kSegs;
                void* ca[1] = {&cnt};
                Invoke(g_refs.mLine_set_positionCount, ring_lr, ca);
                for (int32_t i = 0; i < kSegs; ++i) {
                    float ang = (static_cast<float>(i) * 6.2831853f) / static_cast<float>(kSegs - 1);
                    Vec3 p{
                        landing.point.x + std::cos(ang) * radius,
                        landing.point.y + 0.035f,
                        landing.point.z + std::sin(ang) * radius
                    };
                    void* pa[2] = {&i, &p};
                    Invoke(g_refs.mLine_SetPosition, ring_lr, pa);
                }
            }
        }

        void* beacon_lr = h_beacon_line ? g_il2cpp.gchandle_get_target(h_beacon_line) : nullptr;
        if (IsUnityAlive(beacon_lr) && g_refs.mLine_set_positionCount && g_refs.mLine_SetPosition) {
            bool show_b = (arc_count > 1 && landing.valid && landing.is_ledge_or_climb);
            if (g_refs.mRenderer_set_enabled) {
                void* ea[1] = {&show_b};
                Invoke(g_refs.mRenderer_set_enabled, beacon_lr, ea);
            }
            if (show_b) {
                set_line_color(beacon_lr);
                int32_t cnt = 2;
                void* ca[1] = {&cnt};
                Invoke(g_refs.mLine_set_positionCount, beacon_lr, ca);
                Vec3 p0{landing.point.x, landing.point.y + 0.04f, landing.point.z};
                Vec3 p1{landing.point.x, landing.point.y + 0.45f, landing.point.z};
                int32_t i0 = 0, i1 = 1;
                void* a0[2] = {&i0, &p0};
                void* a1[2] = {&i1, &p1};
                Invoke(g_refs.mLine_SetPosition, beacon_lr, a0);
                Invoke(g_refs.mLine_SetPosition, beacon_lr, a1);
            }
        }
    }
};

static UnityVisuals g_vis;
static LandingResult g_last_landing{};
static void* g_patched_dodge_pawn = nullptr;
static void* g_selftest_pawn = nullptr;

// ============================================================================
// Unity Physics Callbacks for TeleportSolver
// ============================================================================
struct UnityPhysCtx {
    int32_t scene_handle = 0;
    int32_t layer_mask = ~0;
    int32_t clear_mask = ~0;
};

static bool Batman_Raycast(void* ctx_v, Vec3 origin, Vec3 dir, float dist, bool /*skip_actors*/, RayHit& out_hit) {
    auto* ctx = reinterpret_cast<UnityPhysCtx*>(ctx_v);
    if (!g_refs.icall_Raycast) return false;
    UnityRay ray{origin, dir};
    UnityRaycastHit uhit{};
    // QueryTriggerInteraction.Ignore = 1
    bool ok = g_refs.icall_Raycast(&ctx->scene_handle, &ray, dist, &uhit, ctx->layer_mask, 1);
    if (!ok) {
        out_hit.hit = false;
        return false;
    }
    out_hit.hit = true;
    out_hit.point = uhit.point;
    out_hit.normal = uhit.normal;
    out_hit.distance = uhit.distance;
    out_hit.stable_surface = true;
    return true;
}

static bool Batman_SpaceClear(void* ctx_v, Vec3 foot, float eye_height) {
    auto* ctx = reinterpret_cast<UnityPhysCtx*>(ctx_v);
    if (!g_refs.icall_RaycastTest) return true;
    // Slim central vertical column check from shin to above eyes (mirrors Blade & Sorcery ComfortTeleport)
    float col_h = eye_height;
    if (col_h < 0.75f) col_h = 0.75f;
    if (col_h > 2.3f) col_h = 2.3f;
    UnityRay up_ray{{foot.x, foot.y + 0.14f, foot.z}, {0.0f, 1.0f, 0.0f}};
    if (g_refs.icall_RaycastTest(&ctx->scene_handle, &up_ray, col_h, ctx->clear_mask, 1)) {
        return false;
    }
    // Check 4 tiny horizontal head-radius rays (0.11m) at eye height so we never land inside a solid wall
    Vec3 eyes{foot.x, foot.y + col_h, foot.z};
    const Vec3 dirs[4] = {{1, 0, 0}, {-1, 0, 0}, {0, 0, 1}, {0, 0, -1}};
    for (const Vec3& d : dirs) {
        UnityRay hr{eyes, d};
        if (g_refs.icall_RaycastTest(&ctx->scene_handle, &hr, 0.11f, ctx->clear_mask, 1)) {
            return false;
        }
    }
    return true;
}

static void* AsTransform(void* obj) {
    if (!UnityVisuals::IsUnityAlive(obj)) return nullptr;
    void* k = g_il2cpp.object_get_class(obj);
    if (k == g_refs.kTransform) return obj;
    return UnityVisuals::Invoke(g_refs.mComponent_get_transform, obj);
}

static bool GetTransformPos(void* obj, Vec3& out_pos) {
    void* tr = AsTransform(obj);
    if (!tr || !g_refs.icall_Transform_get_position) return false;
    g_refs.icall_Transform_get_position(tr, &out_pos);
    return out_pos.IsFinite();
}

static bool GetTransformForward(void* obj, Vec3& out_fwd) {
    void* tr = AsTransform(obj);
    if (!tr || !g_refs.icall_Transform_get_rotation) return false;
    Quat q{};
    g_refs.icall_Transform_get_rotation(tr, &q);
    out_fwd = QuatRotate(q, {0.0f, 0.0f, 1.0f}).Normalized();
    return out_fwd.IsFinite() && out_fwd.SqrLen() > 0.25f;
}

static void TriggerHaptic(void* game_pawn, float strength, float duration) {
    if (!g_refs.mPlayerPawn_HapticRumble || !UnityVisuals::IsUnityAlive(game_pawn)) return;
    float freq = 0.5f;
    int32_t hand = g_refs.haptic_left_val;
    void* args[4] = {&strength, &freq, &duration, &hand};
    UnityVisuals::Invoke(g_refs.mPlayerPawn_HapticRumble, game_pawn, args);
}

using namespace comfort::batman;
static Route g_input_route = Route::Blocked;

static bool ExecuteBatmanTeleport(void* game_pawn, void* curr_move, bool is_climbing, bool needs_std_reset,
                                  const LandingResult& landing, bool feedback = true) {
    if (!landing.valid || !landing.point.IsFinite() || !UnityVisuals::IsUnityAlive(game_pawn)) return false;
    g_vis.EnsureCreated();
    void* tp = g_vis.h_teleporter ? g_il2cpp.gchandle_get_target(g_vis.h_teleporter) : nullptr;
    void* dest_tr = g_vis.h_dest_tr ? g_il2cpp.gchandle_get_target(g_vis.h_dest_tr) : nullptr;
    if (!g_refs.icall_Transform_set_position ||
        !g_refs.mTeleportPlayerPawn_Teleport3 || !UnityVisuals::IsUnityAlive(tp) ||
        !UnityVisuals::IsUnityAlive(dest_tr)) {
        LOGW("Teleport helper not ready");
        return false;
    }

    // Do not release a hold or cancel a glide without a usable landing path.
    void* std_m = nullptr;
    if (needs_std_reset) {
        if (!g_refs.mGamePawn_get_StandardMovement || !g_refs.mGamePawn_StartMovement) return false;
        std_m = UnityVisuals::Invoke(g_refs.mGamePawn_get_StandardMovement, game_pawn);
        if (!UnityVisuals::IsUnityAlive(std_m)) return false;
    }
    if (is_climbing && (!UnityVisuals::IsUnityAlive(curr_move) || !g_refs.mClimbMovement_EndHold)) return false;
    if (is_climbing) {
        int32_t hl = g_refs.climb_left_val;
        int32_t hr = g_refs.climb_right_val;
        void* al[1] = {&hl};
        void* ar[1] = {&hr};
        if (!UnityVisuals::InvokeVoid(g_refs.mClimbMovement_EndHold, curr_move, al) ||
            !UnityVisuals::InvokeVoid(g_refs.mClimbMovement_EndHold, curr_move, ar)) return false;
    }
    if (needs_std_reset) {
        bool force = true;
        void* sa[2] = {std_m, &force};
        if (!UnityVisuals::InvokeVoid(g_refs.mGamePawn_StartMovement, game_pawn, sa)) return false;
    }

    Vec3 dest = {landing.point.x, landing.point.y + TeleportSolver::kLiftMeters, landing.point.z};
    g_refs.icall_Transform_set_position(dest_tr, &dest);

    // Use native TeleportPlayerPawn.Teleport(PlayerPawn, Transform, matchFacingDirection=false)
    bool match_facing = false;
    void* args[3] = {game_pawn, dest_tr, &match_facing};
    if (!UnityVisuals::InvokeVoid(g_refs.mTeleportPlayerPawn_Teleport3, tp, args)) return false;

    // Clear residual velocity & snap hand trackers cleanly
    if (g_refs.mGamePawn_get_CharacterRig) {
        void* rig = UnityVisuals::Invoke(g_refs.mGamePawn_get_CharacterRig, game_pawn);
        if (UnityVisuals::IsUnityAlive(rig) && g_refs.mCharacterRig_set_Velocity) {
            Vec3 zero{0, 0, 0};
            void* va[1] = {&zero};
            UnityVisuals::Invoke(g_refs.mCharacterRig_set_Velocity, rig, va);
        }
    }
    if (g_refs.mPlayerPawn_SnapTrackers) {
        UnityVisuals::Invoke(g_refs.mPlayerPawn_SnapTrackers, game_pawn);
    }
    if (feedback) TriggerHaptic(game_pawn, 0.30f, 0.055f);
    LOGI("Teleported -> (%.2f, %.2f, %.2f) [%s]", dest.x, dest.y, dest.z, landing.reason);
    return true;
}

static bool ReadBatmanScene(void* game_pawn, UnityPhysCtx& pctx, Vec3& foot, float& eye_h,
                            bool require_ground = false) {
    void* head_obj = UnityVisuals::Invoke(g_refs.mPlayerPawn_get_PlayerHead, game_pawn);
    Vec3 head{};
    if (!GetTransformPos(head_obj, head)) return false;
    foot = {head.x, head.y - 1.55f, head.z};
    bool grounded = false;
    if (g_refs.mGamePawn_get_GroundPos) {
        void* gp_box = UnityVisuals::Invoke(g_refs.mGamePawn_get_GroundPos, game_pawn);
        if (gp_box) {
            Vec3 gp = *reinterpret_cast<Vec3*>(g_il2cpp.object_unbox(gp_box));
            if (gp.IsFinite()) {
                foot = {head.x, gp.y, head.z};
                grounded = true;
            }
        }
    }
    eye_h = head.y - foot.y;
    if (require_ground && (!grounded || !g_refs.icall_RaycastTest || eye_h < 1.15f || eye_h > 2.3f))
        return false;
    if (eye_h < 0.7f || eye_h > 2.4f) eye_h = 1.55f;

    if (!g_refs.icall_get_defaultPhysicsScene) return false;
    g_refs.icall_get_defaultPhysicsScene(&pctx.scene_handle);

    int32_t ground_mask = 0;
    if (g_refs.mGamePawn_get_GroundLayers) {
        void* gl_box = UnityVisuals::Invoke(g_refs.mGamePawn_get_GroundLayers, game_pawn);
        if (gl_box) ground_mask = *reinterpret_cast<int32_t*>(g_il2cpp.object_unbox(gl_box));
    }
    int32_t ceil_mask = ground_mask;
    if (g_refs.mGamePawn_get_CharacterRig && g_refs.off_rig_ceilingLayers >= 0) {
        void* rig = UnityVisuals::Invoke(g_refs.mGamePawn_get_CharacterRig, game_pawn);
        if (UnityVisuals::IsUnityAlive(rig)) {
            int32_t cm = *reinterpret_cast<int32_t*>(reinterpret_cast<uint8_t*>(rig) + g_refs.off_rig_ceilingLayers);
            if (cm != 0) ceil_mask = cm;
        }
    }
    if (ground_mask == 0) ground_mask = ~(1 << 2);
    if (ceil_mask == 0) ceil_mask = ground_mask;
    pctx.layer_mask = ground_mask | ceil_mask;
    pctx.clear_mask = ground_mask | ceil_mask;
    return true;
}

static bool EvaluateAim(void* game_pawn, bool is_free, bool is_climbing, LandingResult& out_landing) {
    void* hand_obj = UnityVisuals::Invoke(g_refs.mPlayerPawn_get_LeftHandTracker, game_pawn);
    Vec3 origin{}, dir{}, foot{};
    float eye_h = 0;
    UnityPhysCtx pctx{};
    if (!GetTransformPos(hand_obj, origin) || !GetTransformForward(hand_obj, dir) ||
        !ReadBatmanScene(game_pawn, pctx, foot, eye_h)) return false;
    PhysicsCallbacks phys{};
    phys.ctx = &pctx;
    phys.raycast = Batman_Raycast;
    phys.space_clear = Batman_SpaceClear;

    if (is_free) {
        out_landing = g_solver.AimFree(phys, origin, dir, foot, g_cfg.free_distance_m, g_vis.arc_pts, g_vis.arc_count);
    } else {
        out_landing = g_solver.AimNormal(phys, origin, dir, foot, eye_h, g_vis.arc_pts, g_vis.arc_count, is_climbing);
    }
    return true;
}

static void RunBatmanSelfTest(void* game_pawn, const char* move_name) {
    void* head_obj = UnityVisuals::Invoke(g_refs.mPlayerPawn_get_PlayerHead, game_pawn);
    void* hand_obj = UnityVisuals::Invoke(g_refs.mPlayerPawn_get_LeftHandTracker, game_pawn);
    Vec3 head{}, hand{};
    bool ok_head = GetTransformPos(head_obj, head);
    bool ok_hand = GetTransformPos(hand_obj, hand);
    int32_t ground_mask = 0;
    if (g_refs.mGamePawn_get_GroundLayers) {
        void* gl_box = UnityVisuals::Invoke(g_refs.mGamePawn_get_GroundLayers, game_pawn);
        if (gl_box) ground_mask = *reinterpret_cast<int32_t*>(g_il2cpp.object_unbox(gl_box));
    }
    UnityPhysCtx pctx{};
    bool hit_ground = false;
    RayHit down{};
    if (ok_head && g_refs.icall_get_defaultPhysicsScene) {
        g_refs.icall_get_defaultPhysicsScene(&pctx.scene_handle);
        pctx.layer_mask = ground_mask ? ground_mask : ~(1 << 2);
        hit_ground = Batman_Raycast(&pctx, head, {0.0f, -1.0f, 0.0f}, 4.0f, true, down);
    }
    const char* pawn_cls = g_il2cpp.class_get_name(g_il2cpp.object_get_class(game_pawn));
    LOGI("SELFTEST pawn=%s move=%s headOk=%d(%.2f,%.2f,%.2f) handOk=%d groundMask=0x%x rayDown=%d(y=%.2f ny=%.2f)",
         pawn_cls ? pawn_cls : "?", move_name ? move_name : "?",
         ok_head ? 1 : 0, head.x, head.y, head.z, ok_hand ? 1 : 0,
         ground_mask, hit_ground ? 1 : 0, down.point.y, down.normal.y);
}

static void WriteTestResult(const char* text, bool append = true) {
    FILE* f = std::fopen(kResPath, append ? "a" : "w");
    if (f) {
        std::fputs(text, f);
        std::fclose(f);
    }
}

struct BatmanLiveTest {
    comfort::LiveRoundTrip trip;
    double last_poll = 0.0;
    double drawtest_until = 0.0;
    bool snaptest_pending = false;
    bool drew = false;
    bool tptest_return_pending = false;
    bool checking_return = false;
    float moved = 0;
    float target_error = 0;
    double tptest_return_at = 0.0;
    Vec3 tptest_origin{};
    Vec3 tptest_target{};
    void* tptest_pawn = nullptr;
};
static BatmanLiveTest g_test;

static void ProcessBatmanTestCommands(void* game_pawn, void* curr_move, const char* move_name,
                                      bool is_climbing, bool needs_std_reset, bool allowed, double now,
                                      bool idle) {
    const bool ready = allowed && idle && g_mode == TeleportMode::Normal &&
        !g_gate.IsAiming() && game_pawn == g_selftest_pawn && move_name &&
        (!std::strcmp(move_name, "StandardMovement") || !std::strcmp(move_name, "IdleMovement"));
    if (!ready) g_test.trip.Interrupt(WriteTestResult);
    if (g_test.trip.Active()) {
        UnityPhysCtx ctx{};
        Vec3 foot{};
        float height{};
        if (!ReadBatmanScene(game_pawn, ctx, foot, height, true))
            return g_test.trip.Interrupt(WriteTestResult);
        const PhysicsCallbacks physics{&ctx, Batman_Raycast, Batman_SpaceClear};
        g_test.trip.Step(comfort::TestClock(), foot, height, g_solver, physics,
            [&](const LandingResult& lr) {
                return ExecuteBatmanTeleport(game_pawn, curr_move, false, false, lr, false);
            }, WriteTestResult);
        return;
    }
    if (g_test.snaptest_pending && g_refs.mPlayerPawn_get_TurnController && g_refs.off_tc_currTurnMethod >= 0) {
        g_test.snaptest_pending = false;
        void* tc = UnityVisuals::Invoke(g_refs.mPlayerPawn_get_TurnController, game_pawn);
        int32_t tm = UnityVisuals::IsUnityAlive(tc)
            ? *reinterpret_cast<int32_t*>(reinterpret_cast<uint8_t*>(tc) + g_refs.off_tc_currTurnMethod)
            : -1;
        char buf[192];
        std::snprintf(buf, sizeof(buf), "[SNAPTEST] TurnMethod=%d (expected %d) => %s\n",
                      tm, g_refs.snap_turn_method_val, (tm == g_refs.snap_turn_method_val) ? "PASS" : "FAIL");
        LOGI("%s", buf);
        WriteTestResult(buf);
    }

    if (g_test.tptest_return_pending && now >= g_test.tptest_return_at && game_pawn == g_test.tptest_pawn) {
        g_test.tptest_return_pending = false;
        if (!allowed || is_climbing || needs_std_reset) {
            WriteTestResult("[ABORTED] gameplay interrupted; check position before resuming\n");
            return;
        }
        void* head_obj = UnityVisuals::Invoke(g_refs.mPlayerPawn_get_PlayerHead, game_pawn);
        Vec3 head{};
        if (!GetTransformPos(head_obj, head)) {
            WriteTestResult("[ABORTED] no head transform; check position before resuming\n");
            return;
        }
        Vec3 cur_foot{head.x, head.y - 1.55f, head.z};
        if (g_refs.mGamePawn_get_GroundPos) {
            void* gp_box = UnityVisuals::Invoke(g_refs.mGamePawn_get_GroundPos, game_pawn);
            if (gp_box) {
                Vec3 gp = *reinterpret_cast<Vec3*>(g_il2cpp.object_unbox(gp_box));
                if (gp.IsFinite()) cur_foot = {head.x, gp.y, head.z};
            }
        }
        float distance_from_start = (cur_foot - g_test.tptest_origin).Len();
        if (!g_test.checking_return) {
            g_test.moved = distance_from_start;
            g_test.target_error = (cur_foot - g_test.tptest_target).Len();
            LandingResult back{};
            back.valid = true;
            back.point = g_test.tptest_origin;
            back.reason = "selftest return";
            if (!ExecuteBatmanTeleport(game_pawn, curr_move, false, false, back)) {
                g_test.tptest_return_pending = false;
                WriteTestResult("[ABORTED] Return teleport failed. Check position.\n");
                return;
            }
            g_test.checking_return = true;
            g_test.tptest_return_pending = true;
            g_test.tptest_return_at = now + 0.15;
        } else {
            bool ok = g_test.moved > 0.25f && g_test.target_error < 0.45f && distance_from_start < 0.35f;
            char buf[256];
            std::snprintf(buf, sizeof(buf), "[TPTEST] moved=%.2fm errTarget=%.2fm errReturn=%.2fm => %s\n",
                          g_test.moved, g_test.target_error, distance_from_start, ok ? "PASS" : "CHECK");
            LOGI("%s", buf);
            WriteTestResult(buf);
        }
    }

    if (g_test.drawtest_until > 0.0) {
        if (now < g_test.drawtest_until) {
            void* head_obj = UnityVisuals::Invoke(g_refs.mPlayerPawn_get_PlayerHead, game_pawn);
            Vec3 head{}, fwd{};
            if (GetTransformPos(head_obj, head) && GetTransformForward(head_obj, fwd)) {
                Vec3 hfwd = Vec3{fwd.x, 0.0f, fwd.z}.Normalized();
                if (hfwd.SqrLen() < 0.25f) hfwd = {0, 0, 1};
                Vec3 orig{head.x, head.y - 0.30f, head.z};
                Vec3 tgt{head.x + hfwd.x * 2.5f, head.y - 1.55f, head.z + hfwd.z * 2.5f};
                TeleportSolver::BuildClimbArc(orig, tgt, g_vis.arc_pts, g_vis.arc_count);
                LandingResult lr{};
                lr.valid = true;
                lr.point = tgt;
                lr.is_ledge_or_climb = true;
                lr.reason = "drawtest";
                g_vis.Show(lr, false);
                g_test.drew |= g_vis.visible;
            }
        } else {
            g_test.drawtest_until = 0.0;
            g_vis.Hide();
            WriteTestResult(g_test.drew ? "[DRAWTEST] draw submitted => PASS\n" : "[DRAWTEST] no renderer => FAIL\n");
        }
    }

    if (g_test.snaptest_pending || g_test.tptest_return_pending || g_test.drawtest_until > 0.0 ||
        now - g_test.last_poll < 0.25) return;
    g_test.last_poll = now;
    struct stat st{};
    if (stat(kCmdPath, &st) != 0 || st.st_size <= 0) return;

    char cmd[64]{};
    FILE* cf = std::fopen(kCmdPath, "r");
    if (cf) {
        std::fgets(cmd, sizeof(cmd), cf);
        std::fclose(cf);
    }
    if (FILE* tf = std::fopen(kCmdPath, "w")) {
        std::fclose(tf);
    }
    for (char* p = cmd; *p; ++p) {
        if (*p == '\r' || *p == '\n' || *p == ' ') { *p = '\0'; break; }
    }
    if (cmd[0] == '\0') return;
    LOGI("Executing Batman live test command: '%s'", cmd);
    WriteTestResult("", false);
    if (std::strncmp(cmd, "roundtrip-", 10) == 0) {
        g_test.trip.Start(cmd, ready, comfort::TestClock(), WriteTestResult);
        return;
    }
    g_test.trip.Interrupt(WriteTestResult);
    bool do_all = (std::strcmp(cmd, "all") == 0 || std::strcmp(cmd, "edgesuite") == 0);
    if ((do_all || std::strcmp(cmd, "tptest") == 0) && (!allowed || is_climbing || needs_std_reset)) {
        WriteTestResult("[SKIPPED] need active on-foot gameplay\n");
        return;
    }

    if (do_all || std::strcmp(cmd, "status") == 0) {
        const char* pcls = g_il2cpp.class_get_name(g_il2cpp.object_get_class(game_pawn));
        void* head_obj = UnityVisuals::Invoke(g_refs.mPlayerPawn_get_PlayerHead, game_pawn);
        Vec3 head{};
        bool ok_h = GetTransformPos(head_obj, head);
        void* tc = g_refs.mPlayerPawn_get_TurnController ? UnityVisuals::Invoke(g_refs.mPlayerPawn_get_TurnController, game_pawn) : nullptr;
        int32_t tm = (UnityVisuals::IsUnityAlive(tc) && g_refs.off_tc_currTurnMethod >= 0)
            ? *reinterpret_cast<int32_t*>(reinterpret_cast<uint8_t*>(tc) + g_refs.off_tc_currTurnMethod) : -1;
        char buf[384];
        std::snprintf(buf, sizeof(buf),
            "[STATUS] pawn=%s move=%s allowed=%d climb=%d turnMethod=%d headOk=%d(%.2f,%.2f,%.2f) rt=%lld\n",
            pcls ? pcls : "?", move_name ? move_name : "?", allowed ? 1 : 0,
            is_climbing ? 1 : 0, tm, ok_h ? 1 : 0, head.x, head.y, head.z,
            g_test.trip.Issue(ready && ok_h && !do_all, comfort::TestClock()));
        LOGI("%s", buf);
        WriteTestResult(buf);
    }

    if (do_all || std::strcmp(cmd, "probe") == 0) {
        void* head_obj = UnityVisuals::Invoke(g_refs.mPlayerPawn_get_PlayerHead, game_pawn);
        Vec3 head{};
        if (GetTransformPos(head_obj, head) && g_refs.icall_get_defaultPhysicsScene) {
            UnityPhysCtx pctx{};
            g_refs.icall_get_defaultPhysicsScene(&pctx.scene_handle);
            int32_t gm = 0;
            if (g_refs.mGamePawn_get_GroundLayers) {
                void* gl = UnityVisuals::Invoke(g_refs.mGamePawn_get_GroundLayers, game_pawn);
                if (gl) gm = *reinterpret_cast<int32_t*>(g_il2cpp.object_unbox(gl));
            }
            pctx.layer_mask = gm ? gm : ~(1 << 2);
            pctx.clear_mask = pctx.layer_mask;
            PhysicsCallbacks phys{&pctx, Batman_Raycast, Batman_SpaceClear};
            Vec3 foot{head.x, head.y - 1.55f, head.z};
            RayHit down{};
            bool hd = Batman_Raycast(&pctx, head, {0, -1, 0}, 5.0f, true, down);
            if (hd) foot.y = down.point.y;
            Vec3 pts[TeleportSolver::kMaxArcPoints];
            int cnt = 0, valid_dirs = 0;
            char buf[256];
            std::snprintf(buf, sizeof(buf), "[PROBE] down=%d(y=%.2f ny=%.2f) mask=0x%x\n",
                          hd ? 1 : 0, down.point.y, down.normal.y, pctx.layer_mask);
            WriteTestResult(buf);
            for (int i = 0; i < 8; ++i) {
                float ang = i * (6.2831853f / 8.0f);
                Vec3 d = Vec3{std::cos(ang), -0.25f, std::sin(ang)}.Normalized();
                LandingResult lr = g_solver.AimNormal(phys, {head.x, head.y - 0.35f, head.z}, d, foot, 1.55f, pts, cnt, false);
                if (lr.valid) ++valid_dirs;
                std::snprintf(buf, sizeof(buf), "  dir[%d]: valid=%d climb=%d pt=(%.2f,%.2f,%.2f) reason=%s\n",
                              i, lr.valid ? 1 : 0, lr.is_ledge_or_climb ? 1 : 0, lr.point.x, lr.point.y, lr.point.z, lr.reason);
                WriteTestResult(buf);
            }
            std::snprintf(buf, sizeof(buf), "[PROBE_SUMMARY] validDirs=%d/8\n", valid_dirs);
            WriteTestResult(buf);
        }
    }

    if (do_all || std::strcmp(cmd, "snaptest") == 0) {
        if (g_refs.mPlayerPawn_get_TurnController && g_refs.off_tc_currTurnMethod >= 0) {
            void* tc = UnityVisuals::Invoke(g_refs.mPlayerPawn_get_TurnController, game_pawn);
            if (UnityVisuals::IsUnityAlive(tc)) {
                g_test.snaptest_pending = true;
            }
        }
    }

    if (do_all || std::strcmp(cmd, "drawtest") == 0) {
        g_test.drew = false;
        g_test.drawtest_until = now + 2.0;
        WriteTestResult("[DRAWTEST] started 2.0s live Unity stereo arc draw...\n");
    }

    if ((do_all || std::strcmp(cmd, "tptest") == 0) && allowed) {
        void* head_obj = UnityVisuals::Invoke(g_refs.mPlayerPawn_get_PlayerHead, game_pawn);
        Vec3 head{};
        if (GetTransformPos(head_obj, head) && g_refs.icall_get_defaultPhysicsScene) {
            UnityPhysCtx pctx{};
            g_refs.icall_get_defaultPhysicsScene(&pctx.scene_handle);
            int32_t gm = 0;
            if (g_refs.mGamePawn_get_GroundLayers) {
                void* gl = UnityVisuals::Invoke(g_refs.mGamePawn_get_GroundLayers, game_pawn);
                if (gl) gm = *reinterpret_cast<int32_t*>(g_il2cpp.object_unbox(gl));
            }
            pctx.layer_mask = gm ? gm : ~(1 << 2);
            pctx.clear_mask = pctx.layer_mask;
            PhysicsCallbacks phys{&pctx, Batman_Raycast, Batman_SpaceClear};
            Vec3 foot{head.x, head.y - 1.55f, head.z};
            RayHit down{};
            if (Batman_Raycast(&pctx, head, {0, -1, 0}, 4.0f, true, down)) foot.y = down.point.y;
            Vec3 pts[TeleportSolver::kMaxArcPoints];
            int cnt = 0;
            LandingResult chosen{};
            for (int i = 0; i < 8; ++i) {
                float ang = i * (6.2831853f / 8.0f);
                Vec3 d = Vec3{std::cos(ang), -0.55f, std::sin(ang)}.Normalized();
                LandingResult lr = g_solver.AimNormal(phys, {head.x, head.y - 0.35f, head.z}, d, foot, 1.55f, pts, cnt, false);
                float dist = (lr.point - foot).Len();
                if (lr.valid && !lr.is_ledge_or_climb && dist >= 0.35f && dist <= 2.5f && std::fabs(lr.point.y - foot.y) < 0.3f) {
                    chosen = lr;
                    break;
                }
            }
            if (chosen.valid) {
                g_test.tptest_origin = foot;
                g_test.tptest_target = chosen.point;
                g_test.tptest_pawn = game_pawn;
                g_test.checking_return = false;
                if (!ExecuteBatmanTeleport(game_pawn, curr_move, is_climbing, needs_std_reset, chosen)) {
                    WriteTestResult("[ABORTED] Outbound teleport failed.\n");
                    return;
                }
                g_test.tptest_return_pending = true;
                g_test.tptest_return_at = now + 0.15;
                char buf[256];
                std::snprintf(buf, sizeof(buf), "[TPTEST] outbound from=(%.2f,%.2f,%.2f) to=(%.2f,%.2f,%.2f)\n",
                              foot.x, foot.y, foot.z, chosen.point.x, chosen.point.y, chosen.point.z);
                WriteTestResult(buf);
            } else {
                WriteTestResult("[TPTEST] SKIPPED (no nearby flat ground within 0.35..2.5m)\n");
            }
        }
    }
}

// ============================================================================
// Hooks
// ============================================================================
using InputMoveUpdateFn = void(*)(void* self, void* input_move, const void* method);
static InputMoveUpdateFn g_orig_InputMovementUpdate = nullptr;

static void Hook_GamePawn_InputMovementUpdate(void* self, void* input_move, const void* method) {
    static bool reported = false;
    if (!reported) {
        reported = true;
        LOGI("Input callback entered: pawn=%d input=%d", !!self, !!input_move);
    }
    if (!self || !input_move || !g_orig_InputMovementUpdate) {
        g_test.trip.Interrupt(WriteTestResult);
        g_gate.Reset();
        if (g_orig_InputMovementUpdate) g_orig_InputMovementUpdate(self, input_move, method);
        return;
    }

    // One-time per-pawn: eliminate combat dodge smooth-turn duration if force_snap_turn enabled
    if (g_cfg.force_snap_turn && self != g_patched_dodge_pawn &&
        g_refs.mGamePawn_get_GamePawnRefs && g_refs.mGamePawnRefs_get_DodgeMovement) {
        g_patched_dodge_pawn = self;
        void* refs = UnityVisuals::Invoke(g_refs.mGamePawn_get_GamePawnRefs, self);
        void* dodge = refs ? UnityVisuals::Invoke(g_refs.mGamePawnRefs_get_DodgeMovement, refs) : nullptr;
        if (UnityVisuals::IsUnityAlive(dodge)) {
            if (g_refs.off_dodge_sideStepDur >= 0)
                *reinterpret_cast<float*>(reinterpret_cast<uint8_t*>(dodge) + g_refs.off_dodge_sideStepDur) = 0.0f;
            if (g_refs.off_dodge_duckDur >= 0)
                *reinterpret_cast<float*>(reinterpret_cast<uint8_t*>(dodge) + g_refs.off_dodge_duckDur) = 0.0f;
        }
    }

    double now = MonoSeconds();
    float time_scale = g_refs.icall_Time_get_timeScale ? g_refs.icall_Time_get_timeScale() : 1.0f;

    // Read stick & L3 click before any suppression
    auto* im = reinterpret_cast<uint8_t*>(input_move);
    Vec2 stick{0.0f, 0.0f};
    bool l3_press = false;
    if (g_refs.off_primaryJoystick >= 0) {
        std::memcpy(&stick, im + g_refs.off_primaryJoystick, sizeof(Vec2));
    }
    if (g_refs.off_primaryJoystickPress >= 0) {
        l3_press = (im[g_refs.off_primaryJoystickPress] != 0);
    }

    // Check pause / defeated / active movement eligibility
    bool defeated = false;
    if (g_refs.mGamePawn_get_InDefeatedState) {
        void* dbox = UnityVisuals::Invoke(g_refs.mGamePawn_get_InDefeatedState, self);
        if (dbox) defeated = (*reinterpret_cast<uint8_t*>(g_il2cpp.object_unbox(dbox)) != 0);
    }

    bool move_change_blocked = false;
    if (g_refs.mGamePawn_IsMovementChangeBlocked) {
        void* b = UnityVisuals::Invoke(g_refs.mGamePawn_IsMovementChangeBlocked, self);
        if (b) move_change_blocked = (*reinterpret_cast<uint8_t*>(g_il2cpp.object_unbox(b)) != 0);
    }

    void* curr_move = g_refs.mGamePawn_get_CurrentMovement
        ? UnityVisuals::Invoke(g_refs.mGamePawn_get_CurrentMovement, self)
        : nullptr;
    const char* move_name = UnityVisuals::IsUnityAlive(curr_move)
        ? g_il2cpp.class_get_name(g_il2cpp.object_get_class(curr_move))
        : nullptr;

    Route route = ResolveRoute(move_name);
    const bool is_climbing = route == Route::Climb;
    const bool needs_std_reset = NeedsStandard(route);
    if (route != g_input_route) {
        g_gate.Reset();
        g_vis.Hide();
        g_input_route = route;
    }
    if (self != g_selftest_pawn && time_scale > 0.01f && move_name) {
        g_gate.Reset();
        g_vis.Hide();
        g_test.trip.Interrupt(WriteTestResult);
        g_test = {};
        g_selftest_pawn = self;
        RunBatmanSelfTest(self, move_name);
    }
    const bool gameplay = CanAim(route, time_scale, defeated, move_change_blocked,
        g_refs.mGamePawn_get_StandardMovement && g_refs.mGamePawn_StartMovement,
        g_refs.mClimbMovement_EndHold != nullptr);
    if (g_gate.ProcessModeButton(l3_press, now, g_mode, gameplay)) {
        g_vis.Hide();
        float pulse = (g_mode == TeleportMode::Normal) ? 0.25f : (g_mode == TeleportMode::Free ? 0.55f : 0.85f);
        TriggerHaptic(self, pulse, 0.12f);
        LOGI("Mode switched -> %d (0=Normal, 1=Free, 2=Smooth)", static_cast<int>(g_mode));
    }
    const bool is_free = g_mode == TeleportMode::Free;
    const bool allowed = gameplay && g_mode != TeleportMode::Smooth;
    const bool suppress = g_gate.SuppressWalking(g_mode, gameplay, stick.x, stick.y);

    // Enforce instant snap turn on the pawn's TurnController as well
    if (g_cfg.force_snap_turn && g_refs.mPlayerPawn_get_TurnController && g_refs.off_tc_currTurnMethod >= 0) {
        void* tc = UnityVisuals::Invoke(g_refs.mPlayerPawn_get_TurnController, self);
        if (UnityVisuals::IsUnityAlive(tc)) {
            int32_t* tm = reinterpret_cast<int32_t*>(reinterpret_cast<uint8_t*>(tc) + g_refs.off_tc_currTurnMethod);
            if (*tm != g_refs.snap_turn_method_val) {
                *tm = g_refs.snap_turn_method_val;
            }
        }
    }

    ProcessBatmanTestCommands(self, curr_move, move_name, is_climbing, needs_std_reset, allowed, now,
                              !l3_press && stick.x * stick.x + stick.y * stick.y <= 0.04f);

    StickAction act = g_gate.Step(stick.x, stick.y, now, allowed);
    if (act == StickAction::Begin || act == StickAction::Aim) {
        if (EvaluateAim(self, is_free, is_climbing, g_last_landing)) {
            g_vis.Show(g_last_landing, is_free);
        } else {
            g_gate.Reset();
            g_vis.Hide();
        }
    } else if (act == StickAction::Release) {
        LandingResult checked{};
        if (g_vis.visible && EvaluateAim(self, is_free, is_climbing, checked) && checked.MatchesPreview(g_last_landing)) {
            ExecuteBatmanTeleport(self, curr_move, is_climbing, needs_std_reset, checked);
        }
        g_vis.Hide();
    } else if (act == StickAction::Cancel || (!allowed && g_test.drawtest_until <= 0.0)) {
        g_vis.Hide();
    }

    // Suppress smooth left-stick locomotion when teleport mode is active in eligible movement states!
    if (suppress) {
        alignas(16) uint8_t copy[2048];
        std::memcpy(copy, im, static_cast<size_t>(g_refs.input_move_size));
        Vec2 zero2{0.0f, 0.0f};
        if (g_refs.off_primaryJoystick >= 0)
            std::memcpy(copy + g_refs.off_primaryJoystick, &zero2, sizeof(Vec2));
        if (g_refs.off_primaryJoystickRaw >= 0)
            std::memcpy(copy + g_refs.off_primaryJoystickRaw, &zero2, sizeof(Vec2));
        if (g_refs.off_sprintTrigger >= 0)
            copy[g_refs.off_sprintTrigger] = 0;
        if (g_refs.off_sprintHeld >= 0)
            copy[g_refs.off_sprintHeld] = 0;
        g_orig_InputMovementUpdate(self, copy, method);
        return;
    }

    g_orig_InputMovementUpdate(self, input_move, method);
}

using TurnApplyFn = void(*)(void* self, const void* method);
static TurnApplyFn g_orig_TurnApplyLocomotion = nullptr;

static void Hook_TurnController_ApplyLocomotion(void* self, const void* method) {
    if (self && g_cfg.force_snap_turn && g_refs.off_tc_currTurnMethod >= 0) {
        int32_t* tm = reinterpret_cast<int32_t*>(reinterpret_cast<uint8_t*>(self) + g_refs.off_tc_currTurnMethod);
        if (*tm != g_refs.snap_turn_method_val) {
            *tm = g_refs.snap_turn_method_val;
        }
    }
    if (g_orig_TurnApplyLocomotion) g_orig_TurnApplyLocomotion(self, method);
}

using UpdateSmoothTurnFn = void(*)(void* self, int32_t method_enum, Vec3 center, float speed, float dt, const void* m);
static UpdateSmoothTurnFn g_orig_UpdateSmoothTurn = nullptr;

static void Hook_TurnController_UpdateSmoothTurn(void* self, int32_t method_enum, Vec3 center, float speed, float dt, const void* m) {
    if (g_cfg.force_snap_turn) {
        return; // Block smooth rotation completely!
    }
    if (g_orig_UpdateSmoothTurn) g_orig_UpdateSmoothTurn(self, method_enum, center, speed, dt, m);
}

} // namespace

// ============================================================================
// Entry point invoked by libmain.so proxy
// ============================================================================
extern "C" __attribute__((visibility("default"))) void ComfortMod_Init() {
    if (FILE* f = std::fopen(kLogPath, "w")) {
        std::fprintf(f, "=== ComfortTeleport Batman: Arkham Shadow v1.3 ===\n");
        std::fclose(f);
    }
    if (FILE* f = std::fopen(kCmdPath, "w")) {
        std::fclose(f);
    }
    LOGI("ComfortTeleport Batman: Arkham Shadow 1.3 (sleek arc + furniture filter + all edge cases) starting...");
    g_cfg.LoadIni("/sdcard/Android/data/com.camouflaj.manta/files/comfort_teleport.ini");
    g_mode = g_cfg.initial_mode;
    g_solver.max_range = g_cfg.max_range_m;
    g_solver.max_rise = g_cfg.max_rise_m;
    g_solver.max_drop = g_cfg.max_drop_m;
    LOGI("Config: range=%.1fm rise=%.1fm drop=%.1fm snapTurn=%d",
         g_solver.max_range, g_solver.max_rise, g_solver.max_drop, g_cfg.force_snap_turn ? 1 : 0);

    void* il2cpp = nullptr;
    for (int i = 0; i < 300; ++i) {
        il2cpp = dlopen("libil2cpp.so", RTLD_NOLOAD);
        if (il2cpp) break;
        usleep(100000);
    }
    if (!il2cpp || !g_il2cpp.Load(il2cpp)) {
        LOGE("Failed to load libil2cpp.so API");
        return;
    }

    LOGI("Waiting for IL2CPP core and game assemblies");
    void* domain = comfort::WaitForBatmanDomain(g_il2cpp, [] { usleep(100000); });
    if (!domain) {
        LOGE("IL2CPP domain not ready. Comfort Teleport disabled.");
        return;
    }

    void* thr = g_il2cpp.thread_attach(domain);
    if (!thr) {
        LOGE("IL2CPP thread attach failed. Comfort Teleport disabled.");
        return;
    }
    void* img_csharp = g_il2cpp.FindImage(domain, "Assembly-CSharp.dll");
    void* img_core = g_il2cpp.FindImage(domain, "UnityEngine.CoreModule.dll");
    if (!img_csharp || !img_core) {
        LOGE("IL2CPP assemblies unavailable after attach. Comfort Teleport disabled.");
        g_il2cpp.thread_detach(thr);
        return;
    }
    void* img_xrf = g_il2cpp.FindImage(domain, "XRFramework.dll");

    g_refs.kGamePawn = g_il2cpp.class_from_name(img_csharp, "Manta.ActorFramework", "GamePawn");
    g_refs.kPlayerPawn = g_il2cpp.class_from_name(img_csharp, "Manta.ActorFramework", "PlayerPawn");
    g_refs.kTurnController = g_il2cpp.class_from_name(img_csharp, "Manta.ActorFramework", "TurnController");
    g_refs.kTeleportPlayerPawn = g_il2cpp.class_from_name(img_csharp, "Manta.ActorFramework", "TeleportPlayerPawn");
    g_refs.kClimbMovement = g_il2cpp.class_from_name(img_csharp, "Manta.ActorFramework", "ClimbMovement");
    g_refs.kDodgeMovement = g_il2cpp.class_from_name(img_csharp, "Manta.ActorFramework", "DodgeMovement");
    g_refs.kInputMove = g_il2cpp.class_from_name(img_csharp, "Manta", "InputMove");
    g_refs.kCharacterRig = img_xrf ? g_il2cpp.class_from_name(img_xrf, "Camouflaj.XRFramework.Locomotion", "CharacterRig") : nullptr;

    void* kGamePawnRefs = g_il2cpp.class_from_name(img_csharp, "Manta.ActorFramework", "GamePawnReferences");
    void* kTurnMethod = g_il2cpp.class_from_name(img_csharp, "", "TurnMethod");
    if (kTurnMethod) {
        void* f_snap = g_il2cpp.class_get_field_from_name(kTurnMethod, "Snap");
        if (f_snap) {
            int32_t v = 0;
            g_il2cpp.field_static_get_value(f_snap, &v);
            g_refs.snap_turn_method_val = v;
        }
    }

    if (img_core) {
        g_refs.kComponent = g_il2cpp.class_from_name(img_core, "UnityEngine", "Component");
        g_refs.kTransform = g_il2cpp.class_from_name(img_core, "UnityEngine", "Transform");
        g_refs.kGameObject = g_il2cpp.class_from_name(img_core, "UnityEngine", "GameObject");
        g_refs.kLineRenderer = g_il2cpp.class_from_name(img_core, "UnityEngine", "LineRenderer");
        g_refs.kRenderer = g_il2cpp.class_from_name(img_core, "UnityEngine", "Renderer");
        g_refs.kMaterial = g_il2cpp.class_from_name(img_core, "UnityEngine", "Material");
        g_refs.kShader = g_il2cpp.class_from_name(img_core, "UnityEngine", "Shader");
        g_refs.kObject = g_il2cpp.class_from_name(img_core, "UnityEngine", "Object");
    }

    // Resolve methods
    g_refs.mGamePawn_InputMovementUpdate = g_il2cpp.FindMethod(g_refs.kGamePawn, "InputMovementUpdate", 1);
    g_refs.mGamePawn_get_CurrentMovement = g_il2cpp.FindMethod(g_refs.kGamePawn, "get_CurrentMovement", 0);
    g_refs.mGamePawn_get_StandardMovement = g_il2cpp.FindMethod(g_refs.kGamePawn, "get_StandardMovement", 0);
    g_refs.mGamePawn_get_CharacterRig = g_il2cpp.FindMethod(g_refs.kGamePawn, "get_CharacterRig", 0);
    g_refs.mGamePawn_get_GroundLayers = g_il2cpp.FindMethod(g_refs.kGamePawn, "get_GroundLayers", 0);
    g_refs.mGamePawn_get_GroundPos = g_il2cpp.FindMethod(g_refs.kGamePawn, "get_GroundPos", 0);
    g_refs.mGamePawn_get_InDefeatedState = g_il2cpp.FindMethod(g_refs.kGamePawn, "get_InDefeatedState", 0);
    g_refs.mGamePawn_IsMovementChangeBlocked = g_il2cpp.FindMethod(g_refs.kGamePawn, "IsMovementChangeBlocked", 0);
    g_refs.mGamePawn_StartMovement = g_il2cpp.FindMethod(g_refs.kGamePawn, "StartMovement", 2);
    g_refs.mGamePawn_get_GamePawnRefs = g_il2cpp.FindMethod(g_refs.kGamePawn, "get_GamePawnRefs", 0);
    g_refs.mGamePawnRefs_get_DodgeMovement = g_il2cpp.FindMethod(kGamePawnRefs, "get_DodgeMovement", 0);

    g_refs.mPlayerPawn_get_PlayerHead = g_il2cpp.FindMethod(g_refs.kPlayerPawn, "get_PlayerHead", 0);
    g_refs.mPlayerPawn_get_LeftHandTracker = g_il2cpp.FindMethod(g_refs.kPlayerPawn, "get_LeftHandTracker", 0);
    g_refs.mPlayerPawn_get_TurnController = g_il2cpp.FindMethod(g_refs.kPlayerPawn, "get_TurnController", 0);
    g_refs.mPlayerPawn_HapticRumble = g_il2cpp.FindMethod(g_refs.kPlayerPawn, "HapticRumble", 4);
    g_refs.mPlayerPawn_SnapTrackers = g_il2cpp.FindMethod(g_refs.kPlayerPawn, "SnapTrackers", 0);

    // Check handedness param type for HapticRumble & ClimbMovement.EndHold
    if (g_refs.mPlayerPawn_HapticRumble) {
        void* pt = g_il2cpp.method_get_param(g_refs.mPlayerPawn_HapticRumble, 3);
        char* tn = pt ? g_il2cpp.type_get_name(pt) : nullptr;
        if (tn && std::strstr(tn, "ExclusiveHandedness")) g_refs.haptic_left_val = 0;
        else g_refs.haptic_left_val = 1;
        LOGI("HapticRumble hand param type=%s -> left=%d", tn ? tn : "?", g_refs.haptic_left_val);
        if (tn && g_il2cpp.free_fn) g_il2cpp.free_fn(tn);
    }
    g_refs.mClimbMovement_EndHold = g_il2cpp.FindMethod(g_refs.kClimbMovement, "EndHold", 1);
    if (g_refs.mClimbMovement_EndHold) {
        void* pt = g_il2cpp.method_get_param(g_refs.mClimbMovement_EndHold, 0);
        char* tn = pt ? g_il2cpp.type_get_name(pt) : nullptr;
        if (tn && std::strstr(tn, "ExclusiveHandedness")) {
            g_refs.climb_left_val = 0; g_refs.climb_right_val = 1;
        } else {
            g_refs.climb_left_val = 1; g_refs.climb_right_val = 2;
        }
        LOGI("ClimbMovement.EndHold param type=%s -> L=%d R=%d", tn ? tn : "?", g_refs.climb_left_val, g_refs.climb_right_val);
        if (tn && g_il2cpp.free_fn) g_il2cpp.free_fn(tn);
    }

    g_refs.mTurnController_ApplyLocomotion = g_il2cpp.FindMethod(g_refs.kTurnController, "ApplyLocomotion", 0);
    g_refs.mTurnController_UpdateSmoothTurn = g_il2cpp.FindMethod(g_refs.kTurnController, "UpdateSmoothTurn", 4);
    g_refs.mTeleportPlayerPawn_Teleport3 = g_il2cpp.FindMethod(g_refs.kTeleportPlayerPawn, "Teleport", 3);

    g_refs.mCharacterRig_set_Velocity = g_il2cpp.FindMethod(g_refs.kCharacterRig, "set_Velocity", 1);
    g_refs.mCharacterRig_set_LandingBounceDisabled = g_il2cpp.FindMethod(g_refs.kCharacterRig, "set_LandingBounceDisabled", 1);

    g_refs.mComponent_get_transform = g_il2cpp.FindMethod(g_refs.kComponent, "get_transform", 0);
    g_refs.mGameObject_ctor_name = g_il2cpp.FindMethod(g_refs.kGameObject, ".ctor", 1, "String");
    g_refs.mGameObject_AddComponent = g_il2cpp.FindMethod(g_refs.kGameObject, "AddComponent", 1, "Type");
    g_refs.mGameObject_SetActive = g_il2cpp.FindMethod(g_refs.kGameObject, "SetActive", 1);
    g_refs.mGameObject_get_transform = g_il2cpp.FindMethod(g_refs.kGameObject, "get_transform", 0);
    g_refs.mGameObject_set_layer = g_il2cpp.FindMethod(g_refs.kGameObject, "set_layer", 1);
    g_refs.mTransform_SetParent = g_il2cpp.FindMethod(g_refs.kTransform, "SetParent", 2);
    g_refs.mObject_DontDestroyOnLoad = g_il2cpp.FindMethod(g_refs.kObject, "DontDestroyOnLoad", 1);
    g_refs.mShader_Find = g_il2cpp.FindMethod(g_refs.kShader, "Find", 1);
    g_refs.mMaterial_ctor_shader = g_il2cpp.FindMethod(g_refs.kMaterial, ".ctor", 1, "Shader");
    g_refs.mMaterial_SetColor_name = g_il2cpp.FindMethod(g_refs.kMaterial, "SetColor", 2, "String");
    g_refs.mRenderer_set_sharedMaterial = g_il2cpp.FindMethod(g_refs.kRenderer, "set_sharedMaterial", 1);
    g_refs.mRenderer_set_enabled = g_il2cpp.FindMethod(g_refs.kRenderer, "set_enabled", 1);
    g_refs.mRenderer_set_shadowCastingMode = g_il2cpp.FindMethod(g_refs.kRenderer, "set_shadowCastingMode", 1);
    g_refs.mRenderer_set_receiveShadows = g_il2cpp.FindMethod(g_refs.kRenderer, "set_receiveShadows", 1);
    g_refs.mLine_set_useWorldSpace = g_il2cpp.FindMethod(g_refs.kLineRenderer, "set_useWorldSpace", 1);
    g_refs.mLine_set_startWidth = g_il2cpp.FindMethod(g_refs.kLineRenderer, "set_startWidth", 1);
    g_refs.mLine_set_endWidth = g_il2cpp.FindMethod(g_refs.kLineRenderer, "set_endWidth", 1);
    g_refs.mLine_set_numCapVertices = g_il2cpp.FindMethod(g_refs.kLineRenderer, "set_numCapVertices", 1);
    g_refs.mLine_set_positionCount = g_il2cpp.FindMethod(g_refs.kLineRenderer, "set_positionCount", 1);
    g_refs.mLine_SetPosition = g_il2cpp.FindMethod(g_refs.kLineRenderer, "SetPosition", 2);
    g_refs.mLine_set_startColor = g_il2cpp.FindMethod(g_refs.kLineRenderer, "set_startColor", 1);
    g_refs.mLine_set_endColor = g_il2cpp.FindMethod(g_refs.kLineRenderer, "set_endColor", 1);

    // Resolve fast Unity engine icalls
    #define ICALL(field, name) g_refs.field = reinterpret_cast<decltype(g_refs.field)>(g_il2cpp.resolve_icall(name))
    ICALL(icall_get_defaultPhysicsScene, "UnityEngine.Physics::get_defaultPhysicsScene_Injected");
    ICALL(icall_Raycast, "UnityEngine.PhysicsScene::Internal_Raycast_Injected");
    ICALL(icall_RaycastTest, "UnityEngine.PhysicsScene::Internal_RaycastTest_Injected");
    ICALL(icall_Transform_get_position, "UnityEngine.Transform::get_position_Injected");
    ICALL(icall_Transform_set_position, "UnityEngine.Transform::set_position_Injected");
    ICALL(icall_Transform_get_rotation, "UnityEngine.Transform::get_rotation_Injected");
    ICALL(icall_Transform_set_rotation, "UnityEngine.Transform::set_rotation_Injected");
    ICALL(icall_Time_get_realtimeSinceStartup, "UnityEngine.Time::get_realtimeSinceStartup");
    ICALL(icall_Time_get_timeScale, "UnityEngine.Time::get_timeScale");
    #undef ICALL

    // Resolve exact runtime field offsets (ZERO hardcoding!)
    if (g_refs.kInputMove) {
        g_refs.input_move_size = g_il2cpp.class_value_size(g_refs.kInputMove, nullptr);
        g_refs.off_primaryJoystick = g_il2cpp.FieldOffset(g_refs.kInputMove, "primaryJoystick", true);
        g_refs.off_primaryJoystickRaw = g_il2cpp.FieldOffset(g_refs.kInputMove, "primaryJoystickRaw", true);
        g_refs.off_primaryJoystickPress = g_il2cpp.FieldOffset(g_refs.kInputMove, "primaryJoystickPress", true);
        g_refs.off_sprintTrigger = g_il2cpp.FieldOffset(g_refs.kInputMove, "sprintTrigger", true);
        g_refs.off_sprintHeld = g_il2cpp.FieldOffset(g_refs.kInputMove, "sprintHeld", true);
    }
    g_refs.off_tc_currTurnMethod = g_il2cpp.FieldOffset(g_refs.kTurnController, "_currTurnMethod", false);
    g_refs.off_tp_doTeleportOnEnable = g_il2cpp.FieldOffset(g_refs.kTeleportPlayerPawn, "_doTeleportOnEnable", false);
    g_refs.off_rig_ceilingLayers = g_il2cpp.FieldOffset(g_refs.kCharacterRig, "_ceilingLayers", false);
    g_refs.off_dodge_sideStepDur = g_il2cpp.FieldOffset(g_refs.kDodgeMovement, "_sideStepSmoothTurnDuration", false);
    g_refs.off_dodge_duckDur = g_il2cpp.FieldOffset(g_refs.kDodgeMovement, "_duckSmoothTurnDuration", false);

    LOGI("InputMove size=%d joy=%d raw=%d press=%d sprint=%d/%d | TurnMethod off=%d snapVal=%d",
         g_refs.input_move_size, g_refs.off_primaryJoystick, g_refs.off_primaryJoystickRaw,
         g_refs.off_primaryJoystickPress, g_refs.off_sprintTrigger, g_refs.off_sprintHeld,
         g_refs.off_tc_currTurnMethod, g_refs.snap_turn_method_val);

    // An incompatible InputMove layout must not enable teleport alongside native walking.
    auto fits = [](int offset, int size) {
        return offset < 0 || offset <= g_refs.input_move_size - size;
    };
    if (g_refs.input_move_size <= 0 || g_refs.input_move_size > 2048 ||
        g_refs.off_primaryJoystick < 0 || !fits(g_refs.off_primaryJoystick, sizeof(Vec2)) ||
        !fits(g_refs.off_primaryJoystickRaw, sizeof(Vec2)) || !fits(g_refs.off_primaryJoystickPress, 1) ||
        !fits(g_refs.off_sprintTrigger, 1) || !fits(g_refs.off_sprintHeld, 1)) {
        LOGE("Unsupported InputMove layout. Comfort Teleport disabled.");
        if (thr) g_il2cpp.thread_detach(thr);
        return;
    }

    // Install ARM64 inline hooks
    void* p_imu = Il2CppApi::GetMethodPtr(g_refs.mGamePawn_InputMovementUpdate);
    void* p_tc = Il2CppApi::GetMethodPtr(g_refs.mTurnController_ApplyLocomotion);
    void* p_ust = Il2CppApi::GetMethodPtr(g_refs.mTurnController_UpdateSmoothTurn);

    bool h1 = p_imu && comfort::Arm64Hook::Install(p_imu, (void*)&Hook_GamePawn_InputMovementUpdate, (void**)&g_orig_InputMovementUpdate);
    bool h2 = p_tc && comfort::Arm64Hook::Install(p_tc, (void*)&Hook_TurnController_ApplyLocomotion, (void**)&g_orig_TurnApplyLocomotion);
    bool h3 = p_ust && comfort::Arm64Hook::Install(p_ust, (void*)&Hook_TurnController_UpdateSmoothTurn, (void**)&g_orig_UpdateSmoothTurn);

    LOGI("Icalls: phys=%p ray=%p rayTest=%p getPos=%p setPos=%p getRot=%p time=%p scale=%p",
         (void*)g_refs.icall_get_defaultPhysicsScene, (void*)g_refs.icall_Raycast,
         (void*)g_refs.icall_RaycastTest, (void*)g_refs.icall_Transform_get_position,
         (void*)g_refs.icall_Transform_set_position, (void*)g_refs.icall_Transform_get_rotation,
         (void*)g_refs.icall_Time_get_realtimeSinceStartup, (void*)g_refs.icall_Time_get_timeScale);
    LOGI("Hooks installed: InputMovementUpdate=%d (%p) TurnApply=%d (%p) SmoothTurnBlock=%d (%p)",
         h1, p_imu, h2, p_tc, h3, p_ust);

    if (thr) g_il2cpp.thread_detach(thr);
}
