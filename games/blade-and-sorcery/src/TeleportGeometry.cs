using System;
using UnityEngine;

namespace ComfortTeleport
{
    public struct Landing
    {
        public bool Valid;
        public Vector3 Point;
        public string Reason;

        // Allow small hand movement, but reject an unseen floor or a suddenly unblocked long ray.
        public bool MatchesPreview(Landing preview) =>
            Valid && preview.Valid && (Point - preview.Point).sqrMagnitude <= 0.5f * 0.5f;
    }

    public sealed class TeleportGeometry
    {
        public const float MaxRange = 12f;
        public const float MaxRise = 5f;
        public const float MaxDrop = 8f;
        public const float Lift = 0.015f;
        private readonly PhysicsScene scene;
        private readonly int mask;
        private readonly Func<Collider, bool> ignore;
        private readonly Func<Collider, bool> actor;
        private readonly Func<Collider, bool> unstableFloor;
        private readonly Func<Vector3, float?> waterHeight;
        private readonly RaycastHit[] hits = new RaycastHit[128];
        private readonly Collider[] overlaps = new Collider[128];
        private static readonly float[] LedgeDepths = { 0.45f, 0.7f, 0.25f };

        public TeleportGeometry(PhysicsScene scene, int mask, Func<Collider, bool> ignore,
            Func<Collider, bool> actor, Func<Collider, bool> unstableFloor, Func<Vector3, float?> waterHeight = null)
        {
            this.scene = scene; this.mask = mask; this.ignore = ignore;
            this.actor = actor; this.unstableFloor = unstableFloor;
            this.waterHeight = waterHeight;
        }

        private bool Skip(Collider c, bool skipActors)
        {
            return !c || !c.enabled || c.isTrigger || (ignore != null && ignore(c)) ||
                   (skipActors && actor != null && actor(c));
        }

        public bool Ray(Vector3 origin, Vector3 direction, float distance, bool skipActors,
            out RaycastHit nearest, out bool overflow)
        {
            nearest = default(RaycastHit);
            int count = scene.Raycast(origin, direction.normalized, hits, distance, mask, QueryTriggerInteraction.Ignore);
            overflow = count >= hits.Length;
            float best = float.PositiveInfinity;
            for (int i = 0; i < count; i++)
            {
                if (Skip(hits[i].collider, skipActors) || hits[i].distance >= best) continue;
                nearest = hits[i]; best = nearest.distance;
            }
            return !float.IsPositiveInfinity(best);
        }

        private bool SphereClear(Vector3 center, float radius)
        {
            int count = scene.OverlapSphere(center, radius, overlaps, mask, QueryTriggerInteraction.Ignore);
            if (count >= overlaps.Length) return false;
            for (int i = 0; i < count; i++) if (!Skip(overlaps[i], false)) return false;
            return true;
        }

        private bool LandingSpaceClear(Vector3 point, float eyeHeight)
        {
            Vector3 eyes = point + Vector3.up * (eyeHeight + Lift);
            RaycastHit hit; bool overflow;
            // Check a thin central column, allowing feet, shoulders and equipment
            // to overlap terrain near ledges or clutter without rejecting the landing.
            if (Ray(point + Vector3.up * 0.12f, Vector3.up, eyeHeight,
                false, out hit, out overflow) || overflow) return false;
            if (!SphereClear(eyes, 0.10f)) return false;
            Vector3 lower = point + Vector3.up * Mathf.Min(0.7f, eyeHeight * 0.5f);
            int count = scene.OverlapCapsule(lower, eyes, 0.10f, overlaps, mask, QueryTriggerInteraction.Ignore);
            if (count >= overlaps.Length) return false;
            for (int i = 0; i < count; i++) if (!Skip(overlaps[i], false)) return false;
            return true;
        }

        private bool StableFloor(RaycastHit hit)
        {
            if (!hit.collider || hit.normal.y < 0.5f || (actor != null && actor(hit.collider))) return false;
            // Game-specific predicate recognizes world-attached climbable items.
            return unstableFloor != null ? !unstableFloor(hit.collider) :
                (!hit.rigidbody || hit.rigidbody.isKinematic);
        }

        private static bool InRange(Vector3 point, Vector3 foot)
        {
            Vector3 delta = point - foot;
            return Finite(point) && Finite(foot) && new Vector2(delta.x, delta.z).magnitude <= MaxRange &&
                delta.y <= MaxRise && delta.y >= -MaxDrop && delta.sqrMagnitude >= 0.2f * 0.2f;
        }

        public Landing Validate(Vector3 point, Vector3 currentFoot, Vector3 head, float radius, float height)
        {
            Landing result = new Landing { Point = point, Reason = "range" };
            if (!Finite(head) || !InRange(point, currentFoot)) return result;
            result.Reason = "no supporting ground";
            RaycastHit support; bool overflow;
            if (!Ray(point + Vector3.up * 0.25f, Vector3.down, 0.65f, false, out support, out overflow) ||
                overflow || !StableFloor(support) || Mathf.Abs(support.point.y - point.y) > 0.35f) return result;
            result.Point = support.point;
            if (!InRange(result.Point, currentFoot)) { result.Reason = "range"; return result; }
            float eyeHeight = Mathf.Clamp(head.y - currentFoot.y, 0.5f, 2.6f);
            result.Reason = "landing obstructed";
            if (!LandingSpaceClear(result.Point, eyeHeight)) return result;
            result.Valid = true; result.Reason = "ready";
            return result;
        }

        private Landing ResolveLanding(Vector3 point, Vector3 direction, Vector3 foot, Vector3 head,
            float radius, float height)
        {
            Landing result = Validate(point, foot, head, radius, height);
            if (result.Valid || result.Reason != "landing obstructed") return result;
            Vector3 forward = new Vector3(direction.x, 0, direction.z).normalized;
            if (forward.sqrMagnitude < 0.5f) forward = Vector3.forward;
            Vector3 right = Vector3.Cross(Vector3.up, forward);
            // Any small adjustment is reflected in the visible landing marker.
            for (int distance = 1; distance <= 2; distance++)
            {
                float offset = distance == 1 ? 0.25f : 0.45f;
                for (int side = 0; side < 4; side++)
                {
                    Vector3 shift = side == 0 ? forward : side == 1 ? right : side == 2 ? -right : -forward;
                    Landing adjusted = Validate(point + shift * offset, foot, head, radius, height);
                    if (adjusted.Valid) { adjusted.Reason = "ready (edge adjusted)"; return adjusted; }
                }
            }
            return result;
        }

        private bool TryLedge(RaycastHit face, Vector3 direction, Vector3 foot, Vector3 head,
            float radius, float height, out Landing landing)
        {
            landing = default(Landing);
            if (face.normal.y < -0.2f || (unstableFloor != null && unstableFloor(face.collider))) return false;
            Vector3 forward = new Vector3(direction.x, 0, direction.z).normalized;
            if (forward.sqrMagnitude < 0.5f) return false;
            float ceiling = Mathf.Min(foot.y + MaxRise, face.point.y + 3.5f);
            // A top-down probe starting above an indoor ceiling would select the roof.
            // Limit it to the open shaft on the player's side of the ledge.
            Vector3 shaft = face.point + face.normal * 0.1f;
            float probeTop = ceiling + 0.15f;
            if (ceiling <= face.point.y || probeTop <= shaft.y) return false;
            RaycastHit overhead; bool shaftOverflow;
            if (Ray(shaft, Vector3.up, probeTop - shaft.y, false, out overhead, out shaftOverflow))
                probeTop = overhead.point.y - 0.02f;
            if (shaftOverflow || probeTop <= face.point.y) return false;
            foreach (float depth in LedgeDepths)
            {
                Vector3 probe = face.point + forward * depth;
                probe.y = probeTop;
                RaycastHit top; bool overflow;
                if (!Ray(probe, Vector3.down, probeTop - face.point.y, false, out top, out overflow) ||
                    overflow || !StableFloor(top) || top.point.y < face.point.y + 0.04f) continue;
                Landing candidate = ResolveLanding(top.point, direction, foot, head, radius, height);
                if (!candidate.Valid) continue;
                landing = candidate; landing.Reason = "ready (ledge assist)";
                return true;
            }
            return false;
        }

        public Landing Aim(Vector3 origin, Vector3 direction, Vector3 currentFoot, Vector3 head,
            float radius, float height, Vector3[] points, out int pointCount)
        {
            pointCount = 1; points[0] = origin;
            Landing invalid = new Landing { Point = origin, Reason = "no ground" };
            if (!Finite(origin) || !Finite(direction) || direction.sqrMagnitude < 0.5f) return invalid;
            // Touching a rock or reaching around an edge no longer disables aiming.
            Vector3 velocity = direction.normalized * 10f;
            const float step = 0.045f;
            Vector3 previous = origin;
            for (int i = 1; i < points.Length; i++)
            {
                float t = i * step;
                Vector3 next = origin + velocity * t + Vector3.down * (4.905f * t * t);
                Vector3 segment = next - previous;
                RaycastHit hit; bool overflow;
                bool found = Ray(previous, segment, segment.magnitude, true, out hit, out overflow);
                if (overflow) { invalid.Reason = "query capacity"; return invalid; }
                if (found)
                {
                    points[pointCount++] = hit.point;
                    Landing result;
                    if (StableFloor(hit)) result = ResolveLanding(hit.point, direction, currentFoot, head, radius, height);
                    else if (!TryLedge(hit, direction, currentFoot, head, radius, height, out result))
                        result = new Landing { Point = hit.point, Reason = "no walkable surface here" };
                    if (result.Valid) points[pointCount - 1] = result.Point;
                    return result;
                }
                points[pointCount++] = next;
                invalid.Point = next;
                if (new Vector2(next.x - currentFoot.x, next.z - currentFoot.z).magnitude > MaxRange ||
                    next.y < currentFoot.y - MaxDrop - 0.5f) break;
                previous = next;
            }
            return invalid;
        }

        public Landing AimFree(Vector3 origin, Vector3 direction, Vector3 foot, float distance,
            Vector3[] points, out int pointCount)
        {
            pointCount = 1; points[0] = origin;
            Landing result = new Landing { Point = origin, Reason = "invalid aim" };
            if (!Finite(origin) || !Finite(direction) || !Finite(foot) || direction.sqrMagnitude < 0.5f ||
                float.IsNaN(distance) || float.IsInfinity(distance)) return result;
            distance = Mathf.Clamp(distance, 2f, 200f);
            RaycastHit hit; bool overflow;
            bool found = Ray(origin, direction, distance, true, out hit, out overflow);
            result.Point = found ? hit.point : origin + direction.normalized * distance;
            points[pointCount++] = result.Point;
            // Free mode deliberately omits ground, slope, clearance and vertical limits.
            // Query overflow only affects which visible surface is selected, never validity.
            result.Valid = (result.Point - foot).sqrMagnitude >= 0.04f;
            result.Reason = result.Valid ? "ready (free teleport)" : "too close";
            return result;
        }

        public Landing AimSwimming(Vector3 origin, Vector3 direction, Vector3 foot, Vector3 head,
            float radius, float height, Vector3[] points, out int pointCount)
        {
            pointCount = 1; points[0] = origin;
            Landing result = new Landing { Point = origin, Reason = "no water or shore" };
            if (!Finite(origin) || !Finite(direction) || !Finite(foot) || !Finite(head) || direction.sqrMagnitude < 0.5f) return result;
            const float swimDistance = 6f;
            RaycastHit hit; bool overflow;
            if (Ray(origin, direction, swimDistance, true, out hit, out overflow))
            {
                if (StableFloor(hit)) result = ResolveLanding(hit.point, direction, foot, head, radius, height);
                else if (!TryLedge(hit, direction, foot, head, radius, height, out result))
                    result = new Landing { Point = hit.point, Reason = "shore obstructed" };
            }
            else if (!overflow)
            {
                // Horizontal aiming preserves immersion depth. Up/down aims change it.
                Vector3 point = origin + direction.normalized * swimDistance;
                point.y -= origin.y - foot.y;
                result.Point = point;
                float? surface = waterHeight != null ? waterHeight(point) : null;
                float eyeHeight = Mathf.Clamp(head.y - foot.y, 0.5f, 2.6f);
                if (surface.HasValue && !float.IsNaN(surface.Value) && !float.IsInfinity(surface.Value) &&
                    point.y + Mathf.Min(0.45f, eyeHeight * 0.4f) <= surface.Value + 0.05f && InRange(point, foot))
                {
                    // A shallow seabed can rise above the old foot depth. Snap onto it
                    // instead of rejecting a shoreline or placing feet below terrain.
                    float probeY = Mathf.Max(surface.Value + 0.25f, point.y + eyeHeight + 0.25f);
                    RaycastHit ground; bool groundOverflow;
                    bool groundFound = Ray(new Vector3(point.x, probeY, point.z), Vector3.down,
                        probeY - point.y + 0.35f, false, out ground, out groundOverflow);
                    if (groundOverflow) result.Reason = "query capacity";
                    else if (groundFound && StableFloor(ground) && ground.point.y > point.y + 0.05f &&
                        ground.point.y <= surface.Value + 0.05f)
                        result = ResolveLanding(ground.point, direction, foot, head, radius, height);
                    else
                    {
                        result.Reason = "water destination obstructed";
                        if (SphereClear(point + Vector3.up * 0.15f, 0.1f) && LandingSpaceClear(point, eyeHeight))
                        { result.Valid = true; result.Reason = "ready (swimming)"; }
                    }
                }
            }
            if (overflow) { result.Valid = false; result.Reason = "query capacity"; }
            points[pointCount++] = result.Point;
            return result;
        }

        private static bool Finite(Vector3 value)
        {
            return !(float.IsNaN(value.x) || float.IsNaN(value.y) || float.IsNaN(value.z) ||
                     float.IsInfinity(value.x) || float.IsInfinity(value.y) || float.IsInfinity(value.z));
        }
    }
}
