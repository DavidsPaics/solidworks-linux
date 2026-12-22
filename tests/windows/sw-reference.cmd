//>nul 2>nul||@goto :batch
/*
:batch
@echo off
rem  Collects reference data from SOLIDWORKS on real Windows for the solidworks-linux project.
rem  Double-click it. It compiles the C# source below with the compiler that is part of Windows and runs it.
rem  It installs nothing, needs no administrator rights, changes no settings and sends nothing anywhere.
setlocal
set "OUT=%~dp0sw-reference"
md "%OUT%" 2>nul
if not exist "%OUT%\" set "OUT=%TEMP%\sw-reference"
md "%OUT%" 2>nul
set "CSC=%WINDIR%\Microsoft.NET\Framework64\v4.0.30319\csc.exe"
if not exist "%CSC%" set "CSC=%WINDIR%\Microsoft.NET\Framework\v4.0.30319\csc.exe"
if not exist "%CSC%" echo The .NET Framework 4 compiler was not found. & pause & exit /b 1
"%CSC%" /nologo /warn:0 /platform:anycpu /r:System.Drawing.dll /r:System.IO.Compression.dll /r:System.IO.Compression.FileSystem.dll "/out:%TEMP%\sw-reference.exe" "%~f0"
if errorlevel 1 echo Compiling failed. Please send a picture of this window. & pause & exit /b 1
"%TEMP%\sw-reference.exe" "%OUT%"
del "%TEMP%\sw-reference.exe" 2>nul
if not defined SWREF_NOPAUSE pause
exit /b 0
*/
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Drawing;
using System.Drawing.Imaging;
using System.IO;
using System.IO.Compression;
using System.Runtime.InteropServices;
using System.Text;
using System.Threading;

static class Program
{
    [StructLayout(LayoutKind.Sequential)] struct RECT { public int L, T, R, B; }
    [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Unicode)] struct ACTCTX
    { public int cbSize; public uint dwFlags; public string lpSource; public ushort arch, lang; public string dir, res, app; public IntPtr module; }
    delegate bool EnumProc(IntPtr hwnd, IntPtr lp);

    [DllImport("user32")] static extern bool EnumWindows(EnumProc cb, IntPtr lp);
    [DllImport("user32")] static extern IntPtr GetWindow(IntPtr h, uint cmd);
    [DllImport("user32")] static extern uint GetWindowThreadProcessId(IntPtr h, out uint pid);
    [DllImport("user32")] static extern bool IsWindow(IntPtr h);
    [DllImport("user32")] static extern bool IsWindowVisible(IntPtr h);
    [DllImport("user32")] static extern bool IsWindowEnabled(IntPtr h);
    [DllImport("user32")] static extern bool GetWindowRect(IntPtr h, out RECT r);
    [DllImport("user32")] static extern int GetDlgCtrlID(IntPtr h);
    [DllImport("user32", CharSet = CharSet.Unicode)] static extern int GetWindowLongW(IntPtr h, int i);
    [DllImport("user32", CharSet = CharSet.Unicode)] static extern int GetClassNameW(IntPtr h, StringBuilder s, int n);
    [DllImport("user32", CharSet = CharSet.Unicode)] static extern IntPtr SendMessageTimeoutW(IntPtr h, uint m, IntPtr w, StringBuilder l, uint f, uint t, out IntPtr r);
    [DllImport("user32", EntryPoint = "SendMessageTimeoutW")] static extern IntPtr SendMessageTimeoutP(IntPtr h, uint m, IntPtr w, IntPtr l, uint f, uint t, out IntPtr r);
    [DllImport("user32")] static extern IntPtr SendMessageW(IntPtr h, uint m, IntPtr w, IntPtr l);
    [DllImport("user32")] static extern bool PrintWindow(IntPtr h, IntPtr dc, uint f);
    [DllImport("user32")] static extern bool SetProcessDPIAware();
    [DllImport("user32")] static extern bool SetProcessDpiAwarenessContext(IntPtr c);
    [DllImport("user32", CharSet = CharSet.Unicode)] static extern IntPtr CreateWindowExW(uint ex, string cls, string name, uint style, int x, int y, int w, int h, IntPtr parent, IntPtr menu, IntPtr inst, IntPtr p);
    [DllImport("user32")] static extern bool DestroyWindow(IntPtr h);
    [DllImport("user32")] static extern bool UpdateWindow(IntPtr h);
    [DllImport("user32")] static extern IntPtr GetDC(IntPtr h);
    [DllImport("user32")] static extern int ReleaseDC(IntPtr h, IntPtr dc);
    [DllImport("user32")] static extern uint GetSysColor(int i);
    [DllImport("user32")] static extern int FillRect(IntPtr dc, ref RECT r, IntPtr brush);
    [DllImport("gdi32")] static extern uint SetBkColor(IntPtr dc, uint c);
    [DllImport("gdi32", CharSet = CharSet.Unicode)] static extern bool ExtTextOutW(IntPtr dc, int x, int y, uint o, ref RECT r, string s, uint n, IntPtr dx);
    [DllImport("gdi32")] static extern IntPtr CreateSolidBrush(uint c);
    [DllImport("gdi32")] static extern bool DeleteObject(IntPtr o);
    [DllImport("gdi32")] static extern uint GetPixel(IntPtr dc, int x, int y);
    [DllImport("gdi32")] static extern bool GdiFlush();
    [DllImport("uxtheme", CharSet = CharSet.Unicode)] static extern int SetWindowTheme(IntPtr h, string app, string ids);
    [DllImport("uxtheme")] static extern bool IsAppThemed();
    [DllImport("kernel32", CharSet = CharSet.Unicode)] static extern IntPtr CreateActCtxW(ref ACTCTX a);
    [DllImport("kernel32")] static extern bool ActivateActCtx(IntPtr a, out IntPtr cookie);
    [DllImport("kernel32", CharSet = CharSet.Unicode)] static extern IntPtr LoadLibraryW(string s);

    static StringBuilder report = new StringBuilder();
    static string dir;
    static int lines; // lines the user has entered
    static List<string> files = new List<string>();

    static void Say(string s) { Console.WriteLine(s); }
    static void Log(string s) { report.AppendLine(s); }

    static string Class(IntPtr h) { var s = new StringBuilder(256); GetClassNameW(h, s, 256); return s.ToString(); }
    static string Text(IntPtr h)
    {
        var s = new StringBuilder(400); IntPtr r;
        SendMessageTimeoutW(h, 0x0D, (IntPtr)400, s, 2, 500, out r);
        return s.ToString().Replace("\r", "\\r").Replace("\n", "\\n");
    }
    static long Ask(IntPtr h, uint msg) { IntPtr r; return SendMessageTimeoutP(h, msg, IntPtr.Zero, IntPtr.Zero, 2, 500, out r) == IntPtr.Zero ? -99 : r.ToInt64(); }

    // ---- 1: colours, for the black bar in the Material dialog
    static void Fill(IntPtr dc, string where)
    {
        var r = new RECT { R = 16, B = 16 };
        SetBkColor(dc, 0xffffffff); ExtTextOutW(dc, 0, 0, 2, ref r, null, 0, IntPtr.Zero); GdiFlush();
        Log(where + ": SetBkColor(0xFFFFFFFF) + ExtTextOut(ETO_OPAQUE) -> " + GetPixel(dc, 8, 8).ToString("x8"));
        IntPtr b = CreateSolidBrush(0xffffffff); FillRect(dc, ref r, b); DeleteObject(b); GdiFlush();
        Log(where + ": CreateSolidBrush(0xFFFFFFFF) + FillRect         -> " + GetPixel(dc, 8, 8).ToString("x8"));
        SetBkColor(dc, 0x0100ffff); ExtTextOutW(dc, 0, 0, 2, ref r, null, 0, IntPtr.Zero); GdiFlush();
        Log(where + ": SetBkColor(PALETTEINDEX(0xFFFF)) + ExtTextOut   -> " + GetPixel(dc, 8, 8).ToString("x8"));
    }
    static void Colours()
    {
        Log("== Colours");
        string man = Path.Combine(Path.GetTempPath(), "sw-reference.manifest");
        File.WriteAllText(man, "<assembly xmlns='urn:schemas-microsoft-com:asm.v1' manifestVersion='1.0'><dependency><dependentAssembly>" +
            "<assemblyIdentity type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='*' " +
            "publicKeyToken='6595b64144ccf1df' language='*'/></dependentAssembly></dependency></assembly>");
        var a = new ACTCTX { lpSource = man }; a.cbSize = Marshal.SizeOf(a);
        IntPtr cookie, ctx = CreateActCtxW(ref a);
        bool v6 = ctx != (IntPtr)(-1) && ActivateActCtx(ctx, out cookie);
        LoadLibraryW("comctl32.dll");
        IntPtr parent = CreateWindowExW(8, "Static", "sw-reference", 0x10CF0000, 100, 100, 300, 300, IntPtr.Zero, IntPtr.Zero, IntPtr.Zero, IntPtr.Zero);
        IntPtr tree = CreateWindowExW(0, "SysTreeView32", "", 0x50800002, 40, 40, 200, 180, parent, IntPtr.Zero, IntPtr.Zero, IntPtr.Zero);
        Log("v6 context " + v6 + ", app themed " + IsAppThemed() + ", tree created " + (tree != IntPtr.Zero));
        Log("TVM_GETBKCOLOR default              " + ((uint)SendMessageW(tree, 0x111F, IntPtr.Zero, IntPtr.Zero).ToInt64()).ToString("x8"));
        SetWindowTheme(tree, "EXPLORER", null);
        Log("TVM_GETBKCOLOR after Explorer theme " + ((uint)SendMessageW(tree, 0x111F, IntPtr.Zero, IntPtr.Zero).ToInt64()).ToString("x8"));
        Log("GetSysColor(COLOR_WINDOW)           " + GetSysColor(5).ToString("x8"));
        UpdateWindow(parent);
        IntPtr dc = GetDC(parent); Fill(dc, "window"); ReleaseDC(parent, dc);
        using (var bmp = new Bitmap(16, 16, PixelFormat.Format32bppRgb)) using (var g = Graphics.FromImage(bmp)) { dc = g.GetHdc(); Fill(dc, "bitmap"); g.ReleaseHdc(dc); }
        DestroyWindow(parent);
        try { File.Delete(man); } catch { }
    }

    // ---- 2: SOLIDWORKS' file dialogs
    static bool HasFileList(IntPtr h)
    {
        for (IntPtr c = GetWindow(h, 5); c != IntPtr.Zero; c = GetWindow(c, 2))
            if (Class(c) == "SHELLDLL_DefView" || HasFileList(c)) return true;
        return false;
    }
    static IntPtr FindDialog()
    {
        IntPtr found = IntPtr.Zero;
        var pids = new HashSet<uint>();
        foreach (Process p in Process.GetProcessesByName("SLDWORKS")) pids.Add((uint)p.Id);
        EnumWindows(delegate(IntPtr h, IntPtr lp)
        {
            uint pid; GetWindowThreadProcessId(h, out pid);
            if (!pids.Contains(pid) || !IsWindowVisible(h) || Class(h) != "#32770" || !HasFileList(h)) return true;
            found = h; return false;
        }, IntPtr.Zero);
        return found;
    }
    static void Dump(IntPtr h, int depth)
    {
        RECT r; GetWindowRect(h, out r);
        string cls = Class(h), extra = "";
        if (cls == "Edit") { long sel = Ask(h, 0xB0); extra = " selection " + (sel & 0xffff) + "-" + ((sel >> 16) & 0xffff); }
        if (cls.StartsWith("ComboBox") && cls != "ComboBoxEx32")
        {
            long n = Ask(h, 0x146), cur = Ask(h, 0x147); extra = " items " + n + " current " + cur;
            for (int i = 0; i < n && i < 45; i++)
            { var s = new StringBuilder(600); IntPtr x; long len = 0; if (SendMessageTimeoutP(h, 0x149, (IntPtr)i, IntPtr.Zero, 2, 500, out x) != IntPtr.Zero) len = x.ToInt64();
              if (len > 0 && len < 590) { SendMessageTimeoutW(h, 0x148, (IntPtr)i, s, 2, 500, out x); extra += "\r\n" + new string(' ', 2 * depth + 6) + "[" + i + "] " + s; } }
        }
        Log(string.Format("{0}{1:x} [{2}] id {3} {4}{5} style {6:x8} ex {7:x8} rect {8},{9} {10}x{11} '{12}'{13}", new string(' ', 2 * depth), h.ToInt64(), cls,
            depth > 0 ? GetDlgCtrlID(h) : 0, IsWindowVisible(h) ? "visible" : "HIDDEN", IsWindowEnabled(h) ? "" : " disabled",
            GetWindowLongW(h, -16), GetWindowLongW(h, -20), r.L, r.T, r.R - r.L, r.B - r.T, Text(h), extra));
        for (IntPtr c = GetWindow(h, 5); c != IntPtr.Zero; c = GetWindow(c, 2)) Dump(c, depth + 1);
    }
    static void Capture(IntPtr h, string name)
    {
        Log(""); Log("== " + name);
        if (!IsWindow(h)) { Log("the dialog was closed"); Say("   The dialog is already closed; skipped."); return; }
        try { Dump(h, 0); } catch (Exception e) { Log("dump failed: " + e.Message); }
        try
        {
            RECT r; GetWindowRect(h, out r);
            using (var bmp = new Bitmap(Math.Max(1, r.R - r.L), Math.Max(1, r.B - r.T)))
            {
                using (var g = Graphics.FromImage(bmp)) { IntPtr dc = g.GetHdc(); PrintWindow(h, dc, 2); g.ReleaseHdc(dc); }
                string f = Path.Combine(dir, name + ".png"); bmp.Save(f, ImageFormat.Png); files.Add(f);
            }
        }
        catch (Exception e) { Log("screenshot failed: " + e.Message); }
        Say("   Captured: " + name);
    }
    // waits for a dialog other than the given one; Enter skips
    static IntPtr WaitDialog(IntPtr not)
    {
        int start = lines;
        while (lines == start)
        {
            IntPtr h = FindDialog();
            if (h != IntPtr.Zero && h != not) { Thread.Sleep(2500); return h; }
            if (h == IntPtr.Zero) not = IntPtr.Zero;
            Thread.Sleep(400);
        }
        return IntPtr.Zero;
    }
    static void WaitEnter() { int start = lines; while (lines == start) Thread.Sleep(100); }

    static int Main(string[] args)
    {
        try { if (!SetProcessDpiAwarenessContext((IntPtr)(-4))) SetProcessDPIAware(); } catch { try { SetProcessDPIAware(); } catch { } }
        dir = args.Length > 0 ? args[0] : ".";
        var reader = new Thread(delegate() { while (Console.ReadLine() != null) lines++; }); reader.IsBackground = true; reader.Start();
        Log("sw-reference 1, " + Environment.OSVersion + ", " + (IntPtr.Size * 8) + " bit");
        try { using (var g = Graphics.FromHwnd(IntPtr.Zero)) Log("dpi " + g.DpiX); } catch { }

        Say(""); Say("STEP 1 of 3: colour check (a small window flashes up)");
        try { Colours(); } catch (Exception e) { Log("colours failed: " + e.Message); }
        Say("   Done.");

        Say(""); Say("STEP 2 of 3: the Open dialog");
        Say("   In SOLIDWORKS open any part, then press Ctrl+O. I notice the dialog by myself.");
        Say("   (Press Enter here to skip.)");
        IntPtr open = WaitDialog(IntPtr.Zero);
        if (open != IntPtr.Zero)
        {
            Capture(open, "open-1-opened");
            Say("   Now click a part file ONCE in that dialog, wait for its preview,");
            Say("   then come back here and press Enter.");
            WaitEnter();
            Capture(open, "open-2-part-selected");
            Say("   You can cancel the dialog now.");
        }
        else Log("\r\n== open dialog skipped");

        Say(""); Say("STEP 3 of 3: the Save As dialog");
        Say("   With a part open choose File > Save As. Touch nothing in the dialog.");
        Say("   (Press Enter here to skip.)");
        IntPtr save = WaitDialog(open);
        if (save != IntPtr.Zero) { Capture(save, "saveas-opened"); Say("   Cancel the dialog; nothing needs to be saved."); }
        else Log("\r\n== save as skipped");

        string txt = Path.Combine(dir, "report.txt"), zip = Path.Combine(dir, "sw-reference.zip");
        File.WriteAllText(txt, report.ToString(), Encoding.UTF8); files.Add(txt);
        try
        {
            File.Delete(zip);
            using (ZipArchive z = ZipFile.Open(zip, ZipArchiveMode.Create)) foreach (string f in files) z.CreateEntryFromFile(f, Path.GetFileName(f));
        }
        catch (Exception e) { Say("   Zip failed (" + e.Message + "); please send the files in the folder instead."); zip = txt; }
        Say(""); Say("FINISHED. Please send this file:"); Say("   " + zip);
        Say("The pictures and the report show the file and folder names of that dialog, so look before you share.");
        try { if (Environment.GetEnvironmentVariable("SWREF_NOPAUSE") == null) Process.Start("explorer.exe", "/select,\"" + zip + "\""); } catch { }
        return 0;
    }
}
