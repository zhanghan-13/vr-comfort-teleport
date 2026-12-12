// Portable replay of the in-game test. Only the scene and native movement
// callback are stand-ins. No app, controller, rendering or save access.
#include "../quest-common/live_roundtrip.h"
#include <limits>
#include <string>

using namespace comfort;
static int passed, failed;
static std::string output;
static void Report(const char* line, bool) { output += line; }
static void Check(bool ok, const char* name) {
    if (ok) ++passed;
    else { ++failed; std::printf("FAIL %s: %s\n", name, output.c_str()); }
}

struct Scene {
    LiveRoundTrip trip;
    TeleportSolver solver;
    Vec3 pos{0, 0, 0};
    float height = 1.65f;
    int sent = 0;
    bool hole = false, blockHome = false, blockAway = false;
    bool fakeSuccess = false, reject = false;
    float rise = 0;
    static bool Cast(void* p, Vec3 from, Vec3 d, float len, bool, RayHit& hit) {
        auto& s = *static_cast<Scene*>(p);
        if (s.hole || d.y >= 0) return false;
        float t = (s.rise - from.y) / d.y;
        if (t < 0 || t > len) return false;
        hit = {true, from + d * t, {0, 1, 0}, t, true};
        return true;
    }
    static bool Clear(void* p, Vec3 at, float) {
        auto& s = *static_cast<Scene*>(p);
        return at.Len() < 0.2f ? !s.blockHome : !s.blockAway;
    }
    Scene() { output.clear(); }
    void Start(const char* cmd = "roundtrip-10000000", double now = 10.30, bool ready = true) {
        trip.Issue(true, 10.0);
        trip.Start(cmd, ready, now, Report);
    }
    void Frame(double now) {
        trip.Step(now, pos, height, solver, {this, Cast, Clear}, [&](const LandingResult& to) {
            ++sent;
            if (reject) return false;
            if (!fakeSuccess) pos = to.point;
            return true;
        }, Report);
    }
    void Out() { Start(); Frame(10.32); Frame(10.46); }
    bool Aborted(int moves) {
        return sent == moves && !trip.Active() && output.find("[ABORTED]") != std::string::npos &&
            output.find("PASS") == std::string::npos;
    }
};

int main() {
    {
        Scene s;
        s.Start(); s.Frame(10.32); s.Frame(10.39);
        Check(!s.sent && s.trip.Active(), "holding aim does not move");
        s.Frame(10.46);
        Check(s.sent == 1 && s.pos.Len() >= 0.65f && s.pos.Len() <= 1.35f, "nearby flat only");
        s.Frame(10.50);
        Check(s.sent == 1 && output.find("PASS") == std::string::npos, "wait for physics");
        s.Frame(10.70);
        Check(s.sent == 2 && s.pos.Len() < 0.001f && s.trip.Active(), "return pending readback");
        s.Frame(10.95); s.Frame(11.25);
        Check(!s.trip.Active() && s.sent == 2 && output.find("id=10000000") != std::string::npos &&
            output.find("=> PASS") != std::string::npos, "one measured roundtrip");
        output.clear();
        s.trip.Start("roundtrip-10000000", true, 11.3, Report);
        Check(s.Aborted(2), "replay cannot move twice");
    }
    { Scene s; s.Start("roundtrip-10000000", 12.01); Check(s.Aborted(0), "expired command"); }
    { Scene s; s.Start("roundtrip-10000001"); Check(s.Aborted(0), "different request"); }
    { Scene s; s.Start("roundtrip-10000000", 10.1, false); Check(s.Aborted(0), "gameplay locked"); }
    { Scene s; s.Start("roundtrip-10000000", 9.5); Check(s.Aborted(0), "clock regression"); }
    { Scene s; s.hole = true; s.Out(); Check(s.Aborted(0), "no ground"); }
    { Scene s; s.rise = 0.15f; s.Out(); Check(s.Aborted(0), "elevated surface"); }
    { Scene s; s.blockHome = true; s.Out(); Check(s.Aborted(0), "origin inaccessible"); }
    { Scene s; s.Start(); s.Frame(10.32); s.blockAway = true; s.Frame(10.46); Check(s.Aborted(0), "changed target"); }
    { Scene s; s.Start(); s.Frame(10.32); s.pos.x += 0.08f; s.Frame(10.46); Check(s.Aborted(0), "player moved during aim"); }
    { Scene s; s.height = 0; s.Out(); Check(s.Aborted(0), "invalid eye height"); }
    { Scene s; s.pos.x = std::numeric_limits<float>::quiet_NaN(); s.Out(); Check(s.Aborted(0), "invalid position"); }
    { Scene s; s.reject = true; s.Out(); Check(s.Aborted(1), "outbound rejected"); }
    { Scene s; s.fakeSuccess = true; s.Out(); s.Frame(10.70); Check(s.Aborted(1), "engine accepted but no displacement"); }
    { Scene s; s.Out(); s.trip.Interrupt(Report); Check(s.Aborted(1), "menu or player changed"); }
    { Scene s; s.Out(); s.Frame(11.20); Check(s.Aborted(1), "resume after pause"); }
    { Scene s; s.Out(); s.blockHome = true; s.Frame(10.70); Check(s.Aborted(1), "return obstructed"); }
    { Scene s; s.Out(); s.pos.z += 0.31f; s.Frame(10.70); Check(s.Aborted(1), "wrong landing"); }
    { Scene s; s.Out(); s.reject = true; s.Frame(10.70); Check(s.Aborted(2), "return rejected"); }
    { Scene s; s.Out(); s.fakeSuccess = true; s.Frame(10.70); s.Frame(10.95);
      Check(!s.trip.Active() && output.find("=> FAIL") != std::string::npos, "wrong final position"); }
    // Replay input callbacks at display rates and at lower rates seen while
    // loading. A sleep must never release an old aim or move a changed player.
    for (int hz : {13, 28, 31, 36, 45, 60, 72, 80, 90, 120}) {
        for (int pause = 0; pause <= 3; ++pause) {
            Scene s;
            const Vec3 original{6.98f, 0, -3.4f};
            s.pos = original;
            s.Start();
            bool slept = false;
            double now = 10.30;
            for (int i = 0; i < hz * 3; ++i) {
                if (pause && !slept && i && s.sent == pause - 1) {
                    now += 1.5;
                    slept = true;
                }
                now += 1.0 / hz;
                s.Frame(now);
            }
            const bool ok = pause ? slept && s.Aborted(pause - 1)
                : s.sent == 2 && !s.trip.Active() && (s.pos - original).Len() < 0.001f &&
                  output.find("=> PASS") != std::string::npos;
            if (!ok) std::printf("rate=%d pause=%d ", hz, pause);
            Check(ok, "timed input frames, sleep before release or position checks");
        }
    }
    std::printf("ROUNDTRIP: %d passed, %d failed (simulated scene)\n", passed, failed);
    return failed ? 1 : 0;
}
