using System;
using ComfortTeleport;

public static class InputTests
{
    private static int count;
    private static void Check(bool condition, string name)
    {
        if (!condition) throw new Exception("FAIL: " + name);
        count++;
        Console.WriteLine("PASS: " + name);
    }
    public static void Main()
    {
        var gate = new InputGate();
        Check(gate.Step(0, 1, 0, true) == StickAction.None, "held during connection does not activate");
        gate.Step(0, 0, 0.1, true);
        Check(gate.Step(0, 1, 0.2, true) == StickAction.Begin, "neutral then forward starts aim");
        Check(gate.Step(0.3f, 0.4f, 0.3, true) == StickAction.Aim, "hysteresis keeps aim while held");
        Check(gate.Step(0, 0, 0.5, true) == StickAction.Release, "return to neutral releases exactly once");
        Check(gate.Step(0, 0, 0.6, true) == StickAction.None, "continued neutral never teleports");
        Check(gate.Step(0, 1, 0.65, true) == StickAction.None, "cooldown prevents rapid repeat");
        Check(gate.Step(0, 1, 0.8, true) == StickAction.Begin, "next forward can start after cooldown");
        Check(gate.Step(0, -1, 1, true) == StickAction.Cancel, "backward cancels");
        Check(gate.Step(0, 1, 1.1, true) == StickAction.None, "cancel requires neutral before next aim");
        gate.Step(0, 0, 1.2, true); gate.Step(0, 1, 1.3, true);
        Check(gate.Step(0, 1, 1.5, false) == StickAction.Cancel, "menu/headset loss cancels");
        Check(gate.Step(0, 1, 1.7, true) == StickAction.None, "reconnect with stick held does not activate");
        gate.Step(0, 0, 2, true);
        Check(gate.Step(1, 0, 2.1, true) == StickAction.None, "sideways is not teleport");
        Check(gate.Step(0, -1, 2.2, true) == StickAction.None, "backward is not teleport");
        gate.Step(0, 1, 3, true);
        Check(gate.Step(0, 0, 3.02, true) == StickAction.Cancel, "tiny accidental tap is cancelled");
        gate.Step(0, 0, 4, true); gate.Step(0, 1, 4.1, true);
        Check(gate.Step(float.NaN, 1, 4.2, true) == StickAction.Cancel, "invalid controller sample cancels");
        gate.Step(0, 0, 5, true); gate.Step(0, 1, 5.1, true);
        Check(gate.Step(0, 0, 7, true) == StickAction.Cancel, "stale input after headset sleep cannot release");
        Console.WriteLine("Input tests: " + count + "/" + count + " passed");
    }
}
