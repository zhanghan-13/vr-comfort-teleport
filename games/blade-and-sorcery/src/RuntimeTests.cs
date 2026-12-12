using System;
using UnityEngine;
using UnityEngine.SceneManagement;

namespace ComfortTeleport
{
    // Explicit test mode only. The isolated physics scene never changes the player's level.
    internal static class RuntimeTests
    {
        public static int Run(bool renderTest = true)
        {
            Scene testScene = SceneManager.CreateScene("ComfortTeleport_AutomatedTests", new CreateSceneParameters(LocalPhysicsMode.Physics3D));
            GameObject root = new GameObject("CTTestRoot");
            SceneManager.MoveGameObjectToScene(root, testScene);
            PhysicsScene physics = testScene.GetPhysicsScene();
            int passed = 0, failed = 0;
            try
            {
                var geometry = new TeleportGeometry(physics, ~0, c => c.name == "OwnWeapon",
                    c => c.name == "Actor", c => c.name == "LooseItem" ||
                    (c.attachedRigidbody && !c.attachedRigidbody.isKinematic && c.name != "FixedItem"));
                GameObject floor = Box(root, "Floor", new Vector3(0, -0.5f, 0), new Vector3(40, 1, 40));
                Action sync = () => { Physics.SyncTransforms(); physics.Simulate(0.02f); };
                Action<bool, string> check = (ok, name) => {
                    if (ok) passed++; else failed++;
                    Debug.Log("[ComfortTeleport TEST] " + (ok ? "PASS " : "FAIL ") + name);
                };
                Vector3 foot = Vector3.zero, head = new Vector3(0, 1.7f, 0), dest = new Vector3(0, 0, 4);
                Func<Vector3, Landing> validate = p => geometry.Validate(p, foot, head, 0.30f, 1.85f);
                Vector3[] points = new Vector3[64]; int count;
                sync();
                check(validate(dest).Valid, "open flat ground");
                check(validate(new Vector3(0, 0, 11.5f)).Valid, "ground beyond old 8m range now allowed");
                check(!validate(new Vector3(0, 0, 12.1f)).Valid, "maximum horizontal range remains bounded");
                check(validate(new Vector3(0, 0, 0.3f)).Valid, "small 30cm reposition allowed");
                check(!validate(new Vector3(0, 0, 0.1f)).Valid, "tiny accidental displacement rejected");
                check(!validate(new Vector3(float.NaN, 0, 3)).Valid &&
                    !validate(new Vector3(0, float.PositiveInfinity, 3)).Valid, "non-finite targets rejected");
                GameObject obstacle = Box(root, "Wall", new Vector3(0, 1.5f, 2), new Vector3(3, 3, 0.1f)); sync();
                check(validate(dest).Valid, "no body-width transit veto between valid landings");
                UnityEngine.Object.DestroyImmediate(obstacle); sync();
                obstacle = Box(root, "Ceiling", new Vector3(0, 1.5f, 4), new Vector3(2, 0.2f, 2)); sync();
                check(!validate(dest).Valid, "low ceiling still rejected");
                UnityEngine.Object.DestroyImmediate(obstacle); sync();
                obstacle = Box(root, "Actor", new Vector3(0, 0.9f, 4), new Vector3(0.4f, 1.8f, 0.4f)); sync();
                check(!validate(dest).Valid, "enemy occupying landing center still rejected");
                UnityEngine.Object.DestroyImmediate(obstacle); sync();
                obstacle = Box(root, "LooseItem", new Vector3(0, 0.35f, 4), new Vector3(2, 0.7f, 2)); sync();
                check(!validate(new Vector3(0, 0.7f, 4)).Valid, "loose item cannot be supporting floor");
                UnityEngine.Object.DestroyImmediate(obstacle); sync();
                obstacle = Box(root, "Step", new Vector3(0, 0.2f, 4), new Vector3(3, 0.4f, 2)); sync();
                check(validate(new Vector3(0, 0.4f, 3.05f)).Valid, "step edge no longer needs five level foot supports");
                UnityEngine.Object.DestroyImmediate(obstacle); sync();
                Landing aimed = geometry.Aim(new Vector3(0, 1.2f, 0.2f), Vector3.forward, foot, head, 0.3f, 1.85f, points, out count);
                check(aimed.Valid && count > 2 && Vector3.Distance(points[count - 1], aimed.Point) < 0.001f,
                    "arc and displayed endpoint match landing");
                obstacle = Box(root, "Wall", new Vector3(0, 1.2f, 0.1f), new Vector3(2, 2.4f, 0.05f)); sync();
                aimed = geometry.Aim(new Vector3(0, 1.2f, 0.3f), Vector3.forward, foot, head, 0.3f, 1.85f, points, out count);
                check(aimed.Valid, "hand reaching around terrain is not vetoed by head-to-hand ray");
                UnityEngine.Object.DestroyImmediate(obstacle);
                floor.transform.localScale = new Vector3(0.12f, 1, 14); sync();
                check(validate(dest).Valid, "narrow ledge with central foot support allowed");
                check(!validate(new Vector3(1, 0, 4)).Valid, "unsupported air beside ledge remains invalid");
                floor.transform.localScale = new Vector3(40, 1, 40); sync();
                obstacle = Box(root, "ShoulderOverlap", new Vector3(0.24f, 0.9f, 4), new Vector3(0.12f, 1.8f, 1)); sync();
                check(validate(dest).Valid, "minor shoulder and body overlap allowed");
                obstacle.transform.position = new Vector3(0, 1.7f, 4); sync();
                check(!validate(dest).Valid, "head inside solid object still rejected");
                UnityEngine.Object.DestroyImmediate(obstacle); sync();
                obstacle = Box(root, "OwnWeapon", new Vector3(0, 1.4f, 4), new Vector3(0.2f, 0.2f, 0.2f)); sync();
                check(validate(dest).Valid, "own held equipment does not block landing queries");
                UnityEngine.Object.DestroyImmediate(obstacle); sync();

                obstacle = Box(root, "ClimbingPlatform", new Vector3(0, 1, 4), new Vector3(3, 2, 2)); sync();
                check(validate(new Vector3(0, 2, 4)).Valid, "two-meter climb above old rise cap allowed");
                aimed = geometry.Aim(new Vector3(0, 1.2f, 0.2f), Vector3.forward, foot, head, 0.3f, 1.85f, points, out count);
                check(aimed.Valid && Mathf.Abs(aimed.Point.y - 2f) < 0.02f && aimed.Reason == "ready (ledge assist)",
                    "aim at vertical platform face resolves upward to its top");
                check(aimed.Valid && Vector3.Distance(points[count - 1], aimed.Point) < 0.001f,
                    "ledge assistance displays actual upper landing");
                GameObject roof = Box(root, "IndoorCeiling", new Vector3(0, 3f, 3), new Vector3(6, 0.2f, 8)); sync();
                aimed = geometry.Aim(new Vector3(0, 1.2f, 0.2f), Vector3.forward, foot, head, 0.3f, 1.85f, points, out count);
                check(!aimed.Valid, "ledge assist cannot jump through a low ceiling onto the roof");
                roof.transform.position = new Vector3(0, 4.1f, 3); sync();
                aimed = geometry.Aim(new Vector3(0, 1.2f, 0.2f), Vector3.forward, foot, head, 0.3f, 1.85f, points, out count);
                check(aimed.Valid && Mathf.Abs(aimed.Point.y - 2f) < 0.02f,
                    "ledge assist finds the platform below a ceiling with enough headroom");
                UnityEngine.Object.DestroyImmediate(roof); sync();
                aimed = geometry.Aim(new Vector3(0, 1.9f, 2.99f), Vector3.forward, foot, head, 0.3f, 1.85f, points, out count);
                check(aimed.Valid && Mathf.Abs(aimed.Point.y - 2f) < 0.02f,
                    "hand touching ledge can aim up onto it");
                obstacle.transform.position = new Vector3(0, 2, 4);
                obstacle.transform.localScale = new Vector3(3, 4, 2); sync();
                aimed = geometry.Aim(new Vector3(0, 1.2f, 0.2f), Vector3.forward, foot, head, 0.3f, 1.85f, points, out count);
                check(aimed.Valid && Mathf.Abs(aimed.Point.y - 4f) < 0.02f, "four-meter platform ascent assisted");
                check(validate(new Vector3(0, 4, 4)).Valid, "four-meter rise valid");
                obstacle.transform.position = new Vector3(0, 2.6f, 4);
                obstacle.transform.localScale = new Vector3(3, 5.2f, 2); sync();
                check(!validate(new Vector3(0, 5.2f, 4)).Valid, "rise above five meters rejected");
                aimed = geometry.Aim(new Vector3(0, 1.2f, 0.2f), Vector3.forward, foot, head, 0.3f, 1.85f, points, out count);
                check(!aimed.Valid, "ledge assist cannot invent a floor above a tall wall");
                UnityEngine.Object.DestroyImmediate(obstacle); sync();
                check(geometry.Validate(dest, new Vector3(0, 6, 0), new Vector3(0, 7.7f, 0), 0.3f, 1.85f).Valid,
                    "six-meter descent allowed");
                check(!geometry.Validate(dest, new Vector3(0, 8.2f, 0), new Vector3(0, 9.9f, 0), 0.3f, 1.85f).Valid,
                    "descent above eight meters rejected");

                obstacle = Box(root, "Slope", new Vector3(0, 0.5f, 4), new Vector3(3, 0.2f, 3));
                obstacle.transform.rotation = Quaternion.Euler(55, 0, 0); sync();
                check(validate(new Vector3(0, 0.5f + 0.1f / Mathf.Cos(55 * Mathf.Deg2Rad), 4)).Valid,
                    "55-degree rock slope allowed");
                obstacle.transform.rotation = Quaternion.Euler(65, 0, 0); sync();
                check(!validate(new Vector3(0, 0.5f + 0.1f / Mathf.Cos(65 * Mathf.Deg2Rad), 4)).Valid,
                    "near-vertical slope cannot be a floor");
                UnityEngine.Object.DestroyImmediate(obstacle); sync();
                obstacle = Box(root, "DynamicPlatform", new Vector3(0, 0.35f, 4), new Vector3(2, 0.7f, 2));
                var body = obstacle.AddComponent<Rigidbody>(); body.useGravity = false; sync();
                check(!validate(new Vector3(0, 0.7f, 4)).Valid, "moving physics prop rejected as support");
                obstacle.name = "FixedItem"; sync();
                check(validate(new Vector3(0, 0.7f, 4)).Valid, "game world-attached climbable support permitted");
                UnityEngine.Object.DestroyImmediate(obstacle); sync();

                obstacle = Box(root, "SmallOverhang", new Vector3(0, 1.7f, 4), new Vector3(0.2f, 0.2f, 0.2f)); sync();
                aimed = geometry.Aim(new Vector3(0, 0.6f, 4), Vector3.down, foot, head, 0.3f, 1.85f, points, out count);
                check(aimed.Valid && aimed.Reason == "ready (edge adjusted)" &&
                    Vector3.Distance(aimed.Point, dest) <= 0.46f && Vector3.Distance(points[count - 1], aimed.Point) < 0.001f,
                    "small local landing adjustment escapes head obstruction and updates marker");
                UnityEngine.Object.DestroyImmediate(obstacle); sync();
                check(validate(dest).Valid, "destination initially valid");
                obstacle = Box(root, "MovingBlock", dest + Vector3.up, Vector3.one); sync();
                check(!validate(dest).Valid, "release-time recheck detects newly occupied center");
                UnityEngine.Object.DestroyImmediate(obstacle); sync();
                floor.SetActive(false); sync();
                aimed = geometry.Aim(new Vector3(0, 1.2f, 0.2f), Vector3.forward, foot, head, 0.3f, 1.85f, points, out count);
                check(!aimed.Valid && count <= points.Length, "void has no destination and arc stays bounded");
                aimed = geometry.AimFree(new Vector3(0, 1.2f, 0.2f), Vector3.forward, foot, 20, points, out count);
                check(aimed.Valid && Mathf.Abs(aimed.Point.z - 20.2f) < 0.01f,
                    "free mode permits an unsupported airborne destination");
                aimed = geometry.AimFree(new Vector3(0, 1.2f, 0.2f), Vector3.up, foot, 20, points, out count);
                check(aimed.Valid && aimed.Point.y > 20f, "free mode removes normal vertical-rise restriction");
                aimed = geometry.AimFree(new Vector3(0, 1.2f, 0.2f), Vector3.down, foot, 50, points, out count);
                check(aimed.Valid && aimed.Point.y < -40f, "free mode removes normal drop restriction");
                aimed = geometry.AimFree(new Vector3(0, 1.2f, 0.2f), Vector3.forward, foot, 100, points, out count);
                check(aimed.Valid && Mathf.Abs(aimed.Point.z - 100.2f) < 0.01f,
                    "free distance option changes the actual destination");
                obstacle = Box(root, "FreeWall", new Vector3(0, 2, 4), new Vector3(3, 4, 0.2f)); sync();
                aimed = geometry.AimFree(new Vector3(0, 1.2f, 0.2f), Vector3.forward, foot, 20, points, out count);
                check(aimed.Valid && Mathf.Abs(aimed.Point.z - 3.9f) < 0.01f &&
                    Vector3.Distance(points[count - 1], aimed.Point) < 0.001f,
                    "free mode accepts vertical wall hit without floor or head clearance");
                Landing preview = aimed;
                UnityEngine.Object.DestroyImmediate(obstacle); sync();
                aimed = geometry.AimFree(new Vector3(0, 1.2f, 0.2f), Vector3.forward, foot, 20, points, out count);
                check(aimed.Valid && !aimed.MatchesPreview(preview),
                    "a disappearing wall cannot turn a 4m preview into a 20m teleport");
                preview = aimed;
                preview.Point += Vector3.right * 0.1f;
                check(aimed.MatchesPreview(preview), "minor hand motion on release is accepted");
                preview.Valid = false;
                check(!aimed.MatchesPreview(preview) && !preview.MatchesPreview(aimed), "red preview or blocked release cancels");
                aimed = geometry.AimFree(new Vector3(0, 1.2f, 0.2f), new Vector3(float.NaN, 0, 0), foot, 20, points, out count);
                check(!aimed.Valid, "free mode still rejects invalid tracking data");

                var waterGeometry = new TeleportGeometry(physics, ~0, null, c => c.name == "Actor", null,
                    p => Mathf.Abs(p.x) < 10f && p.z < 10f ? (float?)1.4f : null);
                aimed = waterGeometry.AimSwimming(new Vector3(0, 1.2f, 0), Vector3.forward, foot, head, 0.3f, 1.85f, points, out count);
                check(aimed.Valid && aimed.Reason == "ready (swimming)" && Mathf.Abs(aimed.Point.y) < 0.001f &&
                    Mathf.Abs(aimed.Point.z - 6f) < 0.001f, "water teleport works without seabed and preserves immersion depth");
                obstacle = Box(root, "ShallowSeabed", new Vector3(0, -0.1f, 6), new Vector3(3, 1, 2)); sync();
                aimed = waterGeometry.AimSwimming(new Vector3(0, 1.2f, 0), Vector3.forward, foot, head, 0.3f, 1.85f, points, out count);
                check(aimed.Valid && Mathf.Abs(aimed.Point.y - 0.4f) < 0.01f,
                    "swimming into shallow water snaps feet above rising seabed");
                UnityEngine.Object.DestroyImmediate(obstacle); sync();
                aimed = waterGeometry.AimSwimming(new Vector3(0, 1.2f, 0), new Vector3(0, -0.3f, 1), foot, head, 0.3f, 1.85f, points, out count);
                check(aimed.Valid && aimed.Point.y < -1f, "water teleport can descend while submerged");
                aimed = waterGeometry.AimSwimming(new Vector3(9, 1.2f, 0), Vector3.right, new Vector3(9, 0, 0),
                    new Vector3(9, 1.7f, 0), 0.3f, 1.85f, points, out count);
                check(!aimed.Valid, "normal water teleport rejects destinations outside actual water");
                aimed = waterGeometry.AimSwimming(new Vector3(0, 1.2f, 0), Vector3.up, foot, head, 0.3f, 1.85f, points, out count);
                check(!aimed.Valid, "normal water teleport cannot turn into unsupported air flight");
                obstacle = Box(root, "SubmergedHeadBlock", new Vector3(0, 1.7f, 6), new Vector3(1, 0.3f, 1)); sync();
                aimed = waterGeometry.AimSwimming(new Vector3(0, 1.2f, 0), Vector3.forward, foot, head, 0.3f, 1.85f, points, out count);
                check(!aimed.Valid, "water destination still protects head from obstacles");
                UnityEngine.Object.DestroyImmediate(obstacle); sync();
                obstacle = Box(root, "Shore", new Vector3(0, 1, 4), new Vector3(3, 2, 2)); sync();
                aimed = waterGeometry.AimSwimming(new Vector3(0, 1.2f, 0), Vector3.forward, foot, head, 0.3f, 1.85f, points, out count);
                check(aimed.Valid && Mathf.Abs(aimed.Point.y - 2f) < 0.02f,
                    "swimming teleport can resolve a shore face onto dry land");
                UnityEngine.Object.DestroyImmediate(obstacle); sync();
                aimed = geometry.AimSwimming(new Vector3(0, 1.2f, 0), Vector3.forward, foot, head, 0.3f, 1.85f, points, out count);
                check(!aimed.Valid, "water teleport never assumes every map has water");
                floor.SetActive(true); sync();
                if (renderTest) using (var visual = new AimVisual())
                {
                    visual.Show(points, 2, new Landing { Valid = true, Point = dest }, 0.3f);
                    visual.Hide();
                    check(true, "aim shader and renderer creation");
                }
            }
            catch (Exception error)
            {
                failed++;
                Debug.LogError("[ComfortTeleport TEST] Exception " + error);
            }
            finally
            {
                UnityEngine.Object.DestroyImmediate(root);
                SceneManager.UnloadSceneAsync(testScene);
                Debug.Log("[ComfortTeleport TEST] RESULT passed=" + passed + " failed=" + failed);
            }
            return failed;
        }

        private static GameObject Box(GameObject root, string name, Vector3 center, Vector3 scale)
        {
            GameObject go = new GameObject(name);
            go.transform.SetParent(root.transform, false);
            go.transform.position = center;
            go.transform.localScale = scale;
            go.AddComponent<BoxCollider>();
            return go;
        }
    }
}
