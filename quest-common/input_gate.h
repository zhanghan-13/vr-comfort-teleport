#pragma once

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace comfort {

enum class StickAction : int {
    Idle = 0,
    Begin = 1,
    Aim = 2,
    Release = 3,
    Cancel = 4,
};

enum class TeleportMode : int {
    Normal = 0, // Comfort teleport + stairs / ramp / ladder / ledge-top assist
    Free = 1,   // Straight laser unrestricted teleport (vents / wall-run / gaps)
    Smooth = 2, // Temporarily pass left stick back to native smooth walk
};

struct ModConfig {
    bool force_snap_turn = true;
    float snap_turn_angle = 45.0f;
    float max_range_m = 15.0f;
    float max_rise_m = 12.0f;
    float max_drop_m = 12.0f;
    float free_distance_m = 20.0f;
    TeleportMode initial_mode = TeleportMode::Normal;

    void LoadIni(const char* path) {
        if (!path) return;
        FILE* f = std::fopen(path, "r");
        if (!f) return;
        char line[256];
        while (std::fgets(line, sizeof(line), f)) {
            char* eq = std::strchr(line, '=');
            if (!eq) continue;
            *eq = '\0';
            char* k = line;
            char* v = eq + 1;
            while (*k == ' ' || *k == '\t') ++k;
            while (*v == ' ' || *v == '\t') ++v;
            if (std::strncmp(k, "force_snap_turn", 15) == 0) force_snap_turn = (std::atoi(v) != 0);
            else if (std::strncmp(k, "snap_turn_angle", 15) == 0) {
                float a = std::strtof(v, nullptr);
                if (a >= 15.0f && a <= 90.0f) snap_turn_angle = a;
            } else if (std::strncmp(k, "max_range", 9) == 0) {
                float r = std::strtof(v, nullptr);
                if (r >= 3.0f && r <= 30.0f) max_range_m = r;
            } else if (std::strncmp(k, "max_rise", 8) == 0) {
                float r = std::strtof(v, nullptr);
                if (r >= 2.0f && r <= 15.0f) max_rise_m = r;
            } else if (std::strncmp(k, "max_drop", 8) == 0) {
                float d = std::strtof(v, nullptr);
                if (d >= 2.0f && d <= 30.0f) max_drop_m = d;
            } else if (std::strncmp(k, "free_distance", 13) == 0) {
                float d = std::strtof(v, nullptr);
                if (d >= 5.0f && d <= 100.0f) free_distance_m = d;
            } else if (std::strncmp(k, "mode", 4) == 0) {
                int m = std::atoi(v);
                if (m >= 0 && m <= 2) initial_mode = static_cast<TeleportMode>(m);
            }
        }
        std::fclose(f);
    }
};

// Direct adaptation of Blade & Sorcery ComfortTeleport's InputGate:
// - Push left stick FORWARD (y >= 0.60, |x| <= 0.72) -> Begin / Aim
// - Return to CENTER (mag <= 0.28) after >= 0.08s hold -> Release (instant teleport)
// - Pull BACK (y <= -0.45) while aiming -> Cancel without teleporting
// - Double-click Left Stick (L3) within 0.45s -> Cycle Normal -> Free -> Smooth -> Normal
class InputGate {
public:
    static constexpr float kBeginForwardY = 0.60f;
    static constexpr float kMaxSideX = 0.72f;
    static constexpr float kNeutralRadius = 0.28f;
    static constexpr float kCancelBackY = -0.45f;
    static constexpr float kMinHoldSec = 0.08f;
    static constexpr float kCooldownSec = 0.22f;
    static constexpr float kDoubleClickWindowSec = 0.45f;

    void Reset(bool require_neutral = true) {
        aiming_ = false;
        require_neutral_ = require_neutral;
        last_click_sec_ = -10.0;
    }

    bool IsAiming() const { return aiming_; }

    // Returns true if mode cycled on L3 double-click.
    bool ProcessModeButton(bool pressed_now, double now_sec, TeleportMode& mode, bool enabled = true) {
        bool edge = pressed_now && !prev_btn_;
        prev_btn_ = pressed_now;
        if (!enabled || !std::isfinite(now_sec)) {
            last_click_sec_ = -10.0;
            return false;
        }
        if (!edge) return false;
        if (now_sec >= last_click_sec_ && now_sec - last_click_sec_ <= kDoubleClickWindowSec) {
            int next = (static_cast<int>(mode) + 1) % 3;
            mode = static_cast<TeleportMode>(next);
            wait_smooth_neutral_ = (mode == TeleportMode::Smooth);
            Reset(true);
            return true;
        }
        last_click_sec_ = now_sec;
        return false;
    }

    // An L3 double click while pushing forward must not start a smooth walk.
    // Keep menu and scripted movement inputs available to the game.
    bool SuppressWalking(TeleportMode mode, bool gameplay, float x, float y) {
        if (!gameplay) return false;
        if (mode != TeleportMode::Smooth) return true;
        if (Neutral(x, y)) wait_smooth_neutral_ = false;
        return wait_smooth_neutral_;
    }

    StickAction Step(float stick_x, float stick_y, double now_sec, bool allowed) {
        const bool neutral = Neutral(stick_x, stick_y);

        if (!allowed || !std::isfinite(stick_x) || !std::isfinite(stick_y) || !std::isfinite(now_sec) ||
            (aiming_ && (now_sec < last_sample_sec_ || now_sec - last_sample_sec_ > 0.5))) {
            if (aiming_) {
                aiming_ = false;
                require_neutral_ = true;
                return StickAction::Cancel;
            }
            require_neutral_ = true;
            return StickAction::Idle;
        }

        last_sample_sec_ = now_sec;
        if (require_neutral_) {
            if (neutral) {
                require_neutral_ = false;
            }
            return StickAction::Idle;
        }

        if (!aiming_) {
            if (now_sec < next_allowed_sec_) return StickAction::Idle;
            if (stick_y >= kBeginForwardY && std::fabs(stick_x) <= kMaxSideX) {
                aiming_ = true;
                aim_start_sec_ = now_sec;
                return StickAction::Begin;
            }
            return StickAction::Idle;
        }

        // Currently aiming:
        if (stick_y <= kCancelBackY) {
            aiming_ = false;
            require_neutral_ = true;
            return StickAction::Cancel;
        }

        if (neutral) {
            aiming_ = false;
            if (now_sec - aim_start_sec_ >= kMinHoldSec) {
                next_allowed_sec_ = now_sec + kCooldownSec;
                return StickAction::Release;
            }
            return StickAction::Cancel;
        }

        return StickAction::Aim;
    }

private:
    static bool Neutral(float x, float y) {
        return x * x + y * y <= kNeutralRadius * kNeutralRadius;
    }
    bool aiming_ = false;
    bool require_neutral_ = true;
    bool wait_smooth_neutral_ = false;
    double aim_start_sec_ = 0.0;
    double last_sample_sec_ = 0.0;
    double next_allowed_sec_ = 0.0;
    bool prev_btn_ = false;
    double last_click_sec_ = -10.0;
};

} // namespace comfort
