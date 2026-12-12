// Run the production locomotion functions against a simulated Unity API.
// No interaction with the installed application, its files or the headset UI.
#define COMFORT_TEST
#include "../games/batman-arkham-shadow/src/mod_main.cpp"
#include <string>
#include <limits>

namespace {
struct Object {
    void* header[2]{};
    void* cached = this;
} pawn, movement, standard, root, dest, teleporter, rig;
static_assert(offsetof(Object,cached) == 0x10);
std::string calls;
int passed, failed;
#define CHECK(cond, label) do { if (cond) ++passed; else { ++failed; std::printf("FAIL %d %s\n", __LINE__, label); } } while (0)
#include "roundtrip_inbox.h"
void* failMethod;
Vec3 target;
Vec3 feet;
Object head;
LandingResult landing{true, {3, 5, 7}, "fixture"};

void Bind() {
    g_vis.created = true;
    g_vis.h_root = 1; g_vis.h_dest_tr = 2; g_vis.h_teleporter = 3;
    g_il2cpp.gchandle_get_target = [](uint32_t id) -> void* {
        return id == 1 ? &root : id == 2 ? &dest : &teleporter;
    };
    g_il2cpp.method_get_name = [](void*) { return "fixture"; };
    g_refs.icall_Transform_set_position = [](void* tr, const Vec3* v) {
        calls += tr == &dest ? 'P' : '?'; target = *v;
    };
    // Use the addresses of the fields as distinct method tokens.
    g_refs.mGamePawn_get_StandardMovement = &g_refs.mGamePawn_get_StandardMovement;
    g_refs.mGamePawn_StartMovement = &g_refs.mGamePawn_StartMovement;
    g_refs.mClimbMovement_EndHold = &g_refs.mClimbMovement_EndHold;
    g_refs.mTeleportPlayerPawn_Teleport3 = &g_refs.mTeleportPlayerPawn_Teleport3;
    g_refs.mGamePawn_get_CharacterRig = &g_refs.mGamePawn_get_CharacterRig;
    g_refs.mCharacterRig_set_Velocity = &g_refs.mCharacterRig_set_Velocity;
    g_refs.mPlayerPawn_SnapTrackers = &g_refs.mPlayerPawn_SnapTrackers;
    g_refs.mPlayerPawn_HapticRumble = &g_refs.mPlayerPawn_HapticRumble;
    g_refs.mPlayerPawn_get_PlayerHead = &g_refs.mPlayerPawn_get_PlayerHead;
    g_refs.mGamePawn_get_GroundPos = &g_refs.mGamePawn_get_GroundPos;
    g_il2cpp.runtime_invoke = [](void* method, void* obj, void** args, void** exc) -> void* {
        if (method == failMethod) { *exc = &pawn; calls += '!'; return nullptr; }
        if (method == g_refs.mGamePawn_get_StandardMovement) return &standard;
        if (method == g_refs.mGamePawn_get_CharacterRig) return &rig;
        if (method == g_refs.mPlayerPawn_get_PlayerHead) return &head;
        if (method == g_refs.mGamePawn_get_GroundPos) return &feet;
        if (method == g_refs.mClimbMovement_EndHold && obj == &movement)
            calls += *static_cast<int32_t*>(args[0]) == 0 ? 'L' : 'R';
        else if (method == g_refs.mGamePawn_StartMovement)
            calls += obj == &pawn && args[0] == &standard && *static_cast<bool*>(args[1]) ? 'S' : '?';
        else if (method == g_refs.mTeleportPlayerPawn_Teleport3) {
            feet = {target.x, 0, target.z};
            calls += obj == &teleporter && args[0] == &pawn && args[1] == &dest &&
                     !*static_cast<bool*>(args[2]) ? 'T' : '?';
        }
        else if (method == g_refs.mCharacterRig_set_Velocity)
            calls += obj == &rig && static_cast<Vec3*>(args[0])->SqrLen() == 0 ? 'V' : '?';
        else if (method == g_refs.mPlayerPawn_SnapTrackers) calls += 'A';
        else if (method == g_refs.mPlayerPawn_HapticRumble) calls += 'H';
        else calls += '?';
        return nullptr;
    };
}

bool Release(const char* name) {
    calls.clear();
    Route route = ResolveRoute(name);
    if (!CanAim(route, 1.0f, false, false, true, true)) return false;
    return ExecuteBatmanTeleport(&pawn, &movement, route == Route::Climb, NeedsStandard(route), landing);
}
} // namespace

int main() {
    Bind();
    const char* names[] = {
        "StandardMovement","SprintMovement","IdleMovement","InertialMovement","ClimbMovement",
        "TightRopeMovement","MantleMovement","WallRunMovement","VerticalWallRunMovement",
        "PerchMovement","SlideMovement","JumpMovement","FallMovement","GlideMovement"
    };
    for (size_t i = 0; i < sizeof(names) / sizeof(names[0]); ++i) {
        bool ok = Release(names[i]);
        std::printf("%s calls=%s\n", names[i], calls.c_str());
        CHECK(ok && calls == (i < 4 ? "PTVAH" : i == 4 ? "LRSPTVAH" : "SPTVAH"),
              "reset mode, preserve facing, zero velocity, realign trackers, rumble last");
        CHECK(std::fabs(target.y-5.02f) < 0.0001f && target.x == 3 && target.z == 7, "2 cm lift");
        Route route = ResolveRoute(names[i]);
        CHECK(!CanAim(route, 0, false, false, true, true) && !CanAim(route, 1, true, false, true, true) &&
              !CanAim(route, 1, false, true, true, true), "pause, defeat and movement-change lock");
    }
    const char* blocked[] = {nullptr, "MenuPawnMovement", "GlideRedirectMovement", "GlideKickMovement",
        "GrappleMovement","InvertedPerchMovement","CinematicMovement","CinematicSyncedMovement",
        "CinematicObserverMovement","SeatedMovement","DefeatedMovement","EnterDefeatedMovement",
        "ComboMovement","SpecialComboMovement","DodgeMovement","UnknownMovement"};
    for (auto name : blocked) CHECK(!Release(name) && calls.empty(), "scripted and unknown states untouched");
    CHECK(!CanAim(Route::Glide, 1, false, false, false, true), "missing glide exit");
    CHECK(!CanAim(Route::Climb, 1, false, false, true, false), "missing release method");
    standard.cached = nullptr;
    CHECK(!Release("ClimbMovement") && calls.empty(), "missing reset target keeps both grips");
    standard.cached = &standard;
    dest.cached = nullptr;
    CHECK(!Release("GlideMovement") && calls.empty(), "lost marker cannot end glide");
    dest.cached = &dest;
    failMethod = g_refs.mGamePawn_StartMovement;
    CHECK(!Release("GlideMovement") && calls == "!", "failed glide exit cannot teleport");
    failMethod = g_refs.mTeleportPlayerPawn_Teleport3;
    CHECK(!Release("StandardMovement") && calls == "P!", "failed teleport has no success rumble");
    failMethod = nullptr;
    landing.point.y = std::numeric_limits<float>::infinity();
    CHECK(!Release("ClimbMovement") && calls.empty(), "invalid target cannot detach hands");
    feet = {};
    g_selftest_pawn = &pawn;
    g_refs.kTransform = &head;
    g_il2cpp.object_get_class = [](void* obj) { return obj; };
    g_il2cpp.class_get_name = [](void*) { return "FixturePawn"; };
    g_il2cpp.object_unbox = [](void* obj) { return obj; };
    g_refs.icall_Transform_get_position = [](void*, Vec3* pos) { *pos = feet + Vec3{0, 1.6f, 0}; };
    g_refs.icall_get_defaultPhysicsScene = [](int32_t* scene) { *scene = 1; };
    g_refs.icall_RaycastTest = [](const int32_t*, const UnityRay*, float, int32_t, int32_t) { return false; };
    g_refs.icall_Raycast = [](const int32_t*, const UnityRay* r, float max, UnityRaycastHit* h, int32_t, int32_t) {
        if (r->direction.y >= 0) return false;
        h->distance = -r->origin.y / r->direction.y;
        if (h->distance < 0 || h->distance > max) return false;
        h->normal = {0, 1, 0};
        h->point = r->origin + r->direction * h->distance;
        return true;
    };
    CheckInbox(kCmdPath, kResPath, [](double now, bool idle) {
        ProcessBatmanTestCommands(&pawn, &movement, "StandardMovement", false, false, true, now, idle);
    }, calls, "PTVA");
    std::printf("BATMAN MOVEMENT: %d passed, %d failed (simulated engine)\n", passed, failed);
    return failed ? 1 : 0;
}
