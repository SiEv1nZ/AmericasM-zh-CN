// AmericasM 中文版启动包装器：启动原版 AmericasM.exe 并在其界面初始化前注入汉化层。
using System;
using System.IO;
using System.Text;
using System.Runtime.InteropServices;

static class Program
{
    [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Unicode)]
    struct STARTUPINFO
    {
        public int cb;
        public IntPtr lpReserved, lpDesktop, lpTitle;
        public int dwX, dwY, dwXSize, dwYSize, dwXCountChars, dwYCountChars, dwFillAttribute, dwFlags;
        public short wShowWindow, cbReserved2;
        public IntPtr lpReserved2, hStdInput, hStdOutput, hStdError;
    }

    [StructLayout(LayoutKind.Sequential)]
    struct PROCESS_INFORMATION
    {
        public IntPtr hProcess, hThread;
        public int dwProcessId, dwThreadId;
    }

    [DllImport("kernel32.dll", CharSet = CharSet.Unicode, SetLastError = true)]
    static extern bool CreateProcessW(string app, StringBuilder cmd, IntPtr pa, IntPtr ta, bool inherit,
        uint flags, IntPtr env, string cwd, ref STARTUPINFO si, out PROCESS_INFORMATION pi);
    [DllImport("kernel32.dll", SetLastError = true)]
    static extern IntPtr VirtualAllocEx(IntPtr h, IntPtr addr, UIntPtr size, uint type, uint protect);
    [DllImport("kernel32.dll", SetLastError = true)]
    static extern bool WriteProcessMemory(IntPtr h, IntPtr addr, byte[] buf, UIntPtr size, out UIntPtr written);
    [DllImport("kernel32.dll", CharSet = CharSet.Unicode, SetLastError = true)]
    static extern IntPtr GetModuleHandleW(string name);
    [DllImport("kernel32.dll", CharSet = CharSet.Ansi, SetLastError = true)]
    static extern IntPtr GetProcAddress(IntPtr mod, string name);
    [DllImport("kernel32.dll", SetLastError = true)]
    static extern IntPtr CreateRemoteThread(IntPtr h, IntPtr attr, UIntPtr stack, IntPtr start, IntPtr param, uint flags, out uint id);
    [DllImport("kernel32.dll", SetLastError = true)]
    static extern uint WaitForSingleObject(IntPtr h, uint ms);
    [DllImport("kernel32.dll", SetLastError = true)]
    static extern bool GetExitCodeThread(IntPtr h, out uint code);
    [DllImport("kernel32.dll", SetLastError = true)]
    static extern uint ResumeThread(IntPtr h);
    [DllImport("kernel32.dll", SetLastError = true)]
    static extern bool TerminateProcess(IntPtr h, uint code);
    [DllImport("kernel32.dll", SetLastError = true)]
    static extern bool CloseHandle(IntPtr h);
    [DllImport("user32.dll", CharSet = CharSet.Unicode)]
    static extern int MessageBoxW(IntPtr owner, string text, string caption, uint type);

    static string Quote(string arg)
    {
        if (arg.Length == 0) return "\"\"";
        bool need = false;
        foreach (char c in arg) if (c == ' ' || c == '\t' || c == '"') { need = true; break; }
        if (!need) return arg;
        StringBuilder sb = new StringBuilder("\"");
        int backslashes = 0;
        foreach (char c in arg)
        {
            if (c == '\\') { backslashes++; continue; }
            if (c == '"')
            {
                sb.Append('\\', backslashes * 2 + 1);
                sb.Append('"');
            }
            else
            {
                sb.Append('\\', backslashes);
                sb.Append(c);
            }
            backslashes = 0;
        }
        sb.Append('\\', backslashes * 2);
        sb.Append('"');
        return sb.ToString();
    }

    [STAThread]
    static int Main(string[] args)
    {
        string dir = AppDomain.CurrentDomain.BaseDirectory.TrimEnd('\\');
        string real = Path.Combine(dir, "AmericasM.exe");
        string dll = Path.Combine(dir, @"zh-CN\americasm-zh.dll");
        if (!File.Exists(real))
        {
            MessageBoxW(IntPtr.Zero, "找不到原版 AmericasM.exe：\n" + real, "AmericasM 中文版", 0x10);
            return 2;
        }
        if (!File.Exists(dll))
        {
            MessageBoxW(IntPtr.Zero, "找不到汉化层文件：\n" + dll, "AmericasM 中文版", 0x10);
            return 2;
        }
        string argline;
        if (args.Length > 0)
        {
            StringBuilder ab = new StringBuilder();
            for (int i = 0; i < args.Length; i++)
            {
                if (i > 0) ab.Append(' ');
                ab.Append(Quote(args[i]));
            }
            argline = ab.ToString();
        }
        else
        {
            argline = "--hub --target " + Quote(dir);
        }
        StringBuilder cmd = new StringBuilder(Quote(real) + " " + argline);
        STARTUPINFO si = new STARTUPINFO();
        si.cb = Marshal.SizeOf(typeof(STARTUPINFO));
        PROCESS_INFORMATION pi;
        // 让子进程在创建后暂停，确保注入发生在任何界面绘制之前。
        bool ok = CreateProcessW(real, cmd, IntPtr.Zero, IntPtr.Zero, false, 0x00000004, IntPtr.Zero, dir, ref si, out pi);
        if (!ok)
        {
            MessageBoxW(IntPtr.Zero, "启动 AmericasM.exe 失败，错误码 " + Marshal.GetLastWin32Error(), "AmericasM 中文版", 0x10);
            return 3;
        }
        bool injected = false;
        try
        {
            byte[] bytes = Encoding.Unicode.GetBytes(dll + "\0");
            IntPtr mem = VirtualAllocEx(pi.hProcess, IntPtr.Zero, (UIntPtr)bytes.Length, 0x3000, 0x04);
            UIntPtr written;
            IntPtr load = GetProcAddress(GetModuleHandleW("kernel32.dll"), "LoadLibraryW");
            if (mem != IntPtr.Zero && load != IntPtr.Zero && WriteProcessMemory(pi.hProcess, mem, bytes, (UIntPtr)bytes.Length, out written))
            {
                uint tid;
                IntPtr th = CreateRemoteThread(pi.hProcess, IntPtr.Zero, UIntPtr.Zero, load, mem, 0, out tid);
                if (th != IntPtr.Zero)
                {
                    WaitForSingleObject(th, 10000);
                    uint code;
                    if (GetExitCodeThread(th, out code) && code != 0) injected = true;
                    CloseHandle(th);
                }
            }
        }
        catch { injected = false; }
        if (!injected)
        {
            TerminateProcess(pi.hProcess, 4);
            CloseHandle(pi.hThread);
            CloseHandle(pi.hProcess);
            MessageBoxW(IntPtr.Zero, "汉化层注入失败。\n为安全起见已取消启动，原版 AmericasM.exe 未被修改。", "AmericasM 中文版", 0x10);
            return 4;
        }
        ResumeThread(pi.hThread);
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
        return 0;
    }
}
