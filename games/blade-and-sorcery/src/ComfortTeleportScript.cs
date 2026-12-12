using System;
using System.Collections.Generic;
using ThunderRoad;
using UnityEngine;

namespace ComfortTeleport
{
    public sealed class ComfortTeleportScript : ThunderScript
    {
        private readonly InputGate gate = new InputGate();
        private readonly MovementPolicy movement = new MovementPolicy();
        private readonly Vector3[] arcPoints = new Vector3[64];
        private readonly HashSet<Collider> own = new HashSet<Collider>();
        private readonly List<Collider> weaponColliders = new List<Collider>();
        private Player player;
        private Creature creature;
        private PlayerControl control;
        private Item leftItem, rightItem;
        private bool ownsMoveFlag, previousMoveEnabled;
        private TeleportGeometry geometry;
        private AimVisual visual;
        private Landing landing;
        private float nextErrorTime;
        private string lastReason;
        private bool selfTestRequested, selfTestDone;
        private bool faulted;
        private float lastSwimmingAt = float.NegativeInfinity;

        public override void ScriptLoaded(ModManager.ModData modData)
        {
            base.ScriptLoaded(modData);
            string[] args = Environment.GetCommandLineArgs();
            selfTestRequested = Array.Exists(args, a => a == "-comfortteleport-selftest") &&
                HasArgument(args, "-level", "Arena") && HasArgument(args, "-gamemode", "Sandbox");
            Debug.Log("[ComfortTeleport] 0.3.0 loaded: native Mod Options + movement modes + swimming. Left stick FORWARD = aim; CENTER = teleport; BACK = cancel.");
        }

        private static bool HasArgument(string[] args, string key, string expected)
        {
            int i = Array.FindIndex(args, a => string.Equals(a, key, StringComparison.OrdinalIgnoreCase));
            return i >= 0 && i + 1 < args.Length && string.Equals(args[i + 1], expected, StringComparison.OrdinalIgnoreCase);
        }

        public override void ScriptUpdate()
        {
            if (faulted) return;
            try
            {
                if (selfTestRequested && !selfTestDone && Time.realtimeSinceStartup > 5f)
                {
                    selfTestDone = true;
                    RuntimeTests.Run();
                    OptionTests.Run();
                }
                if (selfTestRequested) NativeIntegration.Prepare();
                AttachPlayer();
                if (!player || !creature || !control) return;
                if (selfTestRequested && NativeIntegration.Tick(this)) return;
                Vector2 stick = PlayerControl.GetHand(Side.Left).JoystickAxis;
                SyncMovementPolicy(stick);
                ProcessStick(stick, movement.Teleporting && CanAim());
            }
            catch (Exception error)
            {
                faulted = true;
                Detach();
                if (Time.realtimeSinceStartup >= nextErrorTime)
                {
                    Debug.LogError("[ComfortTeleport] " + error);
                    nextErrorTime = Time.realtimeSinceStartup + 5f;
                }
            }
        }

        private void ProcessStick(Vector2 stick, bool allowed)
        {
                StickAction action = gate.Step(stick.x, stick.y, Time.realtimeSinceStartup, allowed);
                if (action == StickAction.Begin)
                    Debug.Log("[ComfortTeleport] Aim started");
                if (action == StickAction.Begin || action == StickAction.Aim)
                    UpdateAim();
                else if (action == StickAction.Release)
                {
                    Landing preview = landing;
                    UpdateAim();
                    if (landing.MatchesPreview(preview)) Teleport();
                    else Debug.Log("[ComfortTeleport] Rejected: " + (landing.Valid ? "target changed" : landing.Reason));
                    Hide();
                }
                else if (action == StickAction.Cancel || !allowed) Hide();
        }

        internal Landing Preview => landing;

        internal Landing DiagnosticAim(Vector3 origin, Vector3 direction)
        {
            if (!selfTestRequested || !NativeIntegration.Running) throw new InvalidOperationException("Test mode required");
            NativeIntegration.AimOrigin = origin;
            NativeIntegration.AimDirection = direction;
            UpdateAim();
            return landing;
        }

        internal void DiagnosticInput(Vector2 axis, bool allowed = true)
        {
            if (!selfTestRequested || !NativeIntegration.Running) throw new InvalidOperationException("Test mode required");
            control.Move(Side.Left, axis);
            SyncMovementPolicy(axis);
            ProcessStick(PlayerControl.GetHand(Side.Left).JoystickAxis, allowed && movement.Teleporting);
        }

        private void AttachPlayer()
        {
            Player next = Player.local;
            Creature nextCreature = next ? next.creature : null;
            PlayerControl nextControl = PlayerControl.local;
            if (player == next && creature == nextCreature && control == nextControl) return;
            Detach();
            player = next; creature = nextCreature; control = nextControl;
            if (!player || !creature || !control) return;
            control.OnJoystickMoveEvent += OnJoystick;
            foreach (Collider c in player.GetComponentsInChildren<Collider>(true)) own.Add(c);
            foreach (Collider c in creature.GetComponentsInChildren<Collider>(true)) own.Add(c);
            geometry = new TeleportGeometry(Physics.defaultPhysicsScene, Physics.DefaultRaycastLayers,
                IgnoreCollider, IsActor, IsUnstableFloor, WaterHeight);
            visual = new AimVisual();
            SyncMovementPolicy(PlayerControl.GetHand(Side.Left).JoystickAxis);
            Debug.Log("[ComfortTeleport] Ready on " + (Level.current?.data?.id ?? "unknown") +
                "; controller=" + PlayerControl.controller + "; loader=" + PlayerControl.loader);
        }

        private void OnJoystick(PlayerControl.Hand hand, Vector2 axis)
        {
            // This executes before native PlayerControl.Move tests moveEnabled.
            if (hand.side == Side.Left) SyncMovementPolicy(axis);
        }

        private bool GameplayReady()
        {
            return player && creature && control && player.head && player.handLeft && player.locomotion &&
                !creature.isKilled && PlayerControl.moveActive && Level.current &&
                LevelManager.state == LevelManager.State.Loaded &&
                Level.current.data.id.IndexOf("Character", StringComparison.OrdinalIgnoreCase) < 0 &&
                Level.current.data.id.IndexOf("MainMenu", StringComparison.OrdinalIgnoreCase) < 0;
        }

        private void SyncMovementPolicy(Vector2 axis)
        {
            if (!control || !creature) return;
            bool rawSwimming = creature.isSwimming || creature.eyesUnderwater;
            if (rawSwimming) lastSwimmingAt = Time.realtimeSinceStartup;
            bool swimming = rawSwimming || Time.realtimeSinceStartup - lastSwimmingAt < 0.35f;
            bool climbing = (creature.handLeft?.climb != null && creature.handLeft.climb.isGripping) ||
                (creature.handRight?.climb != null && creature.handRight.climb.isGripping) ||
                (creature.handLeft?.grabbedHandle?.item && creature.handLeft.grabbedHandle.item.worldAttached) ||
                (creature.handRight?.grabbedHandle?.item && creature.handRight.grabbedHandle.item.worldAttached);
            movement.Update((MovementMode)TeleportSettings.Movement, (SwimmingMode)TeleportSettings.Swimming,
                swimming, climbing, GameplayReady(), axis.x, axis.y, TeleportSettings.Revision);
            if (movement.Changed)
            {
                gate.Reset(); Hide();
                Debug.Log("[ComfortTeleport] Movement: " + movement.Route + "; neutral stick required after change");
            }
            if (movement.SuppressWalking)
            {
                if (!ownsMoveFlag) { previousMoveEnabled = control.moveEnabled; ownsMoveFlag = true; }
                control.moveEnabled = false;
                if (player && player.locomotion) player.locomotion.MoveStop();
            }
            else ReleaseWalking();
        }

        private void ReleaseWalking()
        {
            if (!ownsMoveFlag) return;
            if (control && !control.moveEnabled) control.moveEnabled = previousMoveEnabled;
            ownsMoveFlag = false;
            if (player && player.locomotion) player.locomotion.MoveStop();
        }

        private bool CanAim()
        {
            if (!GameplayReady() ||
                !PlayerControl.inputLoaded || !PlayerControl.userPresence || PlayerControl.systemMenuActive ||
                TimeManager.isPaused || Time.timeScale <= 0f || !Level.current || LevelManager.state != LevelManager.State.Loaded ||
                Level.current.data.id.IndexOf("Character", StringComparison.OrdinalIgnoreCase) >= 0 ||
                Level.current.data.id.IndexOf("MainMenu", StringComparison.OrdinalIgnoreCase) >= 0) return false;
            if ((Pointer.left && Pointer.left.isPointingUI) || (Pointer.right && Pointer.right.isPointingUI)) return false;
            if (UIPlayerMenu.instance && UIPlayerMenu.instance.IsShownToPlayer) return false;
            var device = UnityEngine.XR.InputDevices.GetDeviceAtXRNode(UnityEngine.XR.XRNode.LeftHand);
            bool tracked;
            if (!device.isValid || (device.TryGetFeatureValue(UnityEngine.XR.CommonUsages.isTracked, out tracked) && !tracked)) return false;
            if (PlayerControl.GetHand(Side.Left).alternateUsePressed || PlayerControl.GetHand(Side.Right).alternateUsePressed) return false;
            // Native Player.Teleport releases climbing grips through UnGrabForTeleport.
            return true;
        }

        private static float? WaterHeight(Vector3 point)
        {
            float height;
            if (Water.exist && Water.current && Water.current.IsPositionAffected(point) &&
                Water.current.TryGetWaterHeight(point, out height)) return height;
            return null;
        }

        private bool IgnoreCollider(Collider c)
        {
            if (own.Contains(c) || weaponColliders.Contains(c)) return true;
            if (player && c.transform.IsChildOf(player.transform)) return true;
            if (creature && c.transform.IsChildOf(creature.transform)) return true;
            RagdollPart part = c.GetComponentInParent<RagdollPart>();
            return part && part.ragdoll && part.ragdoll.creature == creature;
        }

        private static bool IsActor(Collider c)
        {
            return c.GetComponentInParent<Creature>() || c.GetComponentInParent<RagdollPart>();
        }

        private static bool IsUnstableFloor(Collider c)
        {
            if (IsActor(c)) return true;
            Item item = c.GetComponentInParent<Item>();
            if (item && item.worldAttached) return false;
            if (item) return !c.attachedRigidbody || !c.attachedRigidbody.isKinematic;
            return c.attachedRigidbody && !c.attachedRigidbody.isKinematic;
        }

        private void RefreshWeapons()
        {
            Item left = creature.handLeft?.grabbedHandle?.item;
            Item right = creature.handRight?.grabbedHandle?.item;
            if (left == leftItem && right == rightItem) return;
            leftItem = left; rightItem = right;
            weaponColliders.Clear();
            // Fixed handles can belong to the platform being climbed. Keep that terrain
            // visible to landing queries instead of treating it as a carried weapon.
            if (left && !left.worldAttached) weaponColliders.AddRange(left.GetComponentsInChildren<Collider>());
            if (right && right != left && !right.worldAttached) weaponColliders.AddRange(right.GetComponentsInChildren<Collider>());
        }

        private Vector3 Foot()
        {
            Vector3 head = player.head.transform.position;
            return new Vector3(head.x, player.transform.position.y, head.z);
        }

        private void UpdateAim()
        {
            RefreshWeapons();
            Transform pointer = Pointer.left ? Pointer.left.transform : player.handLeft.transform;
            Vector3 head = player.head.transform.position;
            Vector3 foot = Foot();
            float radius = Mathf.Max(0.28f, player.locomotion.capsuleCollider.radius + 0.04f);
            float height = Mathf.Clamp(head.y - foot.y + 0.15f, 1.2f, 2.4f);
            int count;
            Vector3 origin = selfTestRequested && NativeIntegration.Running ? NativeIntegration.AimOrigin : pointer.position;
            Vector3 direction = selfTestRequested && NativeIntegration.Running ? NativeIntegration.AimDirection : pointer.forward;
            if (movement.Route == MovementRoute.FreeTeleport)
                landing = geometry.AimFree(origin, direction, foot, TeleportSettings.FreeDistance, arcPoints, out count);
            else if (movement.Route == MovementRoute.WaterTeleport)
                landing = geometry.AimSwimming(origin, direction, foot, head, radius, height, arcPoints, out count);
            else
                landing = geometry.Aim(origin, direction, foot, head, radius, height, arcPoints, out count);
            visual.Show(arcPoints, count, landing, radius);
            if (landing.Reason != lastReason)
            {
                lastReason = landing.Reason;
                Debug.Log("[ComfortTeleport] Aim: " + lastReason);
            }
        }

        private void Teleport()
        {
            Vector3 start = Foot();
            Vector3 destination = landing.Point + Vector3.up * TeleportGeometry.Lift;
            Quaternion headYaw = Quaternion.Euler(0f, player.head.transform.eulerAngles.y, 0f);
            // Native API handles rig/head offset, unpenetration, held items, IK and teleport events.
            player.Teleport(destination, headYaw, false, true);
            StopWeaponVelocity(leftItem);
            if (rightItem != leftItem) StopWeaponVelocity(rightItem);
            player.locomotion.MoveStop();
            PlayerControl.GetHand(Side.Left).HapticShort(0.25f);
            Debug.Log("[ComfortTeleport] Teleported " + start.ToString("F2") + " -> " + Foot().ToString("F2"));
        }

        private static void StopWeaponVelocity(Item item)
        {
            if (!item || item.worldAttached) return;
            item.physicBody.velocity = Vector3.zero;
            item.physicBody.angularVelocity = Vector3.zero;
        }

        private void Hide()
        {
            if (visual != null) visual.Hide();
        }

        private void Detach()
        {
            if (control)
            {
                control.OnJoystickMoveEvent -= OnJoystick;
            }
            ReleaseWalking();
            movement.Reset();
            lastSwimmingAt = float.NegativeInfinity;
            gate.Reset();
            if (visual != null) visual.Dispose();
            visual = null;
            own.Clear(); weaponColliders.Clear(); leftItem = null; rightItem = null;
            player = null; creature = null; control = null;
        }

        public override void ScriptDisable() { Detach(); }
        public override void ScriptUnload() { Detach(); }
    }

    internal sealed class AimVisual : IDisposable
    {
        private readonly GameObject root;
        private readonly Material material;
        private readonly LineRenderer arc, ring;
        private readonly Vector3[] ringPoints = new Vector3[49];

        public AimVisual()
        {
            Shader shader = Shader.Find("Universal Render Pipeline/Particles/Unlit") ??
                Shader.Find("Universal Render Pipeline/Unlit") ?? Shader.Find("Sprites/Default") ?? Shader.Find("Unlit/Color");
            if (!shader) throw new InvalidOperationException("No suitable aim-line shader available");
            material = new Material(shader);
            material.color = Color.white;
            material.SetColor("_BaseColor", Color.white);
            root = new GameObject("ComfortTeleport_Aim");
            UnityEngine.Object.DontDestroyOnLoad(root);
            arc = MakeLine("Arc", 0.018f);
            ring = MakeLine("LandingRing", 0.028f);
            Hide();
            Debug.Log("[ComfortTeleport] Aim shader: " + shader.name);
        }

        private LineRenderer MakeLine(string name, float width)
        {
            GameObject go = new GameObject(name);
            go.layer = 2;
            go.transform.SetParent(root.transform, false);
            LineRenderer line = go.AddComponent<LineRenderer>();
            line.sharedMaterial = material;
            line.useWorldSpace = true;
            line.startWidth = line.endWidth = width;
            line.numCapVertices = 4;
            line.shadowCastingMode = UnityEngine.Rendering.ShadowCastingMode.Off;
            line.receiveShadows = false;
            return line;
        }

        public void Show(Vector3[] points, int count, Landing landing, float radius)
        {
            root.SetActive(true);
            Color color = landing.Valid ? new Color(0.1f, 1f, 0.45f, 1f) : new Color(1f, 0.2f, 0.12f, 1f);
            material.SetColor("_BaseColor", color);
            material.color = color;
            arc.startColor = arc.endColor = color;
            arc.positionCount = count;
            for (int i = 0; i < count; i++) arc.SetPosition(i, points[i]);
            ring.enabled = count > 1;
            for (int i = 0; i < ringPoints.Length; i++)
            {
                float angle = i * Mathf.PI * 2f / (ringPoints.Length - 1);
                ringPoints[i] = landing.Point + new Vector3(Mathf.Cos(angle) * radius, 0.035f, Mathf.Sin(angle) * radius);
            }
            ring.startColor = ring.endColor = color;
            ring.positionCount = ringPoints.Length;
            ring.SetPositions(ringPoints);
        }
        public void Hide() { if (root) root.SetActive(false); }
        public void Dispose()
        {
            if (root) UnityEngine.Object.Destroy(root);
            if (material) UnityEngine.Object.Destroy(material);
        }
    }
}
