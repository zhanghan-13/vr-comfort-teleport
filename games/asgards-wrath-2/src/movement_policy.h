#pragma once

#include <cstdint>

namespace comfort::wrath2 {

enum EMoveMode : uint8_t {
    MM_Physics        = 0,
    MM_Navmesh        = 1,
    MM_Spline         = 2,  // WallRun / rope / zipline
    MM_Climb          = 3,  // Ladders / sandstone walls / vines
    MM_Air            = 4,  // Jump / fall
    MM_Mount          = 5,  // Riding Subira panther / mount
    MM_Quicksand      = 6,  // Desert quicksand hazard
    MM_AnimRootMotion = 7,  // Scripted combat finisher / boss grab (BLOCK)
    MM_Flight         = 8,  // Whip grapple / swing / flight
    MM_Hover          = 9,
    MM_BallisticJump  = 10, // Jump pad / bounce jump
    MM_None           = 11, // Movement disabled (tutorial/cutscene lock -> BLOCK)
    MM_HillSlide      = 12, // Sand dune sliding
    MM_SpectralGod    = 13, // Spectral god mode (BLOCK)
    MM_Custom         = 14, // Custom scripted movement (BLOCK)
};

enum class Route { Blocked, Ground, Climb, Spline, Hazard, Flight, Air, Mount };

inline bool IsModeBlocked(uint8_t mode) {
    return mode == MM_AnimRootMotion || mode == MM_None || mode >= MM_SpectralGod;
}

// The rider's movement mode and the mount actor can become available on
// different frames. Never fall back to teleporting just the rider.
inline Route ResolveRoute(uint8_t mode, bool climbing, bool mounted, bool mountReady) {
    if (IsModeBlocked(mode)) return Route::Blocked;
    if (mounted || mountReady || mode == MM_Mount)
        return mounted && mountReady && !climbing ? Route::Mount : Route::Blocked;
    if (climbing || mode == MM_Climb) return Route::Climb;
    switch (mode) {
        case MM_Spline: return Route::Spline;
        case MM_Quicksand: return Route::Hazard;
        case MM_Flight: return Route::Flight;
        case MM_Air: case MM_Hover: case MM_BallisticJump: case MM_HillSlide: return Route::Air;
        case MM_Physics: case MM_Navmesh: return Route::Ground;
        default: return Route::Blocked;
    }
}

inline bool CanAim(Route route, bool nativeCanMove, bool mortal, bool dead,
                   bool interacting, bool menu, bool inputBlocked) {
    return mortal && !dead && !interacting && !menu && !inputBlocked &&
           route != Route::Blocked && (nativeCanMove || route != Route::Ground);
}

inline float AimRange(float normal, bool mounted) {
    return mounted && normal < 20.0f ? 20.0f : normal;
}

// Match the action taken on release to the state that produced the preview.
// A mounted flight moves the mount and must not release the rider's grapple.
template<class Api>
bool PrepareLanding(Api& api, Route route, void* player, void* movement) {
    if (!player || !movement || route == Route::Blocked) return false;
    switch (route) {
        case Route::Climb: api.ClimbEnd(player); break;
        case Route::Spline: api.StopTraversal(movement, true); break;
        case Route::Hazard: api.ExitHazard(movement); break;
        case Route::Flight: api.ClearGrapple(movement); break;
        case Route::Air: break;
        case Route::Ground: case Route::Mount: return true;
        default: return false;
    }
    api.SetMoveMode(movement, MM_Navmesh);
    return true;
}

}  // namespace comfort::wrath2
