namespace ComfortTeleport
{
    public enum MovementMode { NormalTeleport, FreeTeleport, Smooth }
    public enum SwimmingMode { NativeSwimming, Teleport }
    public enum MovementRoute { Inactive, NormalTeleport, FreeTeleport, WaterTeleport, Native }

    // Shared by the synchronous joystick event and the frame update. A change of
    // environment or options discards the old aim and requires a fresh neutral stick.
    public sealed class MovementPolicy
    {
        private bool initialized, waitNativeNeutral;
        private int lastRevision;
        public MovementRoute Route { get; private set; }
        public bool Changed { get; private set; }
        public bool Teleporting => Route == MovementRoute.NormalTeleport ||
            Route == MovementRoute.FreeTeleport || Route == MovementRoute.WaterTeleport;
        public bool SuppressWalking => Teleporting || waitNativeNeutral;

        public void Update(MovementMode mode, SwimmingMode swimmingMode, bool swimming,
            bool climbing, bool gameplay, float x, float y, int settingsRevision)
        {
            MovementRoute next = !gameplay ? MovementRoute.Inactive :
                mode == MovementMode.Smooth ? MovementRoute.Native :
                swimming && !climbing && swimmingMode == SwimmingMode.NativeSwimming ? MovementRoute.Native :
                mode == MovementMode.FreeTeleport ? MovementRoute.FreeTeleport :
                swimming && !climbing ? MovementRoute.WaterTeleport : MovementRoute.NormalTeleport;
            Changed = !initialized || next != Route || lastRevision != settingsRevision;
            if (Changed)
            {
                waitNativeNeutral = next == MovementRoute.Native;
                Route = next;
                initialized = true;
                lastRevision = settingsRevision;
            }
            if (x * x + y * y <= 0.25f * 0.25f) waitNativeNeutral = false;
        }

        public void Reset()
        {
            initialized = false; waitNativeNeutral = false; Changed = false;
            Route = MovementRoute.Inactive;
        }
    }
}
