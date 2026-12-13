// csphud.exe: one-file HLTV HUD for CS 1.6. Start CS yourself, then run this.
// csphud.dll is embedded as a resource: it is written to %LOCALAPPDATA%\csphud\ and loaded into the
// running game with LoadLibraryA. The DLL waits for the engine itself and logs to csphud.log next to it.
using System;
using System.Diagnostics;
using System.IO;
using System.Linq;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Security.Cryptography;
using System.Text;
using System.Threading;

static class Launcher
{
    [DllImport("kernel32.dll", SetLastError = true)] static extern IntPtr OpenProcess(uint access, bool inherit, int pid);
    [DllImport("kernel32.dll", SetLastError = true)] static extern IntPtr VirtualAllocEx(IntPtr h, IntPtr addr, uint size, uint type, uint protect);
    [DllImport("kernel32.dll", SetLastError = true)] static extern bool VirtualFreeEx(IntPtr h, IntPtr addr, uint size, uint type);
    [DllImport("kernel32.dll", SetLastError = true)] static extern bool WriteProcessMemory(IntPtr h, IntPtr addr, byte[] buf, uint size, out IntPtr written);
    [DllImport("kernel32.dll", SetLastError = true)] static extern IntPtr CreateRemoteThread(IntPtr h, IntPtr attr, uint stack, IntPtr start, IntPtr param, uint flags, IntPtr id);
    [DllImport("kernel32.dll")] static extern uint WaitForSingleObject(IntPtr h, uint ms);
    [DllImport("kernel32.dll")] static extern bool GetExitCodeThread(IntPtr h, out uint code);
    [DllImport("kernel32.dll")] static extern bool CloseHandle(IntPtr h);
    [DllImport("kernel32.dll", CharSet = CharSet.Ansi)] static extern IntPtr GetModuleHandleA(string name);
    [DllImport("kernel32.dll", CharSet = CharSet.Ansi)] static extern IntPtr GetProcAddress(IntPtr mod, string name);

    static readonly string[] GameProcesses = { "hl", "cstrike" };

    static int Main()
    {
        Console.WriteLine("CSP HUD Reborn - HLTV spectator HUD for Counter-Strike 1.6");
        string dll;
        try { dll = ExtractDll(); }
        catch (Exception e) { return Fail("Cannot write the HUD DLL: " + e.Message); }
        try { ExtractFlags(Path.GetDirectoryName(dll)); }
        catch (Exception e) { Console.WriteLine("Warning: flags not written (" + e.Message + "). Flag images can still be given by path."); }

        Process game = FindGame();
        if (game == null)
        {
            Console.WriteLine("Waiting for Counter-Strike (hl.exe / cstrike.exe). Start the game now, or close this window.");
            while ((game = FindGame()) == null) Thread.Sleep(1000);
        }
        Console.WriteLine("Found " + game.ProcessName + ".exe (PID " + game.Id + ")");
        for (int i = 0; i < 600 && game.MainWindowHandle == IntPtr.Zero; i++) { Thread.Sleep(100); game.Refresh(); if (game.HasExited) return Fail("The game exited."); }

        if (IsLoaded(game)) { Console.WriteLine("The HUD is already loaded in this game."); return Done(0); }
        string err = Inject(game.Id, dll);
        if (err != null) return Fail(err);
        Console.WriteLine("HUD loaded. In the game console type csp_help for commands.");
        Console.WriteLine("Log: " + Path.Combine(Path.GetDirectoryName(dll), "csphud.log"));
        return Done(0);
    }

    // A running game locks its loaded DLL, so each build gets its own file name (content hash).
    static string ExtractDll()
    {
        byte[] bytes;
        using (Stream s = Assembly.GetExecutingAssembly().GetManifestResourceStream("csphud.dll"))
        using (var ms = new MemoryStream()) { s.CopyTo(ms); bytes = ms.ToArray(); }
        string hash;
        using (var sha = SHA256.Create()) hash = BitConverter.ToString(sha.ComputeHash(bytes), 0, 4).Replace("-", "").ToLowerInvariant();
        string dir = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "csphud");
        Directory.CreateDirectory(dir);
        string path = Path.Combine(dir, "csphud_" + hash + ".dll");
        if (!File.Exists(path) || new FileInfo(path).Length != bytes.Length) File.WriteAllBytes(path, bytes);
        return path;
    }

    // The embedded flag set goes to <dir>\flags, where the HUD looks first. Rewritten only when the
    // embedded zip changes (its hash is kept in flags\.version); flags the user added there are kept.
    static void ExtractFlags(string dir)
    {
        byte[] zip;
        using (Stream s = Assembly.GetExecutingAssembly().GetManifestResourceStream("flags.zip"))
        using (var ms = new MemoryStream()) { s.CopyTo(ms); zip = ms.ToArray(); }
        string hash;
        using (var sha = SHA256.Create()) hash = BitConverter.ToString(sha.ComputeHash(zip)).Replace("-", "");
        string flags = Path.Combine(dir, "flags"), version = Path.Combine(flags, ".version");
        if (File.Exists(version) && File.ReadAllText(version) == hash) return;
        Directory.CreateDirectory(flags);
        int n = 0;
        using (var archive = new System.IO.Compression.ZipArchive(new MemoryStream(zip)))
            foreach (var entry in archive.Entries)
            {
                string name = Path.GetFileName(entry.FullName);  // flat: no paths from the archive
                if (name.Length == 0) continue;
                using (Stream src = entry.Open())
                using (FileStream dst = File.Create(Path.Combine(flags, name))) src.CopyTo(dst);
                n++;
            }
        File.WriteAllText(version, hash);
        Console.WriteLine(n + " flags written to " + flags);
    }

    // A GoldSrc game process: one of the known names with hw.dll (OpenGL engine) loaded.
    static Process FindGame()
    {
        foreach (string name in GameProcesses)
            foreach (Process p in Process.GetProcessesByName(name))
                if (HasModule(p, m => string.Equals(m.ModuleName, "hw.dll", StringComparison.OrdinalIgnoreCase))) return p;
        return null;
    }

    static bool IsLoaded(Process p)
    {
        return HasModule(p, m => m.ModuleName.StartsWith("csphud", StringComparison.OrdinalIgnoreCase));
    }

    static bool HasModule(Process p, Func<ProcessModule, bool> match)
    {
        try { p.Refresh(); return p.Modules.Cast<ProcessModule>().Any(match); }
        catch { return false; }  // exiting, or not accessible
    }

    static string Inject(int pid, string dll)
    {
        IntPtr h = OpenProcess(0x1F0FFF, false, pid);
        if (h == IntPtr.Zero) return "OpenProcess failed (" + Marshal.GetLastWin32Error() + "). If the game runs as administrator, run this as administrator too.";
        IntPtr mem = IntPtr.Zero;
        try
        {
            byte[] path = Encoding.Default.GetBytes(dll + "\0");
            mem = VirtualAllocEx(h, IntPtr.Zero, (uint)path.Length, 0x3000, 0x04);
            if (mem == IntPtr.Zero) return "VirtualAllocEx failed: " + Marshal.GetLastWin32Error();
            IntPtr written;
            if (!WriteProcessMemory(h, mem, path, (uint)path.Length, out written)) return "WriteProcessMemory failed: " + Marshal.GetLastWin32Error();
            IntPtr loadLib = GetProcAddress(GetModuleHandleA("kernel32.dll"), "LoadLibraryA");
            IntPtr t = CreateRemoteThread(h, IntPtr.Zero, 0, loadLib, mem, 0, IntPtr.Zero);
            if (t == IntPtr.Zero) return "CreateRemoteThread failed: " + Marshal.GetLastWin32Error();
            WaitForSingleObject(t, 10000);
            uint code; GetExitCodeThread(t, out code);
            CloseHandle(t);
            return code == 0 ? "The game refused to load the HUD DLL (LoadLibraryA returned NULL)." : null;
        }
        finally
        {
            if (mem != IntPtr.Zero) VirtualFreeEx(h, mem, 0, 0x8000);
            CloseHandle(h);
        }
    }

    static int Fail(string msg) { Console.WriteLine("ERROR: " + msg); return Done(1); }

    // Keep the console open when started by double-click; return at once when run from a terminal.
    static int Done(int code)
    {
        if (!Console.IsInputRedirected && Environment.GetEnvironmentVariable("CSPHUD_NO_PAUSE") == null)
        {
            Console.WriteLine("Closing in 5 seconds...");
            Thread.Sleep(5000);
        }
        return code;
    }
}
