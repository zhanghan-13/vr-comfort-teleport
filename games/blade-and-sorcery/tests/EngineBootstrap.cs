using System;
using System.IO;
using System.Runtime.InteropServices;
using UnityEngine;

namespace ComfortTeleport
{
    // Test-only entrypoint. Never included in the installed mod.
    public static class EngineBootstrap
    {
        [DllImport("kernel32.dll")] private static extern void ExitProcess(uint code);
        public static void Run()
        {
            int code = 99;
            try
            {
                Debug.Log("[ComfortTeleport TEST] Isolated native Unity physics harness starting");
                code = RuntimeTests.Run(false) + OptionTests.Run();
            }
            catch (Exception error) { Debug.LogError(error.ToString()); }
            File.WriteAllText(Path.Combine(AppDomain.CurrentDomain.BaseDirectory, "result.txt"), "Failed=" + code);
            // Exit before any game scenes, platform services, saves or VR sessions initialize.
            ExitProcess((uint)code);
        }
    }
}
