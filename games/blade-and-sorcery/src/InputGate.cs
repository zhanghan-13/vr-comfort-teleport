using System;

namespace ComfortTeleport
{
    // Pure input state machine: reconnects, menus and cancelled aims require neutral first.
    public enum StickAction { None, Begin, Aim, Release, Cancel }

    public sealed class InputGate
    {
        public bool Aiming { get; private set; }
        private bool armed;
        private double beganAt;
        private double lastSample;
        private double cooldownUntil;

        public void Reset()
        {
            Aiming = false;
            armed = false;
        }

        public StickAction Step(float x, float y, double now, bool allowed)
        {
            if (!allowed || float.IsNaN(x) || float.IsNaN(y) || float.IsInfinity(x) || float.IsInfinity(y) ||
                double.IsNaN(now) || double.IsInfinity(now) || (Aiming && (now < lastSample || now - lastSample > 0.5)))
            {
                bool wasAiming = Aiming;
                Reset();
                return wasAiming ? StickAction.Cancel : StickAction.None;
            }
            lastSample = now;
            bool neutral = x * x + y * y <= 0.25f * 0.25f;
            if (Aiming)
            {
                if (y < -0.55f)
                {
                    Reset();
                    return StickAction.Cancel;
                }
                if (neutral)
                {
                    Aiming = false;
                    armed = false;
                    cooldownUntil = now + 0.25;
                    return now - beganAt >= 0.10 ? StickAction.Release : StickAction.Cancel;
                }
                return StickAction.Aim;
            }
            if (neutral) armed = true;
            if (armed && now >= cooldownUntil && y >= 0.65f && Math.Abs(x) <= 0.6f)
            {
                Aiming = true;
                beganAt = now;
                return StickAction.Begin;
            }
            return StickAction.None;
        }
    }
}
