using System;
using System.IO;
using System.Runtime.InteropServices;

// Local test harness only. Starts the installed engine's isolated copy, not the game launcher.
internal static class NativeEngineHost
{
    [DllImport("UnityPlayer.dll", CharSet = CharSet.Unicode, CallingConvention = CallingConvention.Winapi)]
    private static extern int UnityMain(IntPtr instance, IntPtr previous, string commandLine, int show);
    [DllImport("kernel32.dll", CharSet = CharSet.Unicode)]
    private static extern IntPtr GetModuleHandle(string name);
    [STAThread]
    private static int Main()
    {
        string logPath = Path.GetFullPath(Path.Combine(AppDomain.CurrentDomain.BaseDirectory, "..", "engine-native.log"));
        return UnityMain(GetModuleHandle(null), IntPtr.Zero,
            "-batchmode -nographics -logFile \"" + logPath + "\"", 0);
    }
}
