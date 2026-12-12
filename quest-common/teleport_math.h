#pragma once

#include <cmath>
#include <cstdint>

namespace comfort {

struct Vec3 {
    float x = 0.0f, y = 0.0f, z = 0.0f;

    Vec3 operator+(const Vec3& o) const { return {x + o.x, y + o.y, z + o.z}; }
    Vec3 operator-(const Vec3& o) const { return {x - o.x, y - o.y, z - o.z}; }
    Vec3 operator*(float s) const { return {x * s, y * s, z * s}; }

    float Dot(const Vec3& o) const { return x * o.x + y * o.y + z * o.z; }
    float SqrLen() const { return x * x + y * y + z * z; }
    float Len() const { return std::sqrt(SqrLen()); }
    Vec3 Normalized() const {
        float l = Len();
        return (l > 1e-5f) ? Vec3{x / l, y / l, z / l} : Vec3{0, 0, 0};
    }
    bool IsFinite() const {
        return std::isfinite(x) && std::isfinite(y) && std::isfinite(z);
    }
};

struct RayHit {
    bool hit = false;
    Vec3 point{};
    Vec3 normal{};
    float distance = 0.0f;
    bool stable_surface = true; // false if dynamic loose prop or living actor
};

struct LandingResult {
    bool valid = false;
    Vec3 point{};
    const char* reason = "no ground";
    bool is_ledge_or_climb = false;

    // Recheck moving obstacles on release, but never jump to an unpreviewed
    // floor or the far end of a free-mode ray when a nearby surface disappears.
    bool MatchesPreview(const LandingResult& preview) const {
        return valid && preview.valid && (point - preview.point).SqrLen() <= 0.5f * 0.5f;
    }
};

// All solver inputs/outputs are in METERS in Y-up canonical space,
// so Unity (Y-up m) and UE4 (Z-up cm) share the exact same verified logic.
struct PhysicsCallbacks {
    void* ctx = nullptr;
    bool (*raycast)(void* ctx, Vec3 origin, Vec3 dir_norm, float max_dist, bool skip_actors, RayHit& out_hit) = nullptr;
    bool (*space_clear)(void* ctx, Vec3 foot_point, float eye_height_m) = nullptr;
};

class TeleportSolver {
public:
    static constexpr int kMaxArcPoints = 64;
    static constexpr float kMinWalkableNormalY = 0.48f; // ~61 deg, covers steep stairs & ramps
    static constexpr float kMinMoveDist = 0.18f;
    static constexpr float kLiftMeters = 0.02f;

    float max_range = 15.0f;
    float max_rise = 12.0f;  // Allows one-shot teleport up tall 2-3 story staircases & ladders!
    float max_drop = 12.0f;

    bool InRange(Vec3 pt, Vec3 foot) const {
        if (!pt.IsFinite() || !foot.IsFinite()) return false;
        Vec3 d = pt - foot;
        float horiz = std::sqrt(d.x * d.x + d.z * d.z);
        return horiz <= max_range && d.y <= max_rise && d.y >= -max_drop && d.SqrLen() >= kMinMoveDist * kMinMoveDist;
    }

    LandingResult Validate(const PhysicsCallbacks& phys, Vec3 point, Vec3 foot, float eye_height) const {
        LandingResult res{};
        res.point = point;
        res.reason = "range";
        if (!InRange(point, foot)) return res;

        res.reason = "no supporting ground";
        RayHit support{};
        if (!phys.raycast(phys.ctx, {point.x, point.y + 0.30f, point.z}, {0, -1, 0}, 0.75f, false, support) ||
            !support.hit || !support.stable_surface || support.normal.y < kMinWalkableNormalY ||
            std::fabs(support.point.y - point.y) > 0.40f) {
            return res;
        }
        res.point = support.point;
        if (!InRange(res.point, foot)) {
            res.reason = "range";
            return res;
        }

        res.reason = "landing obstructed";
        if (phys.space_clear && !phys.space_clear(phys.ctx, res.point, eye_height)) {
            return res;
        }

        res.valid = true;
        res.reason = "ready";
        return res;
    }

    LandingResult ResolveWithNudge(const PhysicsCallbacks& phys, Vec3 point, Vec3 aim_dir, Vec3 foot, float eye_height) const {
        LandingResult res = Validate(phys, point, foot, eye_height);
        if (res.valid || (res.reason && res.reason[0] != 'l')) return res;

        Vec3 fwd = Vec3{aim_dir.x, 0.0f, aim_dir.z}.Normalized();
        if (fwd.SqrLen() < 0.25f) fwd = {0, 0, 1};
        Vec3 right = {fwd.z, 0.0f, -fwd.x};
        const float offsets[2] = {0.25f, 0.45f};
        const Vec3 dirs[4] = {fwd, right, right * -1.0f, fwd * -1.0f};

        for (float off : offsets) {
            for (const Vec3& d : dirs) {
                LandingResult cand = Validate(phys, point + d * off, foot, eye_height);
                if (cand.valid) {
                    cand.reason = "ready (edge adjusted)";
                    return cand;
                }
            }
        }
        return res;
    }

    // Build a smooth rising stereo VR arc from hand origin straight to a stair-top or ladder-top landing
    static void BuildClimbArc(Vec3 origin, Vec3 target, Vec3* out_points, int& out_count) {
        constexpr int kSteps = 16;
        float apex_y = ((origin.y > target.y) ? origin.y : target.y) + 0.75f;
        Vec3 ctrl{
            (origin.x + target.x) * 0.5f,
            apex_y,
            (origin.z + target.z) * 0.5f
        };
        out_count = kSteps + 1;
        for (int i = 0; i <= kSteps; ++i) {
            float t = static_cast<float>(i) / static_cast<float>(kSteps);
            float u = 1.0f - t;
            out_points[i] = origin * (u * u) + ctrl * (2.0f * u * t) + target * (t * t);
        }
    }

    static Vec3 RotateY(Vec3 v, float rad) {
        float c = std::cos(rad), s = std::sin(rad);
        return {v.x * c + v.z * s, v.y, -v.x * s + v.z * c};
    }

    // One-shot Staircase Top Climber:
    // Given an initial step/tread `start_pt` on an ascending staircase or stair-ramp,
    // march forward climbing consecutive rising treads until we reach the flat top landing
    // so aiming at ANY part of a staircase teleports straight to the top in ONE shot!
    // Gentle terrain slopes (<15 deg) are NOT hijacked when `from_riser` is false.
    bool ClimbStairsToTop(const PhysicsCallbacks& phys, Vec3 start_pt, Vec3 fwd,
                          Vec3 foot, float eye_height, bool from_riser, LandingResult& out) const {
        Vec3 hfwd = Vec3{fwd.x, 0.0f, fwd.z}.Normalized();
        if (hfwd.SqrLen() < 0.25f) return false;

        Vec3 cur = start_pt;
        LandingResult best{};
        int rising_steps = from_riser ? 1 : 0;
        int flat_steps = 0;

        if (from_riser && start_pt.y > foot.y + 0.06f) {
            LandingResult init_v = ResolveWithNudge(phys, start_pt, hfwd, foot, eye_height);
            if (init_v.valid) best = init_v;
        }

        const float step_dist = 0.48f;
        const float min_rise_step = from_riser ? 0.07f : 0.13f; // >= ~15 deg for ramp/tread auto-climb
        const float steer_angles[3] = {0.0f, 0.36f, -0.36f};    // 0 deg, +/-20 deg handrail avoidance

        for (int s = 0; s < 30; ++s) {
            bool found_step = false;
            RayHit tread{};
            Vec3 chosen_dir = hfwd;

            for (float ang : steer_angles) {
                Vec3 try_dir = (ang == 0.0f) ? hfwd : RotateY(hfwd, ang);
                Vec3 probe_base = cur + try_dir * step_dist;
                Vec3 delta = probe_base - foot;
                if (std::sqrt(delta.x * delta.x + delta.z * delta.z) > max_range) continue;

                // Chest-level wall check (stops cleanly at landing wall / switchback turn)
                RayHit wall_hit{};
                if (phys.raycast(phys.ctx, {cur.x, cur.y + 1.05f, cur.z}, try_dir, step_dist + 0.12f, false, wall_hit) &&
                    wall_hit.hit) {
                    continue;
                }

                float probe_top = cur.y + 0.85f;
                if (probe_top > foot.y + max_rise + 0.20f) continue;

                RayHit cand_tread{};
                if (!phys.raycast(phys.ctx, {probe_base.x, probe_top, probe_base.z}, {0, -1, 0}, 1.05f, false, cand_tread) ||
                    !cand_tread.hit || cand_tread.distance < 0.02f ||
                    !cand_tread.stable_surface || cand_tread.normal.y < kMinWalkableNormalY) {
                    continue;
                }

                float dy = cand_tread.point.y - cur.y;
                if (dy < -0.08f || dy > 0.65f) continue;
                // Only steer off-axis if it's actually continuing up stairs (avoid wandering sideways on flat floor)
                if (ang != 0.0f && dy < min_rise_step) continue;

                tread = cand_tread;
                chosen_dir = try_dir;
                found_step = true;
                break;
            }

            if (!found_step) break;

            float dy = tread.point.y - cur.y;
            if (dy >= min_rise_step && dy <= 0.65f) {
                cur = tread.point;
                hfwd = chosen_dir;
                ++rising_steps;
                flat_steps = 0;
                LandingResult cand = ResolveWithNudge(phys, cur, hfwd, foot, eye_height);
                if (cand.valid) best = cand;
            } else if (dy > -0.08f && dy < min_rise_step) {
                // Reached flat surface: if we haven't climbed a staircase yet, abort (this is normal ground/gentle hill!)
                bool enough_climb = from_riser ? (rising_steps >= 1)
                                               : (rising_steps >= 2 || (cur.y - start_pt.y) >= 0.30f);
                if (!enough_climb) return false;

                cur = tread.point;
                ++flat_steps;
                LandingResult cand = ResolveWithNudge(phys, cur, hfwd, foot, eye_height);
                if (cand.valid) best = cand;
                if (flat_steps >= 2) break; // Safely seated on the top landing!
            } else {
                break;
            }
        }

        bool climbed_enough = from_riser ? (rising_steps >= 2 && best.point.y >= foot.y + 0.30f)
                                         : (rising_steps >= 2 && best.point.y >= start_pt.y + 0.28f);
        if (best.valid && climbed_enough) {
            best.reason = "ready (stair top)";
            best.is_ledge_or_climb = true;
            out = best;
            return true;
        }
        return false;
    }

    // One-shot Ladder / Climbable Wall / Ledge Top Search (up to +12m!):
    // Probes shaft ceiling in front of the wall first so we NEVER teleport through an indoor roof,
    // then finds the TOP walkable landing platform of the ladder / wall / staircase!
    // When `allow_tall_climb` is false (player aiming sharply downward near furniture/counters),
    // only low curbs/multi-step staircases are climbed so bar counters/tables are never mis-triggered!
    bool TryStairOrLedgeAssist(const PhysicsCallbacks& phys, const RayHit& face, Vec3 aim_dir,
                               Vec3 foot, float eye_height, LandingResult& out,
                               bool allow_tall_climb = true) const {
        if (!face.hit || !face.stable_surface) return false;
        if (face.normal.y < -0.35f) return false; // underside of ceiling

        Vec3 fwd = Vec3{aim_dir.x, 0.0f, aim_dir.z}.Normalized();
        Vec3 inward = Vec3{-face.normal.x, 0.0f, -face.normal.z}.Normalized();
        if (fwd.SqrLen() < 0.25f) {
            if (inward.SqrLen() < 0.25f) return false;
            fwd = inward;
        }
        // Prefer staircase centerline perpendicular to riser when aiming diagonally at stairs
        Vec3 stair_dir = (inward.SqrLen() > 0.25f && inward.Dot(fwd) > 0.35f) ? inward : fwd;

        // Step 1: Check if this vertical hit is a STAIR RISER (a flat tread +0.04m..+0.65m just past it).
        // If so, climb the ENTIRE staircase straight to the top landing in one shot!
        const float riser_depths[2] = {0.25f, 0.48f};
        for (float depth : riser_depths) {
            Vec3 probe = {face.point.x + stair_dir.x * depth, face.point.y + 0.70f, face.point.z + stair_dir.z * depth};
            RayHit tread{};
            if (phys.raycast(phys.ctx, probe, {0, -1, 0}, 0.75f, false, tread) &&
                tread.hit && tread.distance >= 0.02f &&
                tread.stable_surface && tread.normal.y >= kMinWalkableNormalY &&
                tread.point.y >= face.point.y + 0.04f) {
                if (ClimbStairsToTop(phys, tread.point, stair_dir, foot, eye_height, true, out)) {
                    return true;
                }
                // Single step/curb/table: when aiming downward near furniture, only step onto low curbs (<=0.55m)!
                float rise_above_foot = tread.point.y - foot.y;
                if (allow_tall_climb || rise_above_foot <= 0.55f) {
                    LandingResult single_step = ResolveWithNudge(phys, tread.point, stair_dir, foot, eye_height);
                    if (single_step.valid) {
                        single_step.reason = (rise_above_foot <= 0.55f) ? "ready (stair assist)" : "ready (ledge assist)";
                        single_step.is_ledge_or_climb = true;
                        out = single_step;
                        return true;
                    }
                }
            }
        }

        if (!allow_tall_climb) return false;

        // Step 2: Tall Ladder / Climbable Wall / High Ledge top search (up to +12.0m!)
        // Measure open vertical shaft clearance just in front of the wall so we don't jump onto a closed roof!
        float max_y = foot.y + max_rise;
        float local_max_y = face.point.y + max_rise;
        if (max_y > local_max_y) max_y = local_max_y;

        Vec3 out_n = (inward.SqrLen() > 0.25f) ? (inward * -1.0f) : (fwd * -1.0f);
        Vec3 shaft_origin = {face.point.x + out_n.x * 0.38f, face.point.y + 0.10f, face.point.z + out_n.z * 0.38f};
        float shaft_span = max_y - shaft_origin.y + 0.50f;
        if (shaft_span > 0.30f) {
            RayHit ceil_hit{};
            if (phys.raycast(phys.ctx, shaft_origin, {0, 1, 0}, shaft_span, false, ceil_hit) && ceil_hit.hit) {
                float ceil_cap = ceil_hit.point.y - 0.10f;
                if (ceil_cap < max_y) max_y = ceil_cap;
            }
        }
        if (max_y <= face.point.y + 0.15f) return false;

        // Probe from TOP down in bands (so tall ladders snap directly to their TOP platform,
        // while recessed balconies/overhangs are still caught if upper band starts inside wall).
        Vec3 probe_dirs[2] = {stair_dir, fwd};
        const float ledge_depths[4] = {0.45f, 0.80f, 1.20f, 0.25f};
        const float span = max_y - face.point.y;
        const int bands = (span > 4.0f) ? 5 : 2;

        for (int b = 0; b < bands; ++b) {
            float frac = 1.0f - (static_cast<float>(b) / static_cast<float>(bands)) * 0.80f;
            float start_y = face.point.y + span * frac; // Strictly <= max_y (never pokes through ceiling!)
            float cast_dist = start_y - face.point.y;
            if (cast_dist < 0.25f) continue;

            for (int d_idx = 0; d_idx < 2; ++d_idx) {
                const Vec3& pdir = probe_dirs[d_idx];
                if (d_idx == 1 && pdir.Dot(stair_dir) > 0.92f) continue;

                for (float depth : ledge_depths) {
                    Vec3 probe = {face.point.x + pdir.x * depth, start_y, face.point.z + pdir.z * depth};
                    RayHit top{};
                    if (!phys.raycast(phys.ctx, probe, {0, -1, 0}, cast_dist, false, top)) continue;
                    if (!top.hit || top.distance < 0.02f || !top.stable_surface || top.normal.y < kMinWalkableNormalY) continue;
                    if (top.point.y < face.point.y + 0.08f) continue;

                    LandingResult cand = ResolveWithNudge(phys, top.point, pdir, foot, eye_height);
                    if (cand.valid) {
                        cand.reason = "ready (ladder/climb top)";
                        cand.is_ledge_or_climb = true;
                        out = cand;
                        return true;
                    }
                }
            }
        }
        return false;
    }

    // Direct climb-to-top fallback when player is ALREADY grabbing a ladder/wall:
    // Even if aiming straight ahead/up at the wall in front of them, finds the top platform directly above!
    bool TryDirectClimbTop(const PhysicsCallbacks& phys, Vec3 origin, Vec3 dir, Vec3 foot,
                           float eye_height, LandingResult& out) const {
        Vec3 hdir = Vec3{dir.x, 0.0f, dir.z}.Normalized();
        if (hdir.SqrLen() < 0.25f) return false;
        RayHit wall{};
        if (phys.raycast(phys.ctx, origin, hdir, 2.5f, true, wall) && wall.hit) {
            return TryStairOrLedgeAssist(phys, wall, hdir, foot, eye_height, out, true);
        }
        return false;
    }

    LandingResult AimNormal(const PhysicsCallbacks& phys, Vec3 origin, Vec3 dir,
                            Vec3 foot, float eye_height,
                            Vec3* out_points, int& out_count, bool currently_climbing = false) const {
        out_count = 1;
        out_points[0] = origin;
        LandingResult invalid{};
        invalid.point = origin;
        invalid.reason = "no ground";
        if (!origin.IsFinite() || !dir.IsFinite() || dir.SqrLen() < 0.25f) return invalid;

        Vec3 ndir = dir.Normalized();
        // Stronger launch speed when aiming upward so upper floors, stairs, and tall ladders are easy to aim at!
        float launch_speed = (ndir.y > 0.20f) ? 13.5f : 10.5f;
        Vec3 vel = ndir * launch_speed;
        const float dt = 0.045f;
        Vec3 prev = origin;

        for (int i = 1; i < kMaxArcPoints; ++i) {
            float t = i * dt;
            Vec3 next = {
                origin.x + vel.x * t,
                origin.y + vel.y * t - 4.905f * t * t,
                origin.z + vel.z * t
            };
            Vec3 seg = next - prev;
            float seg_len = seg.Len();
            if (seg_len < 1e-4f) continue;

            RayHit hit{};
            if (phys.raycast(phys.ctx, prev, seg * (1.0f / seg_len), seg_len, true, hit) && hit.hit) {
                out_points[out_count++] = hit.point;
                LandingResult res{};
                bool allow_tall_climb = (ndir.y >= -0.22f) || currently_climbing;
                if (hit.stable_surface && hit.normal.y >= kMinWalkableNormalY) {
                    // Check if we hit an ascending staircase tread/ramp while aiming forward/up:
                    // if so, ride it all the way to the top landing in ONE shot!
                    Vec3 climb_dir = ndir;
                    if (hit.normal.y < 0.96f) {
                        Vec3 up_slope = Vec3{-hit.normal.x, 0.0f, -hit.normal.z}.Normalized();
                        Vec3 haim = Vec3{ndir.x, 0.0f, ndir.z}.Normalized();
                        if (up_slope.SqrLen() > 0.25f && up_slope.Dot(haim) > 0.35f) {
                            climb_dir = up_slope;
                        }
                    }
                    if (ndir.y > -0.25f && hit.point.y >= foot.y - 0.15f &&
                        ClimbStairsToTop(phys, hit.point, climb_dir, foot, eye_height, false, res)) {
                        BuildClimbArc(origin, res.point, out_points, out_count);
                        return res;
                    }
                    res = ResolveWithNudge(phys, hit.point, ndir, foot, eye_height);
                } else if (!TryStairOrLedgeAssist(phys, hit, ndir, foot, eye_height, res, allow_tall_climb)) {
                    res.valid = false;
                    res.point = hit.point;
                    res.reason = "no walkable surface";
                }
                if (res.valid) {
                    if (res.is_ledge_or_climb) {
                        BuildClimbArc(origin, res.point, out_points, out_count);
                    } else {
                        out_points[out_count - 1] = res.point;
                    }
                }
                return res;
            }

            out_points[out_count++] = next;
            invalid.point = next;
            float horiz = std::sqrt((next.x - foot.x) * (next.x - foot.x) +
                                    (next.z - foot.z) * (next.z - foot.z));
            if (horiz > max_range || next.y < foot.y - max_drop - 0.5f) break;
            prev = next;
        }

        // If player is mid-climb and aimed into open sky/over edge, try finding top of wall in front of them
        if (currently_climbing) {
            LandingResult climb_top{};
            if (TryDirectClimbTop(phys, origin, ndir, foot, eye_height, climb_top)) {
                BuildClimbArc(origin, climb_top.point, out_points, out_count);
                return climb_top;
            }
        }
        return invalid;
    }

    LandingResult AimFree(const PhysicsCallbacks& phys, Vec3 origin, Vec3 dir,
                          Vec3 foot, float free_dist,
                          Vec3* out_points, int& out_count) const {
        out_count = 1;
        out_points[0] = origin;
        LandingResult res{};
        res.point = origin;
        res.reason = "invalid aim";
        if (!origin.IsFinite() || !dir.IsFinite() || !foot.IsFinite() || dir.SqrLen() < 0.25f) return res;

        if (free_dist < 2.0f) free_dist = 2.0f;
        if (free_dist > 100.0f) free_dist = 100.0f;
        Vec3 ndir = dir.Normalized();
        RayHit hit{};
        if (phys.raycast(phys.ctx, origin, ndir, free_dist, true, hit) && hit.hit) {
            if (hit.normal.y < 0.5f) {
                res.point = hit.point + hit.normal * 0.35f;
            } else {
                res.point = hit.point;
            }
        } else {
            res.point = origin + ndir * free_dist;
        }
        out_points[out_count++] = res.point;
        res.valid = (res.point - foot).SqrLen() >= 0.04f;
        res.reason = res.valid ? "ready (free teleport)" : "too close";
        return res;
    }
};

} // namespace comfort
