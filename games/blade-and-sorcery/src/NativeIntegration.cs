using System;
using System.Collections;
using ThunderRoad;
using UnityEngine;

namespace ComfortTeleport
{
    internal static class NativeIntegration
    {
        public static bool Running { get; private set; }
        public static Vector3 AimOrigin, AimDirection;
        private static bool completed;
        private static int passed, failed;
        private static Item weapon;

        public static void Prepare()
        {
            // Only the disposable sandbox test character: bypass physical calibration prompts.
            if (Player.characterData?.mode?.id == "Sandbox" &&
                !Player.characterData.calibration.calibrated)
            {
                Player.characterData.calibration.height = 1.75f;
                Player.characterData.calibration.calibrated = true;
                Debug.Log("[ComfortTeleport INTEGRATION] Calibrated disposable sandbox test character");
            }
        }

        public static bool Tick(ComfortTeleportScript script)
        {
            if (Running) return true;
            if (completed || LevelManager.state != LevelManager.State.Loaded || !GameManager.initialized) return false;
            if (!Level.current || !string.Equals(Level.current.data.id, "Arena", StringComparison.OrdinalIgnoreCase)) return false;
            if (!string.Equals(Player.characterData?.mode?.id, "Sandbox", StringComparison.OrdinalIgnoreCase))
            {
                completed = true;
                Debug.LogError("[ComfortTeleport INTEGRATION] Refused: automated player tests require Arena + Sandbox.");
                return false;
            }
            Running = true;
            GameManager.local.StartCoroutine(RunSafely(script));
            return true;
        }

        private static IEnumerator RunSafely(ComfortTeleportScript script)
        {
            IEnumerator run = Run(script);
            while (true)
            {
                bool more;
                try { more = run.MoveNext(); }
                catch (Exception error)
                {
                    failed++;
                    Debug.LogError("[ComfortTeleport INTEGRATION] " + error);
                    break;
                }
                if (!more) break;
                yield return run.Current;
            }
            completed = true; Running = false;
            Debug.Log("[ComfortTeleport INTEGRATION] RESULT passed=" + passed + " failed=" + failed);
            yield return new WaitForSecondsRealtime(1f);
            GameManager.local.QuitGame();
        }

        private static void Check(bool ok, string name)
        {
            if (ok) passed++; else failed++;
            Debug.Log("[ComfortTeleport INTEGRATION] " + (ok ? "PASS " : "FAIL ") + name);
        }

        private static IEnumerator Run(ComfortTeleportScript script)
        {
            Player p = Player.local;
            Vector3 originalPosition = p.transform.position;
            Quaternion originalRotation = p.transform.rotation;
            int oldFps = Application.targetFrameRate;
            int oldMode = TeleportSettings.Movement;
            Application.targetFrameRate = 30;
            yield return new WaitForSecondsRealtime(1f);
            try
            {
                TeleportSettings.Movement = (int)MovementMode.NormalTeleport;
                var hmd = UnityEngine.XR.InputDevices.GetDeviceAtXRNode(UnityEngine.XR.XRNode.Head);
                var left = UnityEngine.XR.InputDevices.GetDeviceAtXRNode(UnityEngine.XR.XRNode.LeftHand);
                Debug.Log("[ComfortTeleport INTEGRATION] Simulated stick and aim; loader=" + PlayerControl.loader +
                    " hmd=" + hmd.name + " userPresence=" + PlayerControl.userPresence + " leftDevice=" + left.isValid);
                Debug.Log("[ComfortTeleport INTEGRATION] Player root=" + p.transform.position + " head=" + p.head.transform.position);
                script.DiagnosticInput(Vector2.zero, false);
                script.DiagnosticInput(Vector2.zero);
                bool found = FindAim(script, p);
                Check(found, "find safe real Arena landing");
                if (!found) yield break;
                for (int warmup = 0; warmup < 10; warmup++) script.DiagnosticAim(AimOrigin, AimDirection);
                var timer = System.Diagnostics.Stopwatch.StartNew();
                for (int sample = 0; sample < 120; sample++) script.DiagnosticAim(AimOrigin, AimDirection);
                timer.Stop();
                double aimMilliseconds = timer.Elapsed.TotalMilliseconds / 120;
                Debug.Log("[ComfortTeleport INTEGRATION] Aim evaluation average ms=" + aimMilliseconds.ToString("F3"));
                Check(aimMilliseconds < 2.0, "aim computation under 2 ms in real Arena");
                Vector3 before = p.transform.position;
                float timeScale = Time.timeScale;
                script.DiagnosticInput(Vector2.up);
                Check(p.locomotion.moveDirection.sqrMagnitude < 0.0001f && !PlayerControl.local.moveEnabled,
                    "left stick intercepted before smooth locomotion");
                Check((p.transform.position - before).sqrMagnitude < 0.001f, "holding aim does not move player");
                Check(Mathf.Approximately(Time.timeScale, timeScale), "aim leaves combat time unchanged");
                if (Array.Exists(Environment.GetCommandLineArgs(), a => a == "-comfortteleport-preview"))
                {
                    p.head.transform.rotation = Quaternion.LookRotation(Vector3.ProjectOnPlane(AimDirection, Vector3.up));
                    Debug.Log("[ComfortTeleport INTEGRATION] PREVIEW ready for visual inspection");
                    float untilPreview = Time.realtimeSinceStartup + 45f;
                    while (Time.realtimeSinceStartup < untilPreview)
                    {
                        script.DiagnosticInput(Vector2.up);
                        yield return null;
                    }
                }
                yield return new WaitForSecondsRealtime(0.15f);
                Landing target = script.Preview;
                float yaw = p.head.transform.eulerAngles.y;
                script.DiagnosticInput(Vector2.zero);
                Physics.SyncTransforms();
                Vector3 landed = new Vector3(p.head.transform.position.x, p.transform.position.y, p.head.transform.position.z);
                Check(target.Valid && Vector3.Distance(landed, target.Point + Vector3.up * TeleportGeometry.Lift) < 0.08f,
                    "release teleports actual player to validated destination");
                Check(Mathf.Abs(Mathf.DeltaAngle(yaw, p.head.transform.eulerAngles.y)) < 0.5f, "heading preserved");
                Check(p.locomotion.physicBody.velocity.sqrMagnitude < 0.01f, "arrival velocity cleared");
                Vector3 single = p.transform.position;
                script.DiagnosticInput(Vector2.zero);
                Check(Vector3.Distance(single, p.transform.position) < 0.001f, "neutral cannot repeat teleport");
                yield return new WaitForSecondsRealtime(0.3f);

                ItemData itemData = Catalog.GetData<ItemData>("DaggerCommon", false);
                if (itemData == null)
                {
                    foreach (ItemData data in Catalog.GetDataList<ItemData>())
                        if (data.id.IndexOf("Dagger", StringComparison.OrdinalIgnoreCase) >= 0) { itemData = data; break; }
                }
                Check(itemData != null, "native weapon catalog available");
                if (itemData != null)
                {
                    itemData.SpawnAsync(item => weapon = item, p.handRight.transform.position, Quaternion.identity, pooled: false);
                    float until = Time.realtimeSinceStartup + 15f;
                    while (!weapon && Time.realtimeSinceStartup < until) yield return null;
                    Check(weapon != null, "spawn native weapon");
                    if (weapon)
                    {
                        p.creature.handRight.Grab(weapon.mainHandleRight, true);
                        Physics.SyncTransforms();
                        Check(p.creature.handRight.grabbedHandle?.item == weapon, "weapon held before teleport");
                        bool armedTarget = FindAim(script, p);
                        Check(armedTarget, "aim with held weapon");
                        if (armedTarget)
                        {
                            script.DiagnosticInput(Vector2.zero);
                            script.DiagnosticInput(Vector2.up);
                            yield return new WaitForSecondsRealtime(0.15f);
                            Vector3 localWeapon = p.transform.InverseTransformPoint(weapon.transform.position);
                            script.DiagnosticInput(Vector2.zero);
                            Physics.SyncTransforms();
                            Check(p.creature.handRight.grabbedHandle?.item == weapon, "weapon remains held after teleport");
                            Check(Vector3.Distance(localWeapon, p.transform.InverseTransformPoint(weapon.transform.position)) < 0.12f,
                                "weapon follows player without world-space jump relative to hand");
                            Check(weapon.physicBody.velocity.sqrMagnitude < 0.01f && weapon.physicBody.angularVelocity.sqrMagnitude < 0.01f,
                                "weapon velocity cleared after teleport");
                        }
                    }
                }
                yield return new WaitForSecondsRealtime(0.3f);
                if (FindAim(script, p))
                {
                    // Start with an invalid preview, then recover tracking on the release frame.
                    Vector3 direction = AimDirection;
                    AimDirection = Vector3.zero;
                    script.DiagnosticInput(Vector2.zero);
                    script.DiagnosticInput(Vector2.up);
                    bool invalid = !script.Preview.Valid;
                    yield return new WaitForSecondsRealtime(0.15f);
                    AimDirection = direction;
                    Vector3 start = p.transform.position;
                    script.DiagnosticInput(Vector2.zero);
                    Check(invalid && script.Preview.Valid && Vector3.Distance(start, p.transform.position) < 0.001f,
                        "tracking recovery on release cannot teleport to an unseen destination");
                    yield return new WaitForSecondsRealtime(0.3f);
                    script.DiagnosticInput(Vector2.zero);
                    script.DiagnosticInput(Vector2.up);
                    yield return new WaitForSecondsRealtime(0.15f);
                    start = p.transform.position;
                    script.DiagnosticInput(Vector2.down);
                    script.DiagnosticInput(Vector2.zero);
                    Check(Vector3.Distance(start, p.transform.position) < 0.001f, "pulling back cancels in Arena");
                    script.DiagnosticInput(Vector2.zero);
                    script.DiagnosticInput(Vector2.up);
                    Vector3 pos = p.transform.position;
                    script.DiagnosticInput(Vector2.up, false);
                    script.DiagnosticInput(Vector2.zero);
                    Check(Vector3.Distance(pos, p.transform.position) < 0.001f, "loss of permission during aim cancels without teleport");
                }
                else Check(false, "find a valid landing for cancellation tests");
            }
            finally
            {
                script.DiagnosticInput(Vector2.zero, false);
                if (weapon)
                {
                    if (p.creature.handRight.grabbedHandle?.item == weapon) p.creature.handRight.UnGrab(false);
                    weapon.Despawn();
                }
                p.Teleport(originalPosition, originalRotation, false, false);
                TeleportSettings.Movement = oldMode;
                Application.targetFrameRate = oldFps;
                completed = true; Running = false;
            }
        }

        private static bool FindAim(ComfortTeleportScript script, Player p)
        {
            Vector3 head = p.head.transform.position;
            Vector3 origin = head - Vector3.up * 0.25f;
            for (int angle = 0; angle < 360; angle += 30)
            {
                Vector3 direction = Quaternion.Euler(15f, angle, 0) * Vector3.forward;
                if (script.DiagnosticAim(origin, direction).Valid) return true;
            }
            return false;
        }
    }
}
