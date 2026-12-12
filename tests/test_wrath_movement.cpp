// Android ARM64 fixture. Exercise the mod's actual dispatch with local stand-ins
// for Unreal objects. No installed package, world, input or save access.
#define COMFORT_TEST
#include "../games/asgards-wrath-2/src/mod_main.cpp"
#include <limits>
#include <string>

namespace {
struct Actor {
    uint8_t gap[kOff_Actor_RootComp]{};
    void* root = this;
    uint8_t padding[kOff_Player_CameraComp - kOff_Actor_RootComp - sizeof(void*)]{};
    void* camera = this;
} player, mount, replacement;
static_assert(offsetof(Actor, camera) == kOff_Player_CameraComp);
struct Movement {
    uint8_t gap[kOff_Move_OwnerChar]{};
    void* actor = nullptr;
    uint8_t padding[kOff_Move_MoveMode - kOff_Move_OwnerChar - sizeof(void*)]{};
    uint8_t mode = MM_Navmesh;
} movement, saddle;
static_assert(offsetof(Actor, root) == kOff_Actor_RootComp);
static_assert(offsetof(Movement, actor) == kOff_Move_OwnerChar);
static_assert(offsetof(Movement, mode) == kOff_Move_MoveMode);
int passed, failed;
#define CHECK(cond, label) do { if (cond) ++passed; else { ++failed; std::printf("FAIL %d %s\n", __LINE__, label); } } while (0)
#include "roundtrip_inbox.h"
bool mounted, rejectMode, rejectMove;
float heading = 143.0f;
Movement* currentSaddle;
void* moved;
std::string calls;
FAW_CharacterTeleportParams last;
LandingResult destination{true, {3.0f, 4.0f, -5.0f}, "fixture"};
int controller;

void Reset(uint8_t mode, bool ride = false) {
    movement.mode = mode;
    mounted = ride;
    saddle.actor = &mount;
    currentSaddle = ride ? &saddle : nullptr;
    moved = nullptr;
    rejectMode = rejectMove = false;
    heading = 143.0f;
    calls.clear();
    g_input_route = ResolveRoute(mode, mode == MM_Climb, ride, ride);
}
bool Release(void* target = nullptr) {
    return ExecuteWrathTeleport(&controller, &player, &movement, target, 1, destination, 1.0);
}
void Bind() {
    g_ue4.IsMounted = [](const void*) { return mounted; };
    g_ue4.IsClimbing = [](const void*) { return movement.mode == MM_Climb; };
    g_ue4.GetMountMoveCompIfMounted = [](void*) -> void* { return currentSaddle; };
    g_ue4.GetComponentRotation = [](const void*) { return FRotator{0, heading, 0}; };
    g_ue4.SetMoveMode = [](void* mc, uint8_t mode) {
        calls += 'N';
        if (!rejectMode) static_cast<Movement*>(mc)->mode = mode;
    };
    g_ue4.ClimbEnd = [](void* pawn) { calls += pawn == &player ? 'C' : '?'; };
    g_ue4.StopTraversal = [](void* mc, bool land) { calls += mc == &movement && land ? 'S' : '?'; };
    g_ue4.ExitHazard = [](void* mc) { calls += mc == &movement ? 'Q' : '?'; };
    g_ue4.ClearGrapple = [](void* mc) { calls += mc == &movement ? 'F' : '?'; };
    g_ue4.TeleportToGroundLocation = [](void* actor, const FAW_CharacterTeleportParams& params) {
        calls += 'T';
        moved = actor;
        last = params;
        return !rejectMove;
    };
    g_ue4.SetHapticsByValue = [](void* pc, float, float, uint8_t hand) {
        calls += pc == &controller && hand == 1 ? 'H' : '?';
    };
}
} // namespace

int main() {
    Bind();
    const char* expected[15] = {
        "TH","TH","SNTH","CNTH","NTH","TH","QNTH","","FNTH","NTH","NTH","","NTH","",""
    };
    for (uint8_t mode = 0; mode < 15; ++mode) {
        const bool ride = mode == MM_Mount;
        Reset(mode, ride);
        const bool allowed = expected[mode][0] != '\0';
        const bool result = Release(ride ? &mount : nullptr);
        std::printf("mode=%u calls=%s\n", unsigned(mode), calls.empty() ? "blocked" : calls.c_str());
        CHECK(result == allowed && calls == expected[mode], "mode dispatch and action order");
        CHECK(moved == (allowed ? (ride ? &mount : &player) : nullptr), "target actor");
        CHECK(CanAim(g_input_route, true, true, false, false, false, false) == allowed, "eligibility");
        CHECK(!CanAim(g_input_route, true, true, false, false, true, false) &&
              !CanAim(g_input_route, true, true, false, false, false, true) &&
              !CanAim(g_input_route, true, true, true, false, false, false) &&
              !CanAim(g_input_route, true, true, false, true, false, false) &&
              !CanAim(g_input_route, true, false, false, false, false, false), "menu, input, death, interaction, god");
        if (allowed) {
            CHECK(last.DestRotation.Yaw == heading && last.DestLocation.X == 300 &&
                  last.DestLocation.Y == -500 && std::fabs(last.DestLocation.Z-402) < 0.01f,
                  "preserve yaw, Y-up meters to Z-up centimeters, 2 cm lift");
            CHECK(!last.bIsATest && !last.bWithPreTeleportVFX && !last.bWithPostTeleportVFX &&
                  last.bNoCheck == !ride, "check mount collision, no transition VFX");
        }
    }
    bool unknownBlocked = true;
    for (int m = 15; m < 256; ++m)
        unknownBlocked &= ResolveRoute(uint8_t(m), false, true, true) == Route::Blocked;
    CHECK(unknownBlocked, "unrecognized modes always blocked");
    CHECK(!CanAim(Route::Ground, false, true, false, false, false, false), "native walk lock");
    CHECK(CanAim(Route::Flight, false, true, false, false, false, false), "active aerial travel");
    CHECK(AimRange(15, true) == 20 && AimRange(25, true) == 25 && AimRange(15, false) == 15, "mount range");
    Reset(MM_Flight, true);
    CHECK(Release(&mount) && moved == &mount && calls == "TH" && !last.bNoCheck, "flying mount keeps rider attached");
    Reset(MM_Mount, true); currentSaddle = nullptr;
    CHECK(!Release() && calls.empty(), "missing mount cannot teleport rider");
    Reset(MM_Mount, true); saddle.actor = &player;
    CHECK(!Release(&player) && calls.empty(), "rider is not a mount");
    Reset(MM_Mount, true); saddle.actor = &replacement;
    CHECK(!Release(&mount) && calls.empty(), "mount changed on release");
    Reset(MM_Mount);
    CHECK(!Release() && calls.empty(), "mount mode before mount pointer");
    Reset(MM_Flight, true); mounted = false;
    CHECK(!Release(&mount) && calls.empty(), "dismount during flight");
    Reset(MM_Flight); movement.mode = MM_Navmesh;
    CHECK(!Release() && calls.empty(), "old airborne target after landing");
    Reset(MM_Climb); player.root = nullptr;
    CHECK(!Release() && calls.empty(), "missing root keeps climb grips intact");
    player.root = &player;
    Reset(MM_Climb); heading = std::numeric_limits<float>::quiet_NaN();
    CHECK(!Release() && calls.empty(), "invalid yaw cannot end climb");
    Reset(MM_Flight); destination.valid = false;
    CHECK(!Release() && calls.empty(), "invalid destination cannot clear tether");
    destination.valid = true;
    Reset(MM_Hover); rejectMode = true;
    CHECK(!Release() && calls == "N", "rejected exit does not move or rumble");
    Reset(MM_Mount, true); rejectMove = true;
    CHECK(!Release(&mount) && calls == "T", "rejected ride has no success pulse");
    g_suppress_move_comp = &movement;
    g_suppress_mount_move_comp = &saddle;
    g_orig_AddTraversalInput = [](void*, const FVector* v, float scale, bool force) {
        calls += (v->X == 0 && v->Y == 0 && v->Z == 0 && !scale && !force) ? '0' : '1';
    };
    calls.clear();
    FVector forward{1,0,0};
    Hook_AddTraversalInput(&movement, &forward, 1, true);
    Hook_AddTraversalInput(&saddle, &forward, 1, true);
    Hook_AddTraversalInput(&replacement, &forward, 1, true);
    CHECK(calls == "001", "suppress walking for player and mount only");
    Reset(MM_Navmesh);
    heading = 15;
    last = {};
    g_ue4.PC_CanMove = [](const void*) { return true; };
    g_ue4.IsDead = g_ue4.IsInteracting = [](const void*) { return false; };
    g_ue4.IsMortalScaleCharacter = [](const void*) { return true; };
    g_ue4.GetFootLocation = [](const void*) { return FVector{last.DestLocation.X, last.DestLocation.Y, 0}; };
    g_ue4.GetComponentLocation = [](const void*) { return FVector{0, 0, 160}; };
    g_ue4.InitCollisionQueryParams = [](void*, FName, const TStatId&, bool, const void*) {};
    g_ue4.LineTraceSingleByChannel = [](const void*, void* hit, const FVector& a, const FVector& b,
                                        uint8_t, const void*, const void*) {
        if (b.Z > 0 || a.Z <= 0) return false;
        float t = a.Z / (a.Z - b.Z);
        FVector p{a.X + (b.X-a.X)*t, a.Y + (b.Y-a.Y)*t, 0}, n{0, 0, 1};
        auto* buf = static_cast<uint8_t*>(hit);
        std::memcpy(buf + 0x18, &p, sizeof(p));
        std::memcpy(buf + 0x30, &n, sizeof(n));
        return true;
    };
    CheckInbox(kInboxPath, kResPath, [](double now, bool idle) {
        alignas(16) uint8_t pc[kOff_PC_SnapTurnAngle + sizeof(float)]{};
        StepEdgeSuite(pc, &controller, &player, &movement, nullptr, 1, true, false, false, true, now, idle);
    }, calls, "T");
    std::printf("WRATH2 MOVEMENT: %d passed, %d failed (simulated engine)\n", passed, failed);
    return failed ? 1 : 0;
}
