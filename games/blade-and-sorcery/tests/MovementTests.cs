using System;
using ComfortTeleport;

internal static class MovementTests
{
    private static int count;
    private static double time;
    private static readonly MovementPolicy policy = new MovementPolicy();
    private static readonly InputGate gate = new InputGate();
    private static StickAction Step(MovementMode mode, float y, bool swimming = false,
        SwimmingMode waterMode = SwimmingMode.NativeSwimming, bool climbing = false,
        bool gameplay = true, int revision = 0)
    {
        time += 0.4;
        policy.Update(mode, waterMode, swimming, climbing, gameplay, 0, y, revision);
        if (policy.Changed) gate.Reset();
        return gate.Step(0, y, time, policy.Teleporting);
    }
    private static void Check(bool ok, string name)
    {
        if (!ok) throw new Exception("FAIL: " + name);
        count++; Console.WriteLine("PASS: " + name);
    }
    public static void Main()
    {
        Step(MovementMode.NormalTeleport, 0);
        Check(Step(MovementMode.NormalTeleport, 1) == StickAction.Begin && policy.SuppressWalking,
            "normal mode owns stick and begins teleport aim");
        Check(Step(MovementMode.Smooth, 1) == StickAction.None && policy.SuppressWalking,
            "switching to smooth while aiming cancels teleport and waits for neutral");
        Check(Step(MovementMode.Smooth, 0) != StickAction.Release && !policy.SuppressWalking,
            "neutral after mode switch restores native movement without teleport");
        Check(Step(MovementMode.Smooth, 1) == StickAction.None && !policy.SuppressWalking,
            "subsequent forward stick remains native in smooth mode");
        Check(Step(MovementMode.FreeTeleport, 1) == StickAction.None && policy.SuppressWalking,
            "switching back to teleport with held stick cannot start aim");
        Step(MovementMode.FreeTeleport, 0);
        Check(Step(MovementMode.FreeTeleport, 1) == StickAction.Begin && policy.Route == MovementRoute.FreeTeleport,
            "free mode arms after a fresh neutral");
        Check(Step(MovementMode.FreeTeleport, 1, true) == StickAction.None && policy.SuppressWalking,
            "water entry cancels an active teleport without sudden smooth motion");
        Step(MovementMode.FreeTeleport, 0, true);
        Check(!policy.SuppressWalking && policy.Route == MovementRoute.Native,
            "neutral in water releases native swimming control");
        Check(Step(MovementMode.FreeTeleport, 1, true) == StickAction.None && !policy.SuppressWalking,
            "native swimming keeps receiving held stick input");
        Check(Step(MovementMode.FreeTeleport, 1, false) == StickAction.None && policy.SuppressWalking,
            "shore exit with held stick cannot accidentally teleport");
        Step(MovementMode.FreeTeleport, 0);
        Check(Step(MovementMode.FreeTeleport, 1) == StickAction.Begin,
            "shore exit restores selected free mode after neutral");
        Check(Step(MovementMode.NormalTeleport, 0, true, SwimmingMode.Teleport) == StickAction.None &&
            policy.Route == MovementRoute.WaterTeleport && policy.SuppressWalking,
            "optional underwater teleport replaces native horizontal swim input");
        Check(Step(MovementMode.NormalTeleport, 1, true, SwimmingMode.Teleport) == StickAction.Begin,
            "underwater teleport uses the ordinary hold-release gesture");
        Check(Step(MovementMode.NormalTeleport, 0, true, SwimmingMode.Teleport) == StickAction.Release,
            "underwater teleport releases once");
        Step(MovementMode.NormalTeleport, 0, true, SwimmingMode.NativeSwimming, true);
        Check(policy.Route == MovementRoute.NormalTeleport && policy.SuppressWalking,
            "gripping a shore ledge keeps climbing teleport available despite water state");
        Step(MovementMode.Smooth, 0, true, SwimmingMode.Teleport);
        Check(policy.Route == MovementRoute.Native && !policy.SuppressWalking,
            "smooth mode stays native even when swimming-teleport option is selected");
        Step(MovementMode.NormalTeleport, 0);
        Step(MovementMode.NormalTeleport, 1);
        Check(Step(MovementMode.NormalTeleport, 1, gameplay: false) == StickAction.None && !policy.SuppressWalking,
            "scene transition or death releases control and cancels aim");
        Check(Step(MovementMode.NormalTeleport, 1) == StickAction.None,
            "scene loaded with held stick requires new neutral");
        Step(MovementMode.FreeTeleport, 0);
        Step(MovementMode.FreeTeleport, 1);
        Check(Step(MovementMode.FreeTeleport, 0, revision: 1) != StickAction.Release,
            "changing range while aiming cannot commit a stale target");
        policy.Reset(); gate.Reset();
        Step(MovementMode.NormalTeleport, 1);
        Check(!gate.Aiming && policy.SuppressWalking, "detach and reattach do not inherit old aim");
        Console.WriteLine("Movement tests: " + count + "/" + count + " passed");
    }
}
