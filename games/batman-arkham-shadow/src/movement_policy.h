#pragma once

#include <cstring>

namespace comfort::batman {

enum class Route { Blocked, Ground, Climb, Traversal, Glide };

inline Route ResolveRoute(const char* name) {
    if (!name) return Route::Blocked;
    if (std::strcmp(name, "ClimbMovement") == 0) return Route::Climb;
    if (std::strcmp(name, "GlideMovement") == 0) return Route::Glide;
    if (std::strcmp(name, "StandardMovement") == 0 ||
        std::strcmp(name, "SprintMovement") == 0 ||
        std::strcmp(name, "IdleMovement") == 0 ||
        std::strcmp(name, "InertialMovement") == 0) return Route::Ground;
    if (std::strcmp(name, "TightRopeMovement") == 0 ||
        std::strcmp(name, "MantleMovement") == 0 ||
        std::strcmp(name, "WallRunMovement") == 0 ||
        std::strcmp(name, "VerticalWallRunMovement") == 0 ||
        std::strcmp(name, "PerchMovement") == 0 ||
        std::strcmp(name, "SlideMovement") == 0 ||
        std::strcmp(name, "JumpMovement") == 0 ||
        std::strcmp(name, "FallMovement") == 0) return Route::Traversal;
    return Route::Blocked;
}

inline bool NeedsStandard(Route route) {
    return route == Route::Climb || route == Route::Traversal || route == Route::Glide;
}

inline bool CanAim(Route route, float timeScale, bool defeated, bool changeBlocked,
                   bool canReset, bool canReleaseHands) {
    return timeScale > 0.01f && !defeated && !changeBlocked && route != Route::Blocked &&
           (!NeedsStandard(route) || canReset) && (route != Route::Climb || canReleaseHands);
}

}  // namespace comfort::batman
