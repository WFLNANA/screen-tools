using System;
using System.Diagnostics;
using System.IO;
using System.Text;
using System.Windows.Forms;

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
                var error = helper.StandardOutput.ReadToEnd();
                helper.WaitForExit();
                if (helper.ExitCode != 0)
                    throw new InvalidOperationException(error);
                return 0;
            }
        }
        catch (Exception ex)
        {
            MessageBox.Show("无法启动屏幕工具，请尝试运行安装程序修复。\n" + ex.Message,
                "屏幕工具", MessageBoxButtons.OK, MessageBoxIcon.Error);
            return 1;
        }
    }
}
