#include <android/log.h>
#include <dlfcn.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdint>
#include <cstring>

#include "../../../quest-common/arm64_hook.h"
#include "../../../quest-common/input_gate.h"
#include "../../../quest-common/teleport_math.h"
#include "../../../quest-common/live_roundtrip.h"
#include "movement_policy.h"

namespace {

static constexpr const char* kLogPath   = "/sdcard/Android/data/com.Sanzaru.Wrath2/files/comfort_teleport.log";
#ifdef COMFORT_TEST
static constexpr const char* kInboxPath = "inbox.txt";
static constexpr const char* kResPath = "result.txt";
#else
static constexpr const char* kInboxPath = "/sdcard/Android/data/com.Sanzaru.Wrath2/files/comfort_test_inbox.txt";
static constexpr const char* kResPath   = "/sdcard/Android/data/com.Sanzaru.Wrath2/files/comfort_test_result.txt";
#endif

static double NowSeconds() {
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
    __android_log_print(prio, "ComfortWrath2", "%s", buf);
    FILE* f = std::fopen(kLogPath, "a");
    if (f) {
        std::fprintf(f, "[%.2f][%s] %s\n", NowSeconds(), level, buf);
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

struct FVector { float X, Y, Z; };
struct FRotator { float Pitch, Yaw, Roll; };
struct FLinearColor { float R, G, B, A; };
struct FName { uint32_t ComparisonIndex; uint32_t Number; };
struct TStatId { const void* StatIdPtr; };

struct FAW_CharacterTeleportParams {
    FVector DestLocation;         // +0x00
    FRotator DestRotation;        // +0x0c
    uint8_t bIsATest;             // +0x18
    uint8_t bNoCheck;             // +0x19
    uint8_t bWithPreTeleportVFX;  // +0x1a
    uint8_t bWithPostTeleportVFX; // +0x1b
};
static_assert(sizeof(FAW_CharacterTeleportParams) == 0x1c, "FAW_CharacterTeleportParams size mismatch");

struct FSanInputUpdateParams {
    void* InputComp;      // +0x00 (const USanInputComponent*)
    float DeltaTime;      // +0x08
    uint32_t BlockFlags0; // +0x0c
    uint32_t BlockFlags1; // +0x10
};

using namespace comfort::wrath2;

static inline Vec3 UeToCanon(const FVector& v) { return {v.X * 0.01f, v.Z * 0.01f, v.Y * 0.01f}; }
static inline Vec3 UeDirToCanon(const FVector& v) { return {v.X, v.Z, v.Y}; }
static inline FVector CanonToUe(const Vec3& v) { return {v.x * 100.0f, v.z * 100.0f, v.y * 100.0f}; }

// ============================================================================
// Resolved UE4 & Wrath2 Function Pointers (ALL 39 symbols verified in libUE4.so)
// ============================================================================
struct Wrath2Api {
    void* pHandleInput = nullptr;
    void* pAddTraversalInput = nullptr;

    float   (*GetAxisValue)(const void* input_comp, uint8_t axis) = nullptr;
    bool    (*IsPressed)(const void* input_comp, uint8_t button) = nullptr;
    bool    (*IsInputBlocked)(const FSanInputUpdateParams* params) = nullptr;
    void*   (*GetActiveUIMenuManager)(const void* pc) = nullptr;
    bool    (*PC_CanMove)(const void* pc) = nullptr;
    uint8_t (*GetDominantHand)(const void* world_ctx) = nullptr;
    void    (*SetHapticsByValue)(void* pc, float freq, float amp, uint8_t hand) = nullptr;

    void*    (*Actor_GetWorld)(const void* actor) = nullptr;
    bool     (*World_HasBegunPlay)(const void* world) = nullptr;
    void*    (*GetMotionController)(const void* player_char, uint8_t aw_hand) = nullptr;
    FVector  (*GetComponentLocation)(const void* scene_comp) = nullptr;
    FRotator (*GetComponentRotation)(const void* scene_comp) = nullptr;
    FVector  (*GetForwardVector)(const void* scene_comp) = nullptr;
    FVector  (*GetFootLocation)(const void* aw_char) = nullptr;
    bool     (*IsDead)(const void* aw_char) = nullptr;
    bool     (*IsInteracting)(const void* aw_char) = nullptr;
    bool     (*IsMortalScaleCharacter)(const void* player_char) = nullptr;
    bool     (*IsClimbing)(const void* move_comp) = nullptr;
    bool     (*IsMounted)(const void* move_comp) = nullptr;
    void*    (*GetMountMoveCompIfMounted)(void* move_comp) = nullptr;
    void     (*SetMoveMode)(void* move_comp, uint8_t move_mode) = nullptr;
    void     (*StopTraversal)(void* move_comp, bool bLandOrFall) = nullptr;
    void     (*ClearGrapple)(void* move_comp) = nullptr;
    void     (*ExitHazard)(void* move_comp) = nullptr;
    void     (*ClimbEnd)(void* player_char) = nullptr;
    bool     (*TeleportToGroundLocation)(void* aw_char, const FAW_CharacterTeleportParams& params) = nullptr;
    void*    (*GetAWPlayerCharStaticClass)() = nullptr;

    bool (*LineTraceSingleByChannel)(
        const void* world, void* out_hit, const FVector& start, const FVector& end,
        uint8_t channel, const void* query_params, const void* response_params) = nullptr;
    void (*InitCollisionQueryParams)(
        void* self, FName trace_tag, const TStatId& stat_id, bool bTraceComplex, const void* ignore_actor) = nullptr;
    void (*AddIgnoredActor)(void* query_params, const void* actor) = nullptr;
    const void* pDefaultResponseParam = nullptr;

    void* (*LineBatch_StaticClass)() = nullptr;
    void  (*InitStaticConstructParams)(void* params, const void* uclass) = nullptr;
    void* (*StaticConstructObject)(const void* params) = nullptr;
    void  (*RegisterComponentWithWorld)(void* comp, void* world, void* ctx) = nullptr;
    void  (*LineBatch_DrawLine)(void* comp, const FVector& start, const FVector& end,
                                const FLinearColor& color, uint8_t depth_prio, float thickness, float lifetime) = nullptr;
    void  (*LineBatch_Flush)(void* comp) = nullptr;

    bool Load(void* ue4) {
        #define SYM(field, name) field = reinterpret_cast<decltype(field)>(dlsym(ue4, name)); \
            if (!field) { LOGE("Missing UE4 symbol: %s", name); return false; }
        SYM(pHandleInput, "_ZN20AAW_PlayerController11HandleInputER21FSanInputUpdateParams");
        SYM(pAddTraversalInput, "_ZN30UAW_CharacterMovementComponent17AddTraversalInputERK7FVectorfb");
        SYM(GetAxisValue, "_ZNK18USanInputComponent12GetAxisValueE8eSanAxis");
        SYM(IsPressed, "_ZNK18USanInputComponent9IsPressedE10eSanButton");
        SYM(IsInputBlocked, "_ZNK21FSanInputUpdateParams14IsInputBlockedEv");
        SYM(GetActiveUIMenuManager, "_ZNK20AAW_PlayerController22GetActiveUIMenuManagerEv");
        SYM(PC_CanMove, "_ZNK20AAW_PlayerController7CanMoveEv");
        SYM(GetDominantHand, "_ZN10UAW_BPUtil15GetDominantHandEPK7UObject");
        SYM(SetHapticsByValue, "_ZN17APlayerController17SetHapticsByValueEff15EControllerHand");

        SYM(Actor_GetWorld, "_ZNK6AActor8GetWorldEv");
        SYM(World_HasBegunPlay, "_ZNK6UWorld12HasBegunPlayEv");
        SYM(GetMotionController, "_ZNK19AAW_PlayerCharacter19GetMotionControllerE8EAW_Hand");
        SYM(GetComponentLocation, "_ZNK15USceneComponent23K2_GetComponentLocationEv");
        SYM(GetComponentRotation, "_ZNK15USceneComponent23K2_GetComponentRotationEv");
        SYM(GetForwardVector, "_ZNK15USceneComponent16GetForwardVectorEv");
        SYM(GetFootLocation, "_ZNK13AAW_Character15GetFootLocationEv");
        SYM(IsDead, "_ZNK13AAW_Character6IsDeadEv");
        SYM(IsInteracting, "_ZNK13AAW_Character13IsInteractingEv");
        SYM(IsMortalScaleCharacter, "_ZNK19AAW_PlayerCharacter22IsMortalScaleCharacterEv");
        SYM(IsClimbing, "_ZNK30UAW_CharacterMovementComponent10IsClimbingEv");
        SYM(IsMounted, "_ZNK30UAW_CharacterMovementComponent9IsMountedEv");
        SYM(GetMountMoveCompIfMounted, "_ZN30UAW_CharacterMovementComponent25GetMountMoveCompIfMountedEv");
        SYM(SetMoveMode, "_ZN30UAW_CharacterMovementComponent11SetMoveModeE9EMoveMode");
        SYM(StopTraversal, "_ZN30UAW_CharacterMovementComponent13StopTraversalEb");
        SYM(ClearGrapple, "_ZN30UAW_CharacterMovementComponent12ClearGrappleEv");
        SYM(ExitHazard, "_ZN30UAW_CharacterMovementComponent10ExitHazardEv");
        SYM(ClimbEnd, "_ZN19AAW_PlayerCharacter8ClimbEndEv");
        SYM(TeleportToGroundLocation, "_ZN13AAW_Character27AW_TeleportToGroundLocationERK27FAW_CharacterTeleportParams");
        SYM(GetAWPlayerCharStaticClass, "_ZN19AAW_PlayerCharacter21GetPrivateStaticClassEv");

        SYM(LineTraceSingleByChannel, "_ZNK6UWorld24LineTraceSingleByChannelER10FHitResultRK7FVectorS4_17ECollisionChannelRK21FCollisionQueryParamsRK24FCollisionResponseParams");
        SYM(InitCollisionQueryParams, "_ZN21FCollisionQueryParamsC2E5FNameRK7TStatIdbPK6AActor");
        SYM(AddIgnoredActor, "_ZN21FCollisionQueryParams15AddIgnoredActorEPK6AActor");
        SYM(pDefaultResponseParam, "_ZN24FCollisionResponseParams20DefaultResponseParamE");

        SYM(LineBatch_StaticClass, "_ZN19ULineBatchComponent11StaticClassEv");
        SYM(InitStaticConstructParams, "_ZN32FStaticConstructObjectParametersC2EPK6UClass");
        SYM(StaticConstructObject, "_Z30StaticConstructObject_InternalRK32FStaticConstructObjectParameters");
        SYM(RegisterComponentWithWorld, "_ZN15UActorComponent26RegisterComponentWithWorldEP6UWorldP25FRegisterComponentContext");
        SYM(LineBatch_DrawLine, "_ZN19ULineBatchComponent8DrawLineERK7FVectorS2_RK12FLinearColorhff");
        SYM(LineBatch_Flush, "_ZN19ULineBatchComponent5FlushEv");
        #undef SYM
        return true;
    }
};

static Wrath2Api g_ue4;
static ModConfig g_cfg;
static TeleportMode g_mode = TeleportMode::Normal;
static InputGate g_gate;
static TeleportSolver g_solver;

static constexpr size_t kOff_PC_Pawn            = 0x260;
static constexpr size_t kOff_PC_SnapTurnEnabled = 0x748;
static constexpr size_t kOff_PC_SnapTurnAngle   = 0x74c;
static constexpr size_t kOff_Actor_RootComp     = 0x140;
static constexpr size_t kOff_Char_Movement      = 0x298;
static constexpr size_t kOff_Char_AWMovement    = 0x2f90;
static constexpr size_t kOff_Move_OwnerChar     = 0xde8;
static constexpr size_t kOff_Move_MoveMode      = 0xdf8;
static constexpr size_t kOff_Player_CameraComp  = 0x4f88;
static constexpr size_t kOff_World_LineBatcher  = 0x40;
static constexpr size_t kOff_World_PersistBatch = 0x48;
static constexpr size_t kOff_World_FgLineBatch  = 0x50;

static bool IsAWPlayerCharacter(const void* obj) {
    if (!obj || !g_ue4.GetAWPlayerCharStaticClass) return false;
    const uint8_t* target_cls = reinterpret_cast<const uint8_t*>(g_ue4.GetAWPlayerCharStaticClass());
    const uint8_t* obj_cls = *reinterpret_cast<const uint8_t* const*>(reinterpret_cast<const uint8_t*>(obj) + 0x10);
    if (!target_cls || !obj_cls) return false;
    int32_t target_idx = *reinterpret_cast<const int32_t*>(target_cls + 0x38);
    int32_t obj_cnt = *reinterpret_cast<const int32_t*>(obj_cls + 0x38);
    if (target_idx < 0 || target_idx > obj_cnt) return false;
    const uintptr_t* base_arr = *reinterpret_cast<const uintptr_t* const*>(obj_cls + 0x30);
    if (!base_arr) return false;
    return base_arr[target_idx] == reinterpret_cast<uintptr_t>(target_cls + 0x30);
}

static void* GetAWMoveComp(void* pawn) {
    if (!pawn) return nullptr;
    void* aw_mc = *reinterpret_cast<void**>(reinterpret_cast<uint8_t*>(pawn) + kOff_Char_AWMovement);
    return aw_mc ? aw_mc : *reinterpret_cast<void**>(reinterpret_cast<uint8_t*>(pawn) + kOff_Char_Movement);
}

static uint8_t GetMoveMode(void* move_comp) {
    if (!move_comp) return MM_None;
    return *(reinterpret_cast<const uint8_t*>(move_comp) + kOff_Move_MoveMode);
}


// ============================================================================
// Sleek Zero-Ghosting Stereo VR Renderer (Prefers UWorld::LineBatcher +0x40!)
// ============================================================================
struct WrathVisuals {
    void* last_world = nullptr;
    void* line_batch = nullptr;
    bool auto_flushed = false; // true when using UWorld::LineBatcher (+0x40), flushed every frame by UE4!
    bool owns_batch = false;
    bool visible = false;
    Vec3 arc_pts[TeleportSolver::kMaxArcPoints];
    int arc_count = 0;

    void EnsureBatch(void* world) {
        if (!world) return;
        if (world != last_world) {
            last_world = world;
            line_batch = nullptr;
            auto_flushed = false;
            owns_batch = false;
            visible = false;

            void** main_slot = reinterpret_cast<void**>(reinterpret_cast<uint8_t*>(world) + kOff_World_LineBatcher);
            void** fg_slot   = reinterpret_cast<void**>(reinterpret_cast<uint8_t*>(world) + kOff_World_FgLineBatch);
            if (*main_slot) {
                // Best choice: UE4 flushes UWorld::LineBatcher every single frame -> zero ghosting!
                line_batch = *main_slot;
                auto_flushed = true;
                owns_batch = false;
                LOGI("Using UWorld::LineBatcher=%p (auto-flushed per frame)", line_batch);
            } else if (*fg_slot) {
                line_batch = *fg_slot;
                auto_flushed = false;
                owns_batch = false;
                LOGI("Using existing ForegroundLineBatcher=%p", line_batch);
            } else {
                void* cls = g_ue4.LineBatch_StaticClass();
                if (cls) {
                    alignas(16) uint8_t params[128]{};
                    g_ue4.InitStaticConstructParams(params, cls);
                    *reinterpret_cast<void**>(params + 0x08) = world;
                    *reinterpret_cast<uint32_t*>(params + 0x18) = 0x00000008u;
                    void* comp = g_ue4.StaticConstructObject(params);
                    if (comp) {
                        g_ue4.RegisterComponentWithWorld(comp, world, nullptr);
                        *fg_slot = comp;
                        line_batch = comp;
                        owns_batch = true;
                        LOGI("Created & rooted ForegroundLineBatcher=%p", comp);
                    }
                }
            }
        }
    }

    void Hide() {
        if (!visible) return;
        if (line_batch && owns_batch) {
            g_ue4.LineBatch_Flush(line_batch);
        }
        visible = false;
    }

    void Draw(void* world, const LandingResult& landing, bool is_free_mode) {
        EnsureBatch(world);
        if (!line_batch) return;
        if (owns_batch) {
            g_ue4.LineBatch_Flush(line_batch);
        }
        visible = true;

        FLinearColor col = landing.valid
            ? (is_free_mode ? FLinearColor{0.15f, 0.85f, 1.0f, 1.0f} : FLinearColor{0.10f, 1.0f, 0.45f, 1.0f})
            : FLinearColor{1.0f, 0.20f, 0.12f, 1.0f};

        // Sleek AAA VR line widths verified from Quest 3 stereo screencap (in UE4 cm!):
        const uint8_t depth_prio = 0; // SDPG_World (proper 3D depth-testing!)
        const float arc_thick  = 0.90f;
        const float ring_outer = 1.35f;
        const float ring_inner = 0.75f;
        const float beacon_th  = 1.20f;
        const float lifetime   = auto_flushed ? 0.0f : 0.020f;

        for (int i = 0; i + 1 < arc_count; ++i) {
            FVector a = CanonToUe(arc_pts[i]);
            FVector b = CanonToUe(arc_pts[i + 1]);
            g_ue4.LineBatch_DrawLine(line_batch, a, b, col, depth_prio, arc_thick, lifetime);
        }

        if (arc_count > 1) {
            constexpr int kSegs = 32;
            const float radii[2]  = {0.34f, 0.13f};
            const float thicks[2] = {ring_outer, ring_inner};
            const float lift_m = 0.04f;
            for (int r = 0; r < 2; ++r) {
                FVector prev{};
                for (int i = 0; i <= kSegs; ++i) {
                    float ang = (static_cast<float>(i) * 6.2831853f) / static_cast<float>(kSegs);
                    Vec3 pt{
                        landing.point.x + std::cos(ang) * radii[r],
                        landing.point.y + lift_m,
                        landing.point.z + std::sin(ang) * radii[r]
                    };
                    FVector cur = CanonToUe(pt);
                    if (i > 0) {
                        g_ue4.LineBatch_DrawLine(line_batch, prev, cur, col, depth_prio, thicks[r], lifetime);
                    }
                    prev = cur;
                }
            }
            if (landing.valid && landing.is_ledge_or_climb) {
                FVector bot = CanonToUe({landing.point.x, landing.point.y + 0.04f, landing.point.z});
                FVector top = CanonToUe({landing.point.x, landing.point.y + 0.42f, landing.point.z});
                g_ue4.LineBatch_DrawLine(line_batch, bot, top, col, depth_prio, beacon_th, lifetime);
            }
        }
    }
};

static WrathVisuals g_vis;
static LandingResult g_last_landing{};
static void* g_suppress_move_comp = nullptr;
static void* g_suppress_mount_move_comp = nullptr;
static int   g_suppressed_count = 0;
static void* g_input_world = nullptr;
static void* g_input_pawn = nullptr;
static void* g_input_mount = nullptr;
static void* g_input_move_comp = nullptr;
static Route g_input_route = Route::Blocked;
static uint8_t g_aim_hand = 0;
static bool  g_haptic_active = false;
static uint8_t g_haptic_hand = 0;
static double g_haptic_stop_at = 0.0;

static void PulseHaptic(void* pc, uint8_t hand, float amp, double dur_sec, double now) {
    if (!pc || !g_ue4.SetHapticsByValue) return;
    g_ue4.SetHapticsByValue(pc, 0.5f, amp, hand);
    g_haptic_active = true;
    g_haptic_hand = hand;
    g_haptic_stop_at = now + dur_sec;
}

struct UePhysCtx {
    void* world = nullptr;
    void* player_actor = nullptr;
    void* extra_ignore_actor = nullptr;
};

static bool Wrath2_Raycast(void* ctx_v, Vec3 origin_m, Vec3 dir_m, float dist_m, bool /*skip_actors*/, RayHit& out_hit) {
    auto* ctx = reinterpret_cast<UePhysCtx*>(ctx_v);
    if (!ctx->world) return false;

    FVector start = CanonToUe(origin_m);
    FVector end = CanonToUe(origin_m + dir_m * dist_m);

    alignas(16) uint8_t hit_buf[256]{};
    alignas(16) uint8_t qparams[256]{};
    FName tag{0, 0};
    TStatId stat{nullptr};
    g_ue4.InitCollisionQueryParams(qparams, tag, stat, false, ctx->player_actor);
    if (ctx->extra_ignore_actor && ctx->extra_ignore_actor != ctx->player_actor) {
        g_ue4.AddIgnoredActor(qparams, ctx->extra_ignore_actor);
    }

    bool hit = g_ue4.LineTraceSingleByChannel(
        ctx->world, hit_buf, start, end, 3, qparams, g_ue4.pDefaultResponseParam);
    if (!hit) {
        out_hit.hit = false;
        return false;
    }

    FVector impact_pt = *reinterpret_cast<const FVector*>(hit_buf + 0x18);
    FVector impact_n  = *reinterpret_cast<const FVector*>(hit_buf + 0x30);
    float dist_cm     = *reinterpret_cast<const float*>(hit_buf + 0x08);

    out_hit.hit = true;
    out_hit.point = UeToCanon(impact_pt);
    out_hit.normal = UeDirToCanon(impact_n).Normalized();
    out_hit.distance = dist_cm * 0.01f;
    out_hit.stable_surface = true;
    return true;
}

static bool Wrath2_SpaceClear(void* ctx_v, Vec3 foot_m, float eye_height_m) {
    float h = eye_height_m;
    if (h < 0.80f) h = 0.80f;
    if (h > 2.30f) h = 2.30f;

    RayHit hit{};
    if (Wrath2_Raycast(ctx_v, {foot_m.x, foot_m.y + 0.15f, foot_m.z}, {0, 1, 0}, h, false, hit) && hit.hit) {
        return false;
    }
    Vec3 eyes{foot_m.x, foot_m.y + h, foot_m.z};
    const Vec3 dirs[4] = {{1, 0, 0}, {-1, 0, 0}, {0, 0, 1}, {0, 0, -1}};
    for (const Vec3& d : dirs) {
        if (Wrath2_Raycast(ctx_v, eyes, d, 0.12f, false, hit) && hit.hit) {
            return false;
        }
    }
    return true;
}

static void* ResolveMountChar(void* move_comp, void* player_char, void*& mount_move) {
    mount_move = g_ue4.GetMountMoveCompIfMounted(move_comp);
    if (!mount_move || mount_move == move_comp) return nullptr;
    void* actor = *reinterpret_cast<void**>(reinterpret_cast<uint8_t*>(mount_move) + kOff_Move_OwnerChar);
    return (actor && actor != player_char) ? actor : nullptr;
}

static bool EvaluateWrathAim(void* world, void* player_char, void* mount_char,
                             uint8_t aim_hand, bool is_free, bool is_climbing,
                             LandingResult& out_landing) {
    void* ctrl = g_ue4.GetMotionController(player_char, aim_hand);
    void* cam_comp = *reinterpret_cast<void**>(reinterpret_cast<uint8_t*>(player_char) + kOff_Player_CameraComp);
    if (!ctrl) return false;

    FVector ctrl_loc = g_ue4.GetComponentLocation(ctrl);
    FVector ctrl_fwd = g_ue4.GetForwardVector(ctrl);
    FVector foot_ue  = g_ue4.GetFootLocation(mount_char ? mount_char : player_char);

    float eye_h_m = 1.60f;
    if (cam_comp) {
        FVector cam_loc = g_ue4.GetComponentLocation(cam_comp);
        float eh = (cam_loc.Z - foot_ue.Z) * 0.01f;
        if (eh >= 0.7f && eh <= 2.4f) eye_h_m = eh;
    }

    Vec3 origin_m = UeToCanon(ctrl_loc);
    Vec3 dir_m    = UeDirToCanon(ctrl_fwd).Normalized();
    Vec3 foot_m   = UeToCanon(foot_ue);
    if (!origin_m.IsFinite() || !foot_m.IsFinite() || !dir_m.IsFinite() || dir_m.SqrLen() < 0.25f)
        return false;

    UePhysCtx pctx{world, player_char, mount_char};
    PhysicsCallbacks phys{&pctx, Wrath2_Raycast, Wrath2_SpaceClear};

    float saved_range = g_solver.max_range;
    g_solver.max_range = AimRange(saved_range, mount_char != nullptr);

    if (is_free) {
        out_landing = g_solver.AimFree(phys, origin_m, dir_m, foot_m, g_cfg.free_distance_m, g_vis.arc_pts, g_vis.arc_count);
    } else {
        out_landing = g_solver.AimNormal(phys, origin_m, dir_m, foot_m, eye_h_m, g_vis.arc_pts, g_vis.arc_count, is_climbing);
    }

    g_solver.max_range = saved_range;
    return true;
}

static bool ExecuteWrathTeleport(void* pc, void* player_char, void* move_comp, void* mount_char,
                                 uint8_t haptic_hand, const LandingResult& landing, double now, bool feedback = true) {
    if (!pc || !player_char || !move_comp || !landing.valid || !landing.point.IsFinite()) return false;
    uint8_t mm = GetMoveMode(move_comp);
    bool mounted = g_ue4.IsMounted(move_comp);
    void* mount_move = nullptr;
    void* current_mount = mounted ? ResolveMountChar(move_comp, player_char, mount_move) : nullptr;
    if (current_mount != mount_char) return false;
    Route route = ResolveRoute(mm, mm == MM_Climb || g_ue4.IsClimbing(move_comp), mounted, current_mount != nullptr);
    if (route != g_input_route || route == Route::Blocked) return false;

    // Validate the destination actor before releasing a climb, tether or mount.
    void* target_char = current_mount ? current_mount : player_char;
    void* root_comp = *reinterpret_cast<void**>(reinterpret_cast<uint8_t*>(target_char) + kOff_Actor_RootComp);
    if (!root_comp) return false;
    FRotator rot{0.0f, g_ue4.GetComponentRotation(root_comp).Yaw, 0.0f};
    if (!std::isfinite(rot.Yaw)) return false;
    Vec3 dest_m{landing.point.x, landing.point.y + TeleportSolver::kLiftMeters, landing.point.z};
    FAW_CharacterTeleportParams tp{};
    tp.DestLocation = CanonToUe(dest_m);
    tp.DestRotation = rot;
    tp.bIsATest = 0;
    // Mounted collision volumes can be much wider than the rider's.
    tp.bNoCheck = mount_char ? 0 : 1;
    tp.bWithPreTeleportVFX = 0;
    tp.bWithPostTeleportVFX = 0;

    if (!PrepareLanding(g_ue4, route, player_char, move_comp)) return false;
    if (route != Route::Ground && route != Route::Mount && GetMoveMode(move_comp) != MM_Navmesh) return false;
    bool ok = g_ue4.TeleportToGroundLocation(target_char, tp);
    if (ok && feedback) PulseHaptic(pc, haptic_hand, 0.35f, 0.055, now);
    LOGI("Wrath2 Teleported ok=%d target=%s prevMode=%u -> (%.2f, %.2f, %.2f)m [%s]",
         ok ? 1 : 0, mount_char ? "MOUNT" : "PLAYER", static_cast<unsigned>(mm),
         dest_m.x, dest_m.y, dest_m.z, landing.reason);
    return ok;
}

static void RunWrathSelfTest(void* pc, void* world, void* player_char, void* move_comp) {
    uint8_t dom = g_ue4.GetDominantHand(pc);
    uint8_t aim_hand = (dom == 0) ? 1 : 0;
    void* ctrl = g_ue4.GetMotionController(player_char, aim_hand);
    uint8_t snap_en = *(reinterpret_cast<uint8_t*>(pc) + kOff_PC_SnapTurnEnabled);
    float snap_ang = *reinterpret_cast<float*>(reinterpret_cast<uint8_t*>(pc) + kOff_PC_SnapTurnAngle);
    uint8_t mm = GetMoveMode(move_comp);
    bool mortal = g_ue4.IsMortalScaleCharacter(player_char);
    bool dead = g_ue4.IsDead(player_char);
    bool interacting = g_ue4.IsInteracting(player_char);
    Vec3 foot_m = UeToCanon(g_ue4.GetFootLocation(player_char));

    UePhysCtx pctx{world, player_char, nullptr};
    RayHit down{};
    bool hit_ground = Wrath2_Raycast(&pctx, {foot_m.x, foot_m.y + 0.8f, foot_m.z}, {0.0f, -1.0f, 0.0f}, 4.0f, true, down);
    void* lb0 = *reinterpret_cast<void**>(reinterpret_cast<uint8_t*>(world) + kOff_World_LineBatcher);
    void* lb1 = *reinterpret_cast<void**>(reinterpret_cast<uint8_t*>(world) + kOff_World_PersistBatch);
    void* lb2 = *reinterpret_cast<void**>(reinterpret_cast<uint8_t*>(world) + kOff_World_FgLineBatch);

    LOGI("SELFTEST world=%p pawn=%p mc=%p mm=%u mortal=%d dead=%d inter=%d dom=%u ctrl=%p snap=%u(%.0fdeg) foot=(%.2f,%.2f,%.2f) rayDown=%d(y=%.2f ny=%.2f) LB=(%p,%p,%p)",
         world, player_char, move_comp, static_cast<unsigned>(mm),
         mortal ? 1 : 0, dead ? 1 : 0, interacting ? 1 : 0, static_cast<unsigned>(dom),
         ctrl, static_cast<unsigned>(snap_en), snap_ang,
         foot_m.x, foot_m.y, foot_m.z, hit_ground ? 1 : 0, down.point.y, down.normal.y, lb0, lb1, lb2);
}

static void WriteTestResult(const char* text, bool append = true) {
    FILE* f = std::fopen(kResPath, append ? "a" : "w");
    if (f) {
        std::fputs(text, f);
        std::fclose(f);
    }
}

using HandleInputFn = void(*)(void* pc, FSanInputUpdateParams* params);
static HandleInputFn g_orig_HandleInput = nullptr;

using AddTraversalInputFn = void(*)(void* move_comp, const FVector* world_dir, float scale, bool bForce);
static AddTraversalInputFn g_orig_AddTraversalInput = nullptr;

static void Hook_AddTraversalInput(void* move_comp, const FVector* world_dir, float scale, bool bForce) {
    if (move_comp && (move_comp == g_suppress_move_comp || move_comp == g_suppress_mount_move_comp)) {
        ++g_suppressed_count;
        FVector zero{0.0f, 0.0f, 0.0f};
        g_orig_AddTraversalInput(move_comp, &zero, 0.0f, false);
        return;
    }
    g_orig_AddTraversalInput(move_comp, world_dir, scale, bForce);
}

// ============================================================================
// Comprehensive 12-Scenario Live In-Engine Edge-Case Suite (`edgesuite`)
// Runs safely on UE4 GameThread and restores exact initial state when done!
// ============================================================================
struct EdgeSuiteState {
    comfort::LiveRoundTrip trip;
    int stage = 0; // 0 = idle
    double next_at = 0.0;
    double last_poll_sec = 0.0;
    double drawtest_until = 0.0;
    uint8_t saved_mm = MM_Navmesh;
    Vec3 origin_foot{};
    float origin_yaw = 0.0f;
    LandingResult flat_target{};
    LandingResult stair_target{};
    int pass_cnt = 0;
    int fail_cnt = 0;
    int skip_cnt = 0;
    bool drew = false;
};
static EdgeSuiteState g_suite;

static void SuiteLog(bool ok, const char* fmt, ...) {
    char body[512];
    va_list ap;
    va_start(ap, fmt);
    std::vsnprintf(body, sizeof(body), fmt, ap);
    va_end(ap);
    char line[560];
    std::snprintf(line, sizeof(line), "[%s] %s\n", ok ? "PASS" : "FAIL", body);
    if (ok) ++g_suite.pass_cnt; else ++g_suite.fail_cnt;
    LOGI("%s", line);
    WriteTestResult(line);
}

static float GetActorYaw(void* actor) {
    void* root = actor ? *reinterpret_cast<void**>(reinterpret_cast<uint8_t*>(actor) + kOff_Actor_RootComp) : nullptr;
    if (!root) return 0.0f;
    return g_ue4.GetComponentRotation(root).Yaw;
}

static void StepEdgeSuite(void* pc, void* world, void* pawn, void* move_comp, void* mount_char,
                          uint8_t aim_hand, bool valid_player, bool menu_open, bool input_blocked,
                          bool allowed, double now, bool idle) {
    const bool ready = allowed && idle && !g_gate.IsAiming() && g_mode == TeleportMode::Normal &&
        !mount_char && g_input_route == Route::Ground && GetMoveMode(move_comp) == MM_Navmesh;
    if (!ready) g_suite.trip.Interrupt(WriteTestResult);
    if (g_suite.trip.Active()) {
        void* camera = *reinterpret_cast<void**>(reinterpret_cast<uint8_t*>(pawn) + kOff_Player_CameraComp);
        if (!camera) return g_suite.trip.Interrupt(WriteTestResult);
        const Vec3 foot = UeToCanon(g_ue4.GetFootLocation(pawn));
        const float height = UeToCanon(g_ue4.GetComponentLocation(camera)).y - foot.y;
        UePhysCtx ctx{world, pawn, nullptr};
        const PhysicsCallbacks physics{&ctx, Wrath2_Raycast, Wrath2_SpaceClear};
        g_suite.trip.Step(comfort::TestClock(), foot, height, g_solver, physics,
            [&](const LandingResult& lr) {
                return ExecuteWrathTeleport(pc, pawn, move_comp, nullptr, aim_hand, lr, now, false);
            }, WriteTestResult);
        return;
    }
    // Active stereo draw test window
    if (g_suite.drawtest_until > 0.0 && world && valid_player) {
        if (now < g_suite.drawtest_until) {
            Vec3 foot_m = UeToCanon(g_ue4.GetFootLocation(pawn));
            void* cam_comp = *reinterpret_cast<void**>(reinterpret_cast<uint8_t*>(pawn) + kOff_Player_CameraComp);
            Vec3 orig = cam_comp ? UeToCanon(g_ue4.GetComponentLocation(cam_comp)) : Vec3{foot_m.x, foot_m.y + 1.4f, foot_m.z};
            Vec3 fwd = cam_comp ? UeDirToCanon(g_ue4.GetForwardVector(cam_comp)).Normalized() : Vec3{0, 0, 1};
            Vec3 hfwd = Vec3{fwd.x, 0.0f, fwd.z}.Normalized();
            if (hfwd.SqrLen() < 0.25f) hfwd = {0, 0, 1};
            Vec3 hand_o = {orig.x, orig.y - 0.25f, orig.z};
            Vec3 tgt = {foot_m.x + hfwd.x * 2.5f, foot_m.y, foot_m.z + hfwd.z * 2.5f};
            TeleportSolver::BuildClimbArc(hand_o, tgt, g_vis.arc_pts, g_vis.arc_count);
            LandingResult lr{};
            lr.valid = true;
            lr.point = tgt;
            lr.is_ledge_or_climb = true;
            lr.reason = "drawtest";
            g_vis.Draw(world, lr, false);
            g_suite.drew |= g_vis.visible;
        } else {
            g_suite.drawtest_until = 0.0;
            g_vis.Hide();
            SuiteLog(g_suite.drew, "E12 draw commands submitted to LineBatcher (auto-flushed=%d)",
                     g_vis.auto_flushed ? 1 : 0);
            if (g_suite.stage == 5) {
                char sum[160];
                std::snprintf(sum, sizeof(sum), "=== EDGESUITE SUMMARY: %d passed, %d failed, %d skipped ===\n",
                              g_suite.pass_cnt, g_suite.fail_cnt, g_suite.skip_cnt);
                LOGI("%s", sum);
                WriteTestResult(sum);
                g_suite.stage = 0;
            }
        }
    }

    // Multi-stage live edge suite state machine
    if (g_suite.stage > 0 && g_suite.stage < 5 &&
        (!allowed || mount_char || GetMoveMode(move_comp) != MM_Navmesh || g_input_route != Route::Ground)) {
        WriteTestResult("[ABORTED] gameplay interrupted; check position before resuming\n");
        g_suite.stage = 0;
    }
    if (g_suite.stage > 0 && g_suite.stage < 5 && valid_player && world && move_comp && now >= g_suite.next_at) {
        if (g_suite.stage == 1) {
            // E01-E03 + E08-E11 synchronous checks + kick off E04 flat teleport!
            g_suite.saved_mm = GetMoveMode(move_comp);
            g_suite.origin_foot = UeToCanon(g_ue4.GetFootLocation(pawn));
            g_suite.origin_yaw = GetActorYaw(pawn);
            g_suite.flat_target = {};
            g_suite.stair_target = {};

            // E01: Live status & tutorial/locked guard check
            bool lock_expected = (IsModeBlocked(g_suite.saved_mm) || !g_ue4.PC_CanMove(pc) || menu_open || input_blocked);
            SuiteLog(allowed == !lock_expected,
                     "E01 State/Lock guard: moveMode=%u canMove=%d menu=%d blocked=%d -> allowed=%d (expected %d)",
                     static_cast<unsigned>(g_suite.saved_mm), g_ue4.PC_CanMove(pc) ? 1 : 0,
                     menu_open ? 1 : 0, input_blocked ? 1 : 0, allowed ? 1 : 0, lock_expected ? 0 : 1);

            // E02: Real 3D 8-direction probe + ceiling + free mode
            UePhysCtx pctx{world, pawn, mount_char};
            PhysicsCallbacks phys{&pctx, Wrath2_Raycast, Wrath2_SpaceClear};
            RayHit down{}, up{};
            bool hd = Wrath2_Raycast(&pctx, {g_suite.origin_foot.x, g_suite.origin_foot.y + 0.8f, g_suite.origin_foot.z}, {0, -1, 0}, 5.0f, true, down);
            bool hu = Wrath2_Raycast(&pctx, {g_suite.origin_foot.x, g_suite.origin_foot.y + 0.8f, g_suite.origin_foot.z}, {0, 1, 0}, 15.0f, true, up);
            Vec3 pts[TeleportSolver::kMaxArcPoints];
            int cnt = 0, flat_hits = 0, stair_hits = 0, bar_false_hops = 0;
            for (int i = 0; i < 8; ++i) {
                float ang = i * (6.2831853f / 8.0f);
                Vec3 d_down = Vec3{std::cos(ang), -0.32f, std::sin(ang)}.Normalized();
                LandingResult lr = g_solver.AimNormal(phys, {g_suite.origin_foot.x, g_suite.origin_foot.y + 1.15f, g_suite.origin_foot.z}, d_down, g_suite.origin_foot, 1.6f, pts, cnt, false);
                float dy = lr.point.y - g_suite.origin_foot.y;
                float dist = (lr.point - g_suite.origin_foot).Len();
                if (lr.valid && std::fabs(dy) < 0.25f && dist >= 0.8f) {
                    ++flat_hits;
                    if (!g_suite.flat_target.valid) g_suite.flat_target = lr;
                }
                if (lr.valid && dy > 0.65f && std::strcmp(lr.reason, "ready (stair top)") != 0) ++bar_false_hops;

                // Level/upward aim to locate real in-level stairs or elevated platforms!
                Vec3 d_lvl = Vec3{std::cos(ang), 0.02f, std::sin(ang)}.Normalized();
                LandingResult lru = g_solver.AimNormal(phys, {g_suite.origin_foot.x, g_suite.origin_foot.y + 1.15f, g_suite.origin_foot.z}, d_lvl, g_suite.origin_foot, 1.6f, pts, cnt, false);
                float dyu = lru.point.y - g_suite.origin_foot.y;
                if (lru.valid && dyu >= 0.60f && lru.is_ledge_or_climb) {
                    ++stair_hits;
                    if (!g_suite.stair_target.valid || dyu > (g_suite.stair_target.point.y - g_suite.origin_foot.y)) {
                        g_suite.stair_target = lru;
                    }
                }
            }
            LandingResult lf = g_solver.AimFree(phys, {g_suite.origin_foot.x, g_suite.origin_foot.y + 1.15f, g_suite.origin_foot.z}, {1, 0.2f, 0}, g_suite.origin_foot, g_cfg.free_distance_m, pts, cnt);
            SuiteLog(hd && flat_hits >= 2 && lf.valid,
                     "E02 Real 3D probe: down=%d(ny=%.2f) up=%d(ceil=+%.2fm) flatDirs=%d elevDirs=%d free=%d",
                     hd ? 1 : 0, down.normal.y, hu ? 1 : 0, hu ? (up.point.y - g_suite.origin_foot.y) : 0.0f,
                     flat_hits, stair_hits, lf.valid ? 1 : 0);

            // E03: Bar-counter / furniture downward-aim filter!
            SuiteLog(bar_false_hops == 0,
                     "E03 Downward-aim furniture/bar-counter filter: falseCounterHops=%d (must be 0!)", bar_false_hops);

            bool policies = true;
            for (uint8_t mode = 0; mode <= MM_Custom; ++mode) {
                Route route = ResolveRoute(mode, mode == MM_Climb, mode == MM_Mount, mode == MM_Mount);
                const bool expectedBlock = mode == 7 || mode == 11 || mode == 13 || mode == 14;
                policies &= (route == Route::Blocked) == expectedBlock;
            }
            SuiteLog(policies, "E08 policy check for all 15 movement modes");

            // E09: Live Hook_AddTraversalInput zero-drift suppression test
            int before_sup = g_suppressed_count;
            g_suppress_move_comp = move_comp;
            FVector fake_dir{1.0f, 0.0f, 0.0f};
            Hook_AddTraversalInput(move_comp, &fake_dir, 1.0f, true);
            g_suppress_move_comp = nullptr;
            Vec3 after_sup_foot = UeToCanon(g_ue4.GetFootLocation(pawn));
            float drift = (after_sup_foot - g_suite.origin_foot).Len();
            SuiteLog((g_suppressed_count == before_sup + 1) && drift < 0.02f,
                     "E09 Smooth-locomotion Hook_AddTraversalInput suppression: intercepted=%d drift=%.3fm",
                     g_suppressed_count - before_sup, drift);

            // E11: L3 double-click 3-mode cycle test (using local InputGate copy so user's g_mode stays Normal!)
            InputGate tg;
            TeleportMode tm = TeleportMode::Normal;
            tg.ProcessModeButton(true, 10.0, tm); tg.ProcessModeButton(false, 10.1, tm);
            bool c1 = tg.ProcessModeButton(true, 10.2, tm) && tm == TeleportMode::Free;
            tg.ProcessModeButton(false, 10.3, tm);
            tg.ProcessModeButton(true, 11.0, tm); tg.ProcessModeButton(false, 11.1, tm);
            bool c2 = tg.ProcessModeButton(true, 11.2, tm) && tm == TeleportMode::Smooth;
            tg.ProcessModeButton(false, 11.3, tm);
            tg.ProcessModeButton(true, 12.0, tm); tg.ProcessModeButton(false, 12.1, tm);
            bool c3 = tg.ProcessModeButton(true, 12.2, tm) && tm == TeleportMode::Normal;
            SuiteLog(c1 && c2 && c3, "E11 L3 double-click mode cycle Normal->Free->Smooth->Normal");

            // Observe snap turn without corrupting the player's selected angle.

            // Launch E04: Live flat-ground teleport!
            if (g_suite.flat_target.valid) {
                if (!ExecuteWrathTeleport(pc, pawn, move_comp, mount_char, aim_hand, g_suite.flat_target, now))
                    SuiteLog(false, "E04 outbound teleport rejected");
            }
            g_suite.stage = 2;
            g_suite.next_at = now + 0.25; // Let ~18 real UE4 physics/render frames run!
        } else if (g_suite.stage == 2) {
            // Verify E10 SnapTurn remains active.
            uint8_t se = *(reinterpret_cast<uint8_t*>(pc) + kOff_PC_SnapTurnEnabled);
            float sa = *reinterpret_cast<float*>(reinterpret_cast<uint8_t*>(pc) + kOff_PC_SnapTurnAngle);
            SuiteLog(se == 1 && sa >= 15.0f && sa <= 90.0f,
                     "E10 SnapTurnEnabled=%u Angle=%.1fdeg",
                     static_cast<unsigned>(se), sa);

            // Verify E04 Flat-ground live teleport + Yaw preservation after 18 frames!
            Vec3 cur_foot = UeToCanon(g_ue4.GetFootLocation(pawn));
            float cur_yaw = GetActorYaw(pawn);
            float dyaw = std::fabs(cur_yaw - g_suite.origin_yaw);
            if (dyaw > 180.0f) dyaw = 360.0f - dyaw;
            float moved = (cur_foot - g_suite.origin_foot).Len();
            float err_t = g_suite.flat_target.valid ? (cur_foot - g_suite.flat_target.point).Len() : 99.0f;
            SuiteLog(g_suite.flat_target.valid && moved > 0.50f && err_t < 0.35f && dyaw < 2.0f,
                     "E04 Live flat-ground teleport (18 frames): moved=%.2fm errTarget=%.2fm yawDrift=%.2fdeg",
                     moved, err_t, dyaw);

            // Launch E05: Live elevated/staircase one-shot teleport!
            if (g_suite.stair_target.valid) {
                if (!ExecuteWrathTeleport(pc, pawn, move_comp, mount_char, aim_hand, g_suite.stair_target, now))
                    SuiteLog(false, "E05 stair teleport rejected");
            }
            g_suite.stage = 3;
            g_suite.next_at = now + 0.25;
        } else if (g_suite.stage == 3) {
            // Verify E05 elevated/staircase landing!
            if (g_suite.stair_target.valid) {
                Vec3 cur_foot = UeToCanon(g_ue4.GetFootLocation(pawn));
                float rise = cur_foot.y - g_suite.origin_foot.y;
                float err_s = (cur_foot - g_suite.stair_target.point).Len();
                SuiteLog(rise >= 0.55f && err_s < 0.45f,
                         "E05 Live 1-shot staircase/elevated teleport (18 frames): rise=+%.2fm errTarget=%.2fm [%s]",
                         rise, err_s, g_suite.stair_target.reason);
            } else {
                ++g_suite.skip_cnt;
                WriteTestResult("[SKIPPED] E05 no elevated target in view\n");
            }

            // Changing a mode byte cannot recreate a tether, mount or climb.
            // Check dispatch without forcing the player into a fake traversal.
            SuiteLog(ResolveRoute(MM_Climb, true, false, false) == Route::Climb &&
                     ResolveRoute(MM_Spline, false, false, false) == Route::Spline &&
                     ResolveRoute(MM_Quicksand, false, false, false) == Route::Hazard,
                     "E06 policy only: climb, spline and hazard");
            SuiteLog(ResolveRoute(MM_Flight, false, false, false) == Route::Flight &&
                     ResolveRoute(MM_Flight, false, true, true) == Route::Mount &&
                     ResolveRoute(MM_Mount, false, true, false) == Route::Blocked,
                     "E07 policy only: flight, mounted flight and missing mount");
            LandingResult back{};
            back.valid = true;
            back.point = g_suite.origin_foot;
            back.reason = "return to origin";
            if (!ExecuteWrathTeleport(pc, pawn, move_comp, mount_char, aim_hand, back, now))
                SuiteLog(false, "Return to origin rejected");
            g_suite.stage = 4;
            g_suite.next_at = now + 0.15;
        } else if (g_suite.stage == 4) {
            Vec3 ret_foot = UeToCanon(g_ue4.GetFootLocation(pawn));
            float ret_err = (ret_foot - g_suite.origin_foot).Len();
            uint8_t final_mm = GetMoveMode(move_comp);
            SuiteLog(ret_err < 0.35f && final_mm == g_suite.saved_mm,
                     "RESTORE exact origin foot (err=%.2fm) & original moveMode=%u", ret_err, static_cast<unsigned>(final_mm));

            // Start 2.5s sleek stereo drawtest for visual screencap confirmation!
            g_suite.drawtest_until = now + 2.5;
            g_suite.drew = false;
            g_suite.stage = 5;
        }
    }

    // Poll app-owned inbox file at 4 Hz (zero FUSE EACCES!)
    if (g_suite.stage || g_suite.drawtest_until > 0.0 || now - g_suite.last_poll_sec < 0.25) return;
    g_suite.last_poll_sec = now;

    struct stat st{};
    if (stat(kInboxPath, &st) != 0 || st.st_size <= 0) return;

    char cmd[64]{};
    FILE* cf = std::fopen(kInboxPath, "r");
    if (cf) {
        std::fgets(cmd, sizeof(cmd), cf);
        std::fclose(cf);
    }
    // Truncate in-place (keeps app UID ownership forever!)
    if (FILE* tf = std::fopen(kInboxPath, "w")) {
        std::fclose(tf);
    }
    for (char* p = cmd; *p; ++p) {
        if (*p == '\r' || *p == '\n' || *p == ' ') { *p = '\0'; break; }
    }
    if (cmd[0] == '\0') return;

    LOGI("Executing live test command: '%s'", cmd);
    WriteTestResult("", false);
    if (std::strncmp(cmd, "roundtrip-", 10) == 0) {
        g_suite.trip.Start(cmd, ready, comfort::TestClock(), WriteTestResult);
        return;
    }
    g_suite.trip.Interrupt(WriteTestResult);

    if (std::strcmp(cmd, "edgesuite") == 0 || std::strcmp(cmd, "all") == 0) {
        if (!allowed || mount_char || GetMoveMode(move_comp) != MM_Navmesh || !g_cfg.force_snap_turn) {
            WriteTestResult("[SKIPPED] need active on-foot gameplay with snap turn enabled\n");
            return;
        }
        g_suite.pass_cnt = 0;
        g_suite.fail_cnt = 0;
        g_suite.skip_cnt = 0;
        g_suite.stage = 1;
        g_suite.next_at = now;
    } else if (std::strcmp(cmd, "status") == 0) {
        uint8_t snap_en = *(reinterpret_cast<uint8_t*>(pc) + kOff_PC_SnapTurnEnabled);
        float snap_ang = *reinterpret_cast<float*>(reinterpret_cast<uint8_t*>(pc) + kOff_PC_SnapTurnAngle);
        uint8_t mm = GetMoveMode(move_comp);
        Vec3 foot_m = valid_player ? UeToCanon(g_ue4.GetFootLocation(pawn)) : Vec3{};
        char buf[384];
        std::snprintf(buf, sizeof(buf),
            "[STATUS] validPlayer=%d moveMode=%u mortal=%d dead=%d inter=%d mounted=%d mountReady=%d menu=%d blocked=%d canMove=%d allowed=%d snap=%u(%.0fdeg) foot=(%.2f,%.2f,%.2f) rt=%lld\n",
            valid_player ? 1 : 0, static_cast<unsigned>(mm),
            valid_player ? (g_ue4.IsMortalScaleCharacter(pawn) ? 1 : 0) : 0,
            valid_player ? (g_ue4.IsDead(pawn) ? 1 : 0) : 0,
            valid_player ? (g_ue4.IsInteracting(pawn) ? 1 : 0) : 0,
            move_comp ? (g_ue4.IsMounted(move_comp) ? 1 : 0) : 0, mount_char ? 1 : 0,
            menu_open ? 1 : 0, input_blocked ? 1 : 0, g_ue4.PC_CanMove(pc) ? 1 : 0, allowed ? 1 : 0,
            static_cast<unsigned>(snap_en), snap_ang, foot_m.x, foot_m.y, foot_m.z,
            g_suite.trip.Issue(ready && foot_m.IsFinite(), comfort::TestClock()));
        LOGI("%s", buf);
        WriteTestResult(buf);
    } else if (std::strcmp(cmd, "drawtest") == 0) {
        g_suite.drew = false;
        g_suite.drawtest_until = now + 2.5;
        WriteTestResult("[DRAWTEST] started 2.5s sleek stereo draw...\n");
    }
}

static void Hook_HandleInput(void* pc, FSanInputUpdateParams* params) {
    static bool reported = false;
    if (!reported) {
        reported = true;
        LOGI("Input callback entered: pc=%d input=%d", !!pc, params && params->InputComp);
    }
    if (!pc || !params || !params->InputComp || !g_orig_HandleInput) {
        g_suite.trip.Interrupt(WriteTestResult);
        g_gate.Reset();
        if (g_orig_HandleInput) g_orig_HandleInput(pc, params);
        return;
    }

    double now = NowSeconds();
    if (g_haptic_active && now >= g_haptic_stop_at) {
        g_ue4.SetHapticsByValue(pc, 0.0f, 0.0f, g_haptic_hand);
        g_haptic_active = false;
    }

    // Enforce instant Snap Turn every frame!
    if (g_cfg.force_snap_turn) {
        uint8_t* snap_en = reinterpret_cast<uint8_t*>(pc) + kOff_PC_SnapTurnEnabled;
        if (*snap_en == 0) *snap_en = 1;
        float* snap_ang = reinterpret_cast<float*>(reinterpret_cast<uint8_t*>(pc) + kOff_PC_SnapTurnAngle);
        if (!std::isfinite(*snap_ang) || *snap_ang < 15.0f || *snap_ang > 90.0f) *snap_ang = g_cfg.snap_turn_angle;
    }

    void* pawn = *reinterpret_cast<void**>(reinterpret_cast<uint8_t*>(pc) + kOff_PC_Pawn);
    bool valid_player = IsAWPlayerCharacter(pawn);
    void* world = valid_player ? g_ue4.Actor_GetWorld(pawn) : nullptr;
    if (world && !g_ue4.World_HasBegunPlay(world)) world = nullptr;
    void* move_comp = valid_player ? GetAWMoveComp(pawn) : nullptr;

    uint8_t dom_hand = g_ue4.GetDominantHand(pc);
    uint8_t aim_hand = (dom_hand == 0) ? 1 : 0;
    uint8_t axis_x   = (dom_hand == 0) ? 3 : 1;
    uint8_t axis_y   = (dom_hand == 0) ? 4 : 2;
    uint8_t btn_l3   = (dom_hand == 0) ? 6 : 5;

    bool menu_open     = (g_ue4.GetActiveUIMenuManager(pc) != nullptr);
    bool input_blocked = g_ue4.IsInputBlocked(params);
    bool mortal_scale  = valid_player ? g_ue4.IsMortalScaleCharacter(pawn) : false;
    bool dead          = valid_player ? g_ue4.IsDead(pawn) : true;
    bool interacting   = valid_player ? g_ue4.IsInteracting(pawn) : false;
    uint8_t mm         = GetMoveMode(move_comp);

    bool climbing  = (mm == MM_Climb) || (move_comp && g_ue4.IsClimbing(move_comp));
    bool mounted = move_comp && g_ue4.IsMounted(move_comp);
    void* mount_mc = nullptr;
    void* mount_char = mounted ? ResolveMountChar(move_comp, pawn, mount_mc) : nullptr;
    Route route = ResolveRoute(mm, climbing, mounted, mount_char != nullptr);
    const bool gameplay = world && move_comp && CanAim(route, g_ue4.PC_CanMove(pc),
        mortal_scale, dead, interacting, menu_open, input_blocked);

    float stick_x = g_ue4.GetAxisValue(params->InputComp, axis_x);
    float stick_y = g_ue4.GetAxisValue(params->InputComp, axis_y);
    bool l3_click = g_ue4.IsPressed(params->InputComp, btn_l3);

    // Reset before sampling, never from Draw(): creating the first arc used to
    // cancel the very gesture that requested it. Discard stale UWorld pointers.
    if (world != g_input_world || pawn != g_input_pawn || aim_hand != g_aim_hand ||
        mount_char != g_input_mount || move_comp != g_input_move_comp || route != g_input_route) {
        g_gate.Reset();
        if (world != g_input_world) g_vis = {};
        else g_vis.Hide();
        if (g_suite.stage || g_suite.drawtest_until > 0.0)
            WriteTestResult("[ABORTED] world, character, movement, mount or hand changed\n");
        g_suite.trip.Interrupt(WriteTestResult);
        g_suite = {};
        if (world && world != g_input_world) RunWrathSelfTest(pc, world, pawn, move_comp);
        g_input_world = world;
        g_input_pawn = pawn;
        g_input_mount = mount_char;
        g_input_move_comp = move_comp;
        g_input_route = route;
        g_aim_hand = aim_hand;
    }

    if (g_gate.ProcessModeButton(l3_click, now, g_mode, gameplay)) {
        g_vis.Hide();
        float amp = (g_mode == TeleportMode::Normal) ? 0.30f : (g_mode == TeleportMode::Free ? 0.60f : 0.90f);
        PulseHaptic(pc, aim_hand, amp, 0.12, now);
        LOGI("Wrath2 mode switched -> %d (0=Normal, 1=Free, 2=Smooth)", static_cast<int>(g_mode));
    }
    const bool allowed = gameplay && g_mode != TeleportMode::Smooth;
    const bool is_free = g_mode == TeleportMode::Free;
    const bool mount_transition = (mm == MM_Mount || mounted) && !mount_char &&
        world && mortal_scale && !dead && !interacting && !menu_open && !input_blocked && !IsModeBlocked(mm);
    const bool suppress = g_gate.SuppressWalking(g_mode, gameplay || mount_transition, stick_x, stick_y);

    StepEdgeSuite(pc, world, pawn, move_comp, mount_char, aim_hand,
                  valid_player, menu_open, input_blocked, allowed, now,
                  !l3_click && stick_x * stick_x + stick_y * stick_y <= 0.04f);

    StickAction act = g_gate.Step(stick_x, stick_y, now, allowed);
    if (act == StickAction::Begin || act == StickAction::Aim) {
        if (EvaluateWrathAim(world, pawn, mount_char, aim_hand, is_free, climbing, g_last_landing)) {
            g_vis.Draw(world, g_last_landing, is_free);
        } else {
            g_gate.Reset();
            g_vis.Hide();
        }
    } else if (act == StickAction::Release) {
        LandingResult checked{};
        if (g_vis.visible && EvaluateWrathAim(world, pawn, mount_char, aim_hand, is_free, climbing, checked) &&
            checked.MatchesPreview(g_last_landing)) {
            ExecuteWrathTeleport(pc, pawn, move_comp, mount_char, aim_hand, checked, now);
        }
        g_vis.Hide();
    } else if (act == StickAction::Cancel || (!allowed && g_suite.drawtest_until <= 0.0)) {
        g_vis.Hide();
    }

    g_suppress_move_comp = suppress ? move_comp : nullptr;
    g_suppress_mount_move_comp = (suppress && mount_mc && mount_mc != move_comp) ? mount_mc : nullptr;
    g_orig_HandleInput(pc, params);
    g_suppress_move_comp = nullptr;
    g_suppress_mount_move_comp = nullptr;
}

} // namespace

extern "C" __attribute__((visibility("default"))) void ComfortWrath2_Init() {
    if (FILE* f = std::fopen(kLogPath, "w")) {
        std::fprintf(f, "=== ComfortTeleport Asgard's Wrath 2 v1.3 ===\n");
        std::fclose(f);
    }
    // Pre-create app-owned empty inbox file so ADB can write commands with zero Android 14 FUSE EACCES!
    if (FILE* f = std::fopen(kInboxPath, "w")) {
        std::fclose(f);
    }
    LOGI("ComfortTeleport Asgard's Wrath 2 1.3 (sleek 0.9cm beam + furniture filter + all 15 EMoveMode + Quicksand + 12-case live suite) starting...");
    g_cfg.LoadIni("/sdcard/Android/data/com.Sanzaru.Wrath2/files/comfort_teleport.ini");
    g_mode = g_cfg.initial_mode;
    g_solver.max_range = g_cfg.max_range_m;
    g_solver.max_rise = g_cfg.max_rise_m;
    g_solver.max_drop = g_cfg.max_drop_m;
    LOGI("Config: range=%.1fm rise=%.1fm drop=%.1fm snapTurn=%d",
         g_solver.max_range, g_solver.max_rise, g_solver.max_drop, g_cfg.force_snap_turn ? 1 : 0);

    void* ue4 = nullptr;
    for (int i = 0; i < 300; ++i) {
        ue4 = dlopen("libUE4.so", RTLD_NOLOAD);
        if (ue4) break;
        usleep(100000);
    }
    if (!ue4 || !g_ue4.Load(ue4)) {
        LOGE("Failed to initialize Wrath2 UE4 symbols (ue4=%p)", ue4);
        return;
    }

    // Never enable teleport if the same stick would still drive native walking.
    bool h2 = comfort::Arm64Hook::Install(g_ue4.pAddTraversalInput, (void*)&Hook_AddTraversalInput, (void**)&g_orig_AddTraversalInput);
    bool h1 = h2 && comfort::Arm64Hook::Install(g_ue4.pHandleInput, (void*)&Hook_HandleInput, (void**)&g_orig_HandleInput);
    LOGI("Wrath2 hooks installed: HandleInput=%d (%p) AddTraversalInput=%d (%p)",
         h1, g_ue4.pHandleInput, h2, g_ue4.pAddTraversalInput);
}
