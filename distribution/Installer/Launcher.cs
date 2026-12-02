using System;
using System.Diagnostics;
using System.IO;
using System.Reflection;
using System.Text;
using System.Windows.Forms;

[assembly: AssemblyTitle("简助手")]
[assembly: AssemblyProduct("简助手")]

internal static class InstalledLauncher
{
    [STAThread]
    private static int Main(string[] args)
    {
        try
        {
            var start = new ProcessStartInfo(Path.Combine(AppDomain.CurrentDomain.BaseDirectory, "UpdateHelper.exe"))
            {
                Arguments = Array.IndexOf(args, "--startup") >= 0 ? "launch --startup" : "launch",
                CreateNoWindow = true,
                UseShellExecute = false,
                RedirectStandardOutput = true,
                StandardOutputEncoding = Encoding.UTF8
            };
            using (var helper = Process.Start(start))
            {
                helper.WaitForExit();
                if (helper.ExitCode != 0)
                    throw new InvalidOperationException(helper.StandardOutput.ReadLine());
                return 0;
            }
        }
        catch (Exception ex)
        {
            MessageBox.Show("无法启动简助手，请尝试运行安装程序修复。\n" + ex.Message,
                "简助手", MessageBoxButtons.OK, MessageBoxIcon.Error);
            return 1;
        }
    }
}
