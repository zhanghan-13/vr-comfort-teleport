#include <cstdio>
#include <cstdlib>
#include <cmath>
#include <cstring>
#include <limits>
#include <vector>

#include "../quest-common/arm64_hook.h"
#include "../quest-common/input_gate.h"
#include "../quest-common/teleport_math.h"
#include "../games/batman-arkham-shadow/src/runtime_ready.h"

using namespace comfort;

static int g_pass = 0, g_fail = 0;
#define EXPECT(cond, msg) do { \
    if (cond) { ++g_pass; } \
    else { ++g_fail; std::printf("FAIL: %s (line %d)\n", msg, __LINE__); } \
} while (0)

struct Box { Vec3 min, max; };
struct Ramp {
    float x_min, x_max;
    float z_start, z_end;
    float y_start, y_end;
};
struct TestWorld {
    std::vector<Box> boxes;
    std::vector<Ramp> ramps;
};

static bool RayBox(Vec3 o, Vec3 d, const Box& b, float max_t, float& t_out, Vec3& n_out) {
    float tmin = 0.0f, tmax = max_t;
    Vec3 nmin{0, 0, 0};
    const float o_a[3] = {o.x, o.y, o.z};
    const float d_a[3] = {d.x, d.y, d.z};
    const float mn[3]  = {b.min.x, b.min.y, b.min.z};
    const float mx[3]  = {b.max.x, b.max.y, b.max.z};
    for (int i = 0; i < 3; ++i) {
        if (std::fabs(d_a[i]) < 1e-6f) {
            if (o_a[i] < mn[i] || o_a[i] > mx[i]) return false;
        } else {
            float inv = 1.0f / d_a[i];
            float t1 = (mn[i] - o_a[i]) * inv;
            float t2 = (mx[i] - o_a[i]) * inv;
            Vec3 n1{0, 0, 0};
            if (t1 <= t2) {
                (&n1.x)[i] = -1.0f;
            } else {
                float tmp = t1; t1 = t2; t2 = tmp;
                (&n1.x)[i] = 1.0f;
            }
            if (t1 > tmin) { tmin = t1; nmin = n1; }
            if (t2 < tmax) tmax = t2;
            if (tmin > tmax) return false;
        }
    }
    if (tmin <= 0.0f || tmin > max_t) return false;
    t_out = tmin;
    n_out = nmin;
    return true;
}

static bool RayRamp(Vec3 o, Vec3 d, const Ramp& r, float max_t, float& t_out, Vec3& n_out) {
    float dz = r.z_end - r.z_start;
    float dy = r.y_end - r.y_start;
    if (std::fabs(dz) < 1e-4f) return false;
    float slope = dy / dz;
    Vec3 n = Vec3{0.0f, 1.0f, -slope}.Normalized();
    float denom = d.Dot(n);
    if (std::fabs(denom) < 1e-6f) return false;
    Vec3 p0{0.0f, r.y_start, r.z_start};
    float t = (p0 - o).Dot(n) / denom;
    if (t <= 0.0f || t > max_t) return false;
    Vec3 p = o + d * t;
    if (p.x < r.x_min || p.x > r.x_max) return false;
    float zmin = (r.z_start < r.z_end) ? r.z_start : r.z_end;
    float zmax = (r.z_start > r.z_end) ? r.z_start : r.z_end;
    if (p.z < zmin || p.z > zmax) return false;
    t_out = t;
    n_out = (denom < 0.0f) ? n : (n * -1.0f);
    return true;
}

static bool TestRaycast(void* ctx, Vec3 origin, Vec3 dir, float max_dist, bool /*skip*/, RayHit& out) {
    auto* w = reinterpret_cast<TestWorld*>(ctx);
    float best_t = max_dist + 1.0f;
    Vec3 best_n{};
    for (const Box& b : w->boxes) {
        float t; Vec3 n;
        if (RayBox(origin, dir, b, max_dist, t, n) && t < best_t) {
            best_t = t;
            best_n = n;
        }
    }
    for (const Ramp& r : w->ramps) {
        float t; Vec3 n;
        if (RayRamp(origin, dir, r, max_dist, t, n) && t < best_t) {
            best_t = t;
            best_n = n;
        }
    }
    if (best_t <= max_dist) {
        out.hit = true;
        out.distance = best_t;
        out.point = origin + dir * best_t;
        out.normal = best_n;
        out.stable_surface = true;
        return true;
    }
    out.hit = false;
    return false;
}

static bool TestSpaceClear(void* ctx, Vec3 foot, float eye_h) {
    RayHit h{};
    if (TestRaycast(ctx, {foot.x, foot.y + 0.14f, foot.z}, {0, 1, 0}, eye_h, false, h)) return false;
    const Vec3 dirs[4] = {{1,0,0},{-1,0,0},{0,0,1},{0,0,-1}};
    for (const Vec3& d : dirs) {
        if (TestRaycast(ctx, {foot.x, foot.y + eye_h, foot.z}, d, 0.11f, false, h)) return false;
    }
    return true;
}

static int g_hook_calls = 0;
static int (*g_orig_add)(int, int) = nullptr;

__attribute__((noinline)) static int TargetAdd(int a, int b) {
    volatile int x = a + b;
    volatile int y = x * 2;
    return y - x;
}

static int DetourAdd(int a, int b) {
    ++g_hook_calls;
    return g_orig_add(a, b) + 1000;
}

static void TestBatmanStartup() {
    struct FakeApi {
        int tick = 0, reads = 0, domains = 0;
        void* get_corlib() { return tick >= 3 ? this : nullptr; }
        void* FindImage(void*, const char* name) {
            ++reads;
            int ready = std::strcmp(name, "Assembly-CSharp.dll") == 0 ? 5 : 7;
            return tick >= ready ? this : nullptr;
        }
        void* domain_get() { ++domains; return this; }
    } api;
    auto advance = [&] { ++api.tick; };
    EXPECT(!WaitForBatmanDomain(api, advance, 3) && !api.reads && !api.domains,
           "Batman: loading the native library does not imply a usable IL2CPP runtime");
    EXPECT(!WaitForBatmanDomain(api, advance, 4) && !api.domains,
           "Batman: missing Unity assembly times out without calling domain_get");
    EXPECT(WaitForBatmanDomain(api, advance, 2) == &api && api.domains == 1 && api.tick == 8,
           "Batman: query domain only after stable core and game assemblies");
}

int main() {
    TestBatmanStartup();
    // 1. Isolated ARM64 test on the selected Android device.
    EXPECT(TargetAdd(3, 4) == 7, "TargetAdd pre-hook");
    bool ok = Arm64Hook::Install((void*)&TargetAdd, (void*)&DetourAdd, (void**)&g_orig_add);
    EXPECT(ok, "Arm64Hook::Install succeeds on this Android device");
    EXPECT(TargetAdd(3, 4) == 1007 && g_hook_calls == 1, "Arm64Hook detour + trampoline works");

    // 2. InputGate state machine tests
    InputGate gate;
    TeleportMode mode = TeleportMode::Normal;
    EXPECT(gate.Step(0, 0.9f, 0.9, true) == StickAction::Idle, "Held during connection needs neutral first");
    EXPECT(gate.Step(0, 0, 1.0, true) == StickAction::Idle, "Neutral idle");
    EXPECT(gate.Step(0, 0.8f, 1.1, true) == StickAction::Begin, "Forward begins aim");
    EXPECT(gate.Step(0, 0.0f, 1.13, true) == StickAction::Cancel, "Too-short flick cancels");
    EXPECT(gate.Step(0, 0.85f, 1.3, true) == StickAction::Begin, "Forward begins again");
    EXPECT(gate.Step(0, 0.85f, 1.4, true) == StickAction::Aim, "Sustained aim");
    EXPECT(gate.Step(0, 0.0f, 1.5, true) == StickAction::Release, "Center triggers teleport");
    EXPECT(gate.Step(0, 0.9f, 1.55, true) == StickAction::Idle, "Cooldown blocks immediate re-aim");
    EXPECT(gate.Step(0, 0.9f, 1.85, true) == StickAction::Begin, "Aim allowed after cooldown");
    EXPECT(gate.Step(0, -0.7f, 1.9, true) == StickAction::Cancel, "Pull back cancels");
    EXPECT(gate.Step(0, 0.9f, 1.95, true) == StickAction::Idle, "Requires neutral after cancel");
    EXPECT(gate.Step(0, 0.0f, 2.0, true) == StickAction::Idle, "Returns to neutral");
    EXPECT(gate.Step(0, 0.9f, 2.05, true) == StickAction::Begin, "Can aim after neutral");
    EXPECT(gate.Step(0, 0.9f, 2.1, false) == StickAction::Cancel, "Menu/disallowed cancels aim");
    gate.Step(0, 0, 2.2, true);
    gate.Step(0, 1, 2.3, true);
    EXPECT(gate.Step(NAN, 1, 2.4, true) == StickAction::Cancel &&
           gate.Step(0, 0, 2.5, true) == StickAction::Idle, "Bad tracking cannot become a release");
    gate.Step(0, 1, 2.6, true);
    EXPECT(gate.Step(0, INFINITY, 2.7, true) == StickAction::Cancel, "Infinite axis cancels aim");

    EXPECT(!gate.ProcessModeButton(true, 3.0, mode), "First L3 click");
    EXPECT(!gate.ProcessModeButton(false, 3.1, mode), "First L3 release");
    EXPECT(gate.ProcessModeButton(true, 3.25, mode) && mode == TeleportMode::Free, "Double L3 -> Free");
    EXPECT(!gate.ProcessModeButton(false, 3.3, mode), "Release");
    EXPECT(!gate.ProcessModeButton(true, 4.0, mode), "Single L3 after window");
    EXPECT(!gate.ProcessModeButton(false, 4.1, mode), "Release");
    EXPECT(gate.ProcessModeButton(true, 4.2, mode) && mode == TeleportMode::Smooth, "Double L3 -> Smooth");
    EXPECT(gate.SuppressWalking(mode, true, 0, 0.9f), "Switch to smooth while aiming cannot start walking");
    EXPECT(!gate.SuppressWalking(mode, false, 0, 0), "Menus keep their own stick input");
    EXPECT(gate.SuppressWalking(mode, true, 0, 0.9f), "Menu input cannot unlock smooth movement");
    EXPECT(!gate.SuppressWalking(mode, true, 0, 0) && !gate.SuppressWalking(mode, true, 0, 1),
           "Centering re-enables native walking");
    EXPECT(!gate.ProcessModeButton(false, 4.25, mode), "Release");
    EXPECT(!gate.ProcessModeButton(true, 5.0, mode), "First");
    EXPECT(!gate.ProcessModeButton(false, 5.05, mode), "Rel");
    EXPECT(gate.ProcessModeButton(true, 5.15, mode) && mode == TeleportMode::Normal, "Double L3 -> Normal");
    EXPECT(gate.SuppressWalking(mode, true, 0, 0), "Teleport mode always suppresses walking in gameplay");
    gate.ProcessModeButton(false, 5.2, mode);
    gate.ProcessModeButton(true, 5.3, mode);
    gate.ProcessModeButton(false, 5.4, mode, false);
    EXPECT(!gate.ProcessModeButton(true, 5.5, mode), "Click before a menu cannot change mode after it closes");
    gate.ProcessModeButton(false, 5.6, mode, false);
    EXPECT(!gate.ProcessModeButton(true, 5.7, mode, false) && !gate.ProcessModeButton(true, 5.8, mode),
           "Holding L3 through a menu cannot arm a click");
    gate.Step(0, 0, 6, true);
    gate.Step(0, 1, 6.1, true);
    gate.Reset();
    EXPECT(gate.Step(0, 0, 6.2, true) == StickAction::Idle, "Controller or world change discards old aim");
    gate.Step(0, 1, 6.3, true);
    EXPECT(gate.Step(0, 0, 8.0, true) == StickAction::Cancel, "No stale release after headset sleep");

    // 3. Comprehensive 20-scenario 3D geometry & boundary test world
    TestWorld w;
    w.boxes.push_back({{-80, -1, -80}, {80, 0, 80}}); // Main floor y=0

    // 3A. 16-step staircase at x=[-2,2], z=3..8.6 -> top landing y=4.8m
    for (int s = 0; s < 16; ++s) {
        w.boxes.push_back({{-2.0f, 0.0f, 3.0f + s * 0.35f}, {2.0f, 0.30f * (s + 1), 3.35f + s * 0.35f}});
    }
    w.boxes.push_back({{-2.0f, 0.0f, 8.6f}, {2.0f, 4.8f, 12.0f}});

    // 3B. Smooth 35-deg stair ramp at x=[12,16], z=3..9 -> y=4.2m
    w.ramps.push_back({12.0f, 16.0f, 3.0f, 9.0f, 0.0f, 4.2f});
    w.boxes.push_back({{12.0f, 0.0f, 9.0f}, {16.0f, 4.2f, 12.0f}});

    // 3C. Gentle 8-deg sand dune at x=[-16,-12], z=3..11 -> y=1.1m
    w.ramps.push_back({-16.0f, -12.0f, 3.0f, 11.0f, 0.0f, 1.1f});

    // 3D. Tall 8.0m vertical ladder at x=[22,28], z=4..8
    w.boxes.push_back({{22.0f, 0.0f, 4.0f}, {28.0f, 8.0f, 8.0f}});

    // 3E. Indoor 3.6m ladder under 5.8m ceiling & 6.2m roof at x=[-28,-22], z=4..8
    w.boxes.push_back({{-28.0f, 0.0f, 4.0f}, {-22.0f, 3.6f, 8.0f}});
    w.boxes.push_back({{-30.0f, 5.8f, 0.0f}, {-20.0f, 6.2f, 10.0f}});

    // 3F. Low-ceiling vent/tunnel at x=[6,10], z=[-3,3], ceiling y=1.1m
    w.boxes.push_back({{6.0f, 1.1f, -3.0f}, {10.0f, 2.0f, 3.0f}});

    // 3G. 1.28m Tavern Bar Counter at x=[34,38], z=[2.0,3.5]
    w.boxes.push_back({{34.0f, 0.0f, 2.0f}, {38.0f, 1.28f, 3.5f}});

    // 3H. Skyscraper 11.5m ladder (within 12m limit) at x=[44,48], z=[4,8]
    w.boxes.push_back({{44.0f, 0.0f, 4.0f}, {48.0f, 11.5f, 8.0f}});

    // 3I. Overly-tall 13.5m cliff (>12m max rise -> must be rejected!) at x=[54,58], z=[4,8]
    w.boxes.push_back({{54.0f, 0.0f, 4.0f}, {58.0f, 13.5f, 8.0f}});

    // 3J. Switchback staircase with wall blocking past mid-landing at x=[-42,-38], z=3..7.5
    for (int s = 0; s < 6; ++s) {
        w.boxes.push_back({{-42.0f, 0.0f, 3.0f + s * 0.40f}, {-38.0f, 0.30f * (s + 1), 3.40f + s * 0.40f}});
    }
    w.boxes.push_back({{-42.0f, 0.0f, 5.4f}, {-38.0f, 1.8f, 7.4f}});   // Mid-landing y=1.8m
    w.boxes.push_back({{-42.0f, 1.8f, 7.4f}, {-38.0f, 5.0f, 8.0f}});   // Turn wall blocking forward!

    // 3K. High cliff ledge for drop-down tests: player stands at y=10.0m (safe drop) or y=14.0m (lethal drop)
    w.boxes.push_back({{-60.0f, 0.0f, -15.0f}, {-54.0f, 10.0f, -10.0f}});
    w.boxes.push_back({{-72.0f, 0.0f, -15.0f}, {-66.0f, 14.0f, -10.0f}});

    PhysicsCallbacks phys{&w, TestRaycast, TestSpaceClear};
    TeleportSolver solver;
    Vec3 pts[TeleportSolver::kMaxArcPoints];
    int cnt = 0;

    // 1. Flat ground
    LandingResult r1 = solver.AimNormal(phys, {0, 1.2f, 0}, Vec3{0, -0.35f, -1}.Normalized(), {0, 0, 0}, 1.6f, pts, cnt);
    EXPECT(r1.valid && std::fabs(r1.point.y) < 0.05f && !r1.is_ledge_or_climb, "Flat floor landing");

    // 2. 16-step staircase one-shot top
    LandingResult r2 = solver.AimNormal(phys, {0, 1.0f, 1.2f}, Vec3{0, -0.05f, 1}.Normalized(), {0, 0, 1.2f}, 1.6f, pts, cnt);
    EXPECT(r2.valid && std::fabs(r2.point.y - 4.8f) < 0.05f && r2.point.z >= 8.6f && std::strcmp(r2.reason, "ready (stair top)") == 0 && cnt == 17,
           "16-step staircase 1-shot straight to y=4.8m top landing");

    // 3. Diagonal staircase aim
    LandingResult r2d = solver.AimNormal(phys, {-1.1f, 1.0f, 1.3f}, Vec3{0.35f, -0.05f, 0.93f}.Normalized(), {-1.1f, 0, 1.3f}, 1.6f, pts, cnt);
    EXPECT(r2d.valid && std::fabs(r2d.point.y - 4.8f) < 0.05f, "Diagonal staircase aim reaches y=4.8m");

    // 4. Smooth 35-deg ramp staircase
    LandingResult r3 = solver.AimNormal(phys, {14.0f, 1.1f, 1.5f}, Vec3{0, -0.05f, 1}.Normalized(), {14.0f, 0, 1.5f}, 1.6f, pts, cnt);
    EXPECT(r3.valid && std::fabs(r3.point.y - 4.2f) < 0.05f && r3.point.z >= 9.0f, "35-deg ramp 1-shot straight to y=4.2m");

    // 5. Gentle 8-deg desert dune (must NOT overshoot)
    LandingResult r4 = solver.AimNormal(phys, {-14.0f, 1.1f, 1.5f}, Vec3{0, -0.18f, 0.98f}.Normalized(), {-14.0f, 0, 1.5f}, 1.6f, pts, cnt);
    EXPECT(r4.valid && r4.point.z < 7.0f && !r4.is_ledge_or_climb, "8-deg sand dune lands locally without overshoot");

    // 6. Tavern 1.28m Bar Counter downward aim -> MUST NOT pop onto counter top!
    LandingResult r_bar_down = solver.AimNormal(phys, {36.0f, 1.15f, 1.2f}, Vec3{0, -0.35f, 0.94f}.Normalized(), {36.0f, 0, 1.2f}, 1.6f, pts, cnt);
    std::printf("bar_down: valid=%d pt=(%.2f,%.2f,%.2f) reason=%s\n", r_bar_down.valid, r_bar_down.point.x, r_bar_down.point.y, r_bar_down.point.z, r_bar_down.reason);
    EXPECT(!r_bar_down.valid || r_bar_down.point.y < 0.55f, "Downward aim into 1.28m bar counter does NOT jump onto counter");

    // 7. Same 1.28m ledge aimed level/upward -> DOES allow intentional climb!
    LandingResult r_bar_up = solver.AimNormal(phys, {36.0f, 1.0f, 0.8f}, Vec3{0, 0.05f, 0.99f}.Normalized(), {36.0f, 0, 0.8f}, 1.6f, pts, cnt);
    std::printf("bar_up: valid=%d pt=(%.2f,%.2f,%.2f) reason=%s\n", r_bar_up.valid, r_bar_up.point.x, r_bar_up.point.y, r_bar_up.point.z, r_bar_up.reason);
    EXPECT(r_bar_up.valid && std::fabs(r_bar_up.point.y - 1.28f) < 0.05f, "Level/upward aim onto 1.28m ledge succeeds intentionally");

    // 8. 8.0m vertical ladder
    LandingResult r5 = solver.AimNormal(phys, {25.0f, 1.4f, 2.2f}, Vec3{0, 0.15f, 0.98f}.Normalized(), {25.0f, 0, 2.2f}, 1.6f, pts, cnt);
    EXPECT(r5.valid && std::fabs(r5.point.y - 8.0f) < 0.05f && r5.is_ledge_or_climb, "8.0m ladder 1-shot top");

    // 9. 11.5m skyscraper ladder (within 12m rise limit)
    LandingResult r_sky = solver.AimNormal(phys, {46.0f, 1.4f, 2.2f}, Vec3{0, 0.25f, 0.97f}.Normalized(), {46.0f, 0, 2.2f}, 1.6f, pts, cnt);
    std::printf("sky11.5: valid=%d pt=(%.2f,%.2f,%.2f) reason=%s\n", r_sky.valid, r_sky.point.x, r_sky.point.y, r_sky.point.z, r_sky.reason);
    EXPECT(r_sky.valid && std::fabs(r_sky.point.y - 11.5f) < 0.05f, "11.5m tall ladder 1-shot top");

    // 10. 13.5m cliff (>12m rise limit) -> safely rejected
    LandingResult r_too_tall = solver.AimNormal(phys, {56.0f, 1.4f, 2.2f}, Vec3{0, 0.25f, 0.97f}.Normalized(), {56.0f, 0, 2.2f}, 1.6f, pts, cnt);
    EXPECT(!r_too_tall.valid, "13.5m cliff exceeding 12m max rise is rejected");

    // 11. Indoor ladder respects 5.8m ceiling (lands on y=3.6m, NOT y=6.2m roof!)
    LandingResult r6 = solver.AimNormal(phys, {-25.0f, 1.4f, 2.2f}, Vec3{0, 0.15f, 0.98f}.Normalized(), {-25.0f, 0, 2.2f}, 1.6f, pts, cnt);
    EXPECT(r6.valid && std::fabs(r6.point.y - 3.6f) < 0.05f, "Indoor ladder lands on 3.6m floor, never clips to 6.2m roof");

    // 12. Mid-climb fallback
    LandingResult r7 = solver.AimNormal(phys, {25.0f, 4.0f, 3.4f}, Vec3{0, 0.70f, 0.71f}.Normalized(), {25.0f, 2.8f, 3.4f}, 1.6f, pts, cnt, true);
    EXPECT(r7.valid && std::fabs(r7.point.y - 8.0f) < 0.05f, "Mid-climb aim finds 8.0m top");

    // 13. Low-ceiling tunnel standing (1.6m) rejected vs crouched vent (0.80m) ALLOWED!
    LandingResult r8_stand = solver.AimNormal(phys, {4.5f, 0.9f, 0}, Vec3{1, -0.25f, 0}.Normalized(), {4.5f, 0, 0}, 1.6f, pts, cnt);
    EXPECT(!r8_stand.valid, "Standing in 1.1m tunnel rejected");
    LandingResult r8_crouch = solver.AimNormal(phys, {4.5f, 0.65f, 0}, Vec3{1, -0.15f, 0}.Normalized(), {4.5f, 0, 0}, 0.80f, pts, cnt);
    EXPECT(r8_crouch.valid && r8_crouch.point.x >= 6.0f, "Crouched vent (0.80m eye height) inside 1.1m tunnel succeeds");

    // 14. Switchback stairs stops cleanly on mid-landing without clipping turn wall
    LandingResult r_sw = solver.AimNormal(phys, {-40.0f, 1.0f, 1.2f}, Vec3{0, -0.05f, 1}.Normalized(), {-40.0f, 0, 1.2f}, 1.6f, pts, cnt);
    std::printf("switchback: valid=%d pt=(%.2f,%.2f,%.2f) reason=%s\n", r_sw.valid, r_sw.point.x, r_sw.point.y, r_sw.point.z, r_sw.reason);
    EXPECT(r_sw.valid && std::fabs(r_sw.point.y - 1.8f) < 0.05f && r_sw.point.z < 7.4f, "Switchback stairs lands cleanly on mid-landing");

    // 15. Drop down 10m cliff allowed vs 14m lethal pit rejected
    LandingResult r_drop_ok = solver.AimNormal(phys, {-57.0f, 11.2f, -10.2f}, Vec3{0, -0.60f, 0.80f}.Normalized(), {-57.0f, 10.0f, -10.2f}, 1.6f, pts, cnt);
    EXPECT(r_drop_ok.valid && std::fabs(r_drop_ok.point.y) < 0.05f, "10.0m drop (<=12m) allowed");
    LandingResult r_drop_bad = solver.AimNormal(phys, {-69.0f, 15.2f, -10.2f}, Vec3{0, -0.65f, 0.76f}.Normalized(), {-69.0f, 14.0f, -10.2f}, 1.6f, pts, cnt);
    EXPECT(!r_drop_bad.valid, "14.0m drop (>12m max drop) rejected");

    // 16. Micro-jitter & NaN/Inf safety
    LandingResult r_tiny = solver.AimNormal(phys, {0, 1.2f, 0}, Vec3{0, -0.999f, 0.04f}.Normalized(), {0, 0, 0}, 1.6f, pts, cnt);
    EXPECT(!r_tiny.valid, "Micro-jitter < 0.18m rejected");
    float qnan = std::numeric_limits<float>::quiet_NaN();
    LandingResult r_nan = solver.AimNormal(phys, {qnan, 1, 0}, {0, 0, 1}, {0, 0, 0}, 1.6f, pts, cnt);
    EXPECT(!r_nan.valid, "NaN origin safely rejected");

    // 17. Free mode unrestricted
    LandingResult r9 = solver.AimFree(phys, {0, 1.2f, 0}, Vec3{0, 0.6f, 0.8f}.Normalized(), {0, 0, 0}, 20.0f, pts, cnt);
    EXPECT(r9.valid && r9.point.y > 5.0f, "Free mode aims unrestricted");
    LandingResult preview = r1;
    preview.point.x += 0.1f;
    EXPECT(r1.MatchesPreview(preview), "Allow minor hand motion on release");
    EXPECT(!r9.MatchesPreview(preview), "A disappearing surface cannot launch player into open space");
    preview.valid = false;
    EXPECT(!r1.MatchesPreview(preview) && !preview.MatchesPreview(r1), "Red preview or blocked release cancels");

    std::printf("TEST SUMMARY: %d passed, %d failed\n", g_pass, g_fail);
    return g_fail == 0 ? 0 : 1;
}
