#pragma once

#include "input_gate.h"
#include "teleport_math.h"
#include <ctime>

namespace comfort {

// Only a fresh status from this player can start a test. Count headset sleep
// towards expiry so a pending command cannot fire after a long pause.
#ifdef __ANDROID__
#ifdef COMFORT_TEST
inline double testFrameTime = 0;
inline double TestClock() { return testFrameTime; }
#else
inline double TestClock() {
    timespec t{};
    clock_gettime(CLOCK_BOOTTIME, &t);
    return double(t.tv_sec) + double(t.tv_nsec) * 1e-9;
}
#endif
#endif

class LiveRoundTrip {
    enum class Phase { Idle, Prepare, Aim, Outbound, Returning };
    Phase phase = Phase::Idle;
    InputGate stick;
    double issued = 0, started = 0;
    long long ticket = 0;
    Vec3 origin{}, direction{}, landed{};
    LandingResult preview{};
    using Report = void (*)(const char*, bool);

    static bool Flat(const LandingResult& p, Vec3 from) {
        const float distance = (p.point - from).Len();
        return p.valid && !p.is_ledge_or_climb && std::fabs(p.point.y - from.y) <= 0.08f &&
               distance >= 0.65f && distance <= 1.35f;
    }

    static LandingResult Aim(const TeleportSolver& solver, const PhysicsCallbacks& phys,
                             Vec3 foot, Vec3 dir, float height) {
        Vec3 pts[TeleportSolver::kMaxArcPoints];
        int count = 0;
        const Vec3 hand = foot + Vec3{0, 1.12f, 0};
        return solver.AimNormal(phys, hand, dir, foot, height, pts, count);
    }

public:
    bool Active() const { return phase != Phase::Idle; }

    long long Issue(bool ready, double now) {
        issued = now;
        ticket = ready ? static_cast<long long>(now * 1e6) : 0;
        return ticket;
    }

    void Interrupt(Report report) {
        if (!ticket && !Active()) return;
        if (Active()) report("[ABORTED] roundtrip interrupted. Check player position.\n", true);
        *this = {};
    }

    void Start(const char* command, bool ready, double now, Report report) {
        char expected[64];
        std::snprintf(expected, sizeof(expected), "roundtrip-%lld", ticket);
        if (!ready || !ticket || now < issued || now - issued > 2.0 ||
            std::strcmp(command, expected) != 0 || Active()) {
            *this = {};
            report("[ABORTED] roundtrip expired or player changed\n", true);
            return;
        }
        phase = Phase::Prepare;
        started = now;
    }

    // Called on successive game input frames. Synthetic stick and aim are
    // isolated from physical input. Position always comes from the game.
    template<class Teleport>
    void Step(double now, Vec3 foot, float height, const TeleportSolver& solver,
              const PhysicsCallbacks& phys, Teleport teleport, Report report) {
        if (!Active()) return;
        auto fail = [&](const char* reason) {
            *this = {};
            report(reason, true);
        };
        const double elapsed = now - started;
        if (!foot.IsFinite() || !(height >= 1.15f && height <= 2.3f) ||
            !(elapsed >= 0 && elapsed <= 0.5) || !phys.raycast || !phys.space_clear)
            return Interrupt(report);
        if (phase == Phase::Prepare) {
            origin = foot;
            for (int i = 0; i < 8; ++i) {
                direction = TeleportSolver::RotateY({0, -1, 1}, i * 0.78539816f);
                preview = Aim(solver, phys, origin, direction, height);
                if (Flat(preview, origin)) break;
            }
            if (!Flat(preview, origin))
                return fail("[ABORTED] no nearby flat destination\n");
            stick.Step(0, 0, now, true);
            if (stick.Step(0, 1, now, true) != StickAction::Begin) return Interrupt(report);
            phase = Phase::Aim;
            started = now;
            return;
        }
        if (phase == Phase::Aim) {
            if ((foot - origin).Len() > 0.05f) return Interrupt(report);
            if (elapsed < 0.12) return;
            const auto target = Aim(solver, phys, foot, direction, height);
            const auto back = solver.Validate(phys, origin, preview.point, height);
            if (stick.Step(0, 0, now, true) != StickAction::Release ||
                !target.MatchesPreview(preview) || !Flat(target, origin) ||
                (target.point - preview.point).Len() > 0.05f ||
                !back.valid || (back.point - origin).Len() > 0.08f)
                return fail("[ABORTED] target or return path changed before release\n");
            preview = target;
            if (!teleport(target)) return fail("[ABORTED] outbound teleport rejected\n");
            report("[ROUNDTRIP] outbound sent, waiting for position\n", true);
            phase = Phase::Outbound;
            started = now;
            return;
        }
        if (elapsed < 0.20) return;
        if (phase == Phase::Outbound) {
            landed = foot;
            if ((landed - origin).Len() < 0.40f || (landed - preview.point).Len() > 0.20f)
                return fail("[ABORTED] unexpected outbound position. Check player position.\n");
            const auto back = solver.Validate(phys, origin, landed, height);
            if (!back.valid || (back.point - origin).Len() > 0.08f || !teleport(back))
                return fail("[ABORTED] return unsafe or rejected. Check player position.\n");
            started = now;
            phase = Phase::Returning;
            return;
        }
        const float drift = (foot - origin).Len();
        char line[448];
        std::snprintf(line, sizeof(line),
            "[ROUNDTRIP] id=%lld from=(%.3f,%.3f,%.3f) target=(%.3f,%.3f,%.3f) landed=(%.3f,%.3f,%.3f) "
            "back=(%.3f,%.3f,%.3f) moved=%.3fm errTarget=%.3fm errReturn=%.3fm => %s\n",
            ticket, origin.x, origin.y, origin.z, preview.point.x, preview.point.y, preview.point.z,
            landed.x, landed.y, landed.z, foot.x, foot.y, foot.z, (landed - origin).Len(),
            (landed - preview.point).Len(), drift, drift <= 0.15f ? "PASS" : "FAIL");
        *this = {};
        report(line, true);
    }
};

} // namespace comfort
