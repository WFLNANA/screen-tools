using System;
using System.Drawing;
using System.Runtime.InteropServices;
using System.Threading;
using System.Windows.Forms;

internal static class PluginWindow
{
    internal static void Run(string id, string[] args, Func<Form> create)
    {
        bool first;
        using (var instance = new Mutex(true, @"Local\DeskTools.Plugin." + id, out first))
        {
            if (!first)
            {
                var window = FindWindow(null, id == "file-search" ? "文件快速搜索" : "批量重命名");
                if (window != IntPtr.Zero)
                {
                    ShowWindow(window, 9);
                    SetForegroundWindow(window);
                }
                return;
            }
            Application.EnableVisualStyles();
            Application.SetCompatibleTextRenderingDefault(false);
            using (var form = create())
            {
                if (Array.IndexOf(args, "dark") >= 0)
                    Dark(form);
                Application.Run(form);
            }
        }
    }

    internal static Form Create(string title)
    {
        return new Form
        {
            Text = title, Font = SystemFonts.MessageBoxFont, Size = new Size(780, 525),
            MinimumSize = new Size(570, 400), StartPosition = FormStartPosition.CenterScreen
        };
    }

    internal static FlowLayoutPanel Tools()
    {
        return new FlowLayoutPanel
        {
            Dock = DockStyle.Top, AutoSize = true, WrapContents = true, Padding = new Padding(10, 9, 10, 5)
        };
    }

    internal static Button Button(string title, EventHandler action)
    {
        var button = new Button { Text = title, AutoSize = true, MinimumSize = new Size(72, 34) };
        button.Click += action;
        return button;
    }

    internal static Label Status(string text)
    {
        return new Label { Text = text, Dock = DockStyle.Bottom, Height = 36, Padding = new Padding(12, 8, 4, 5) };
    }

    private static void Dark(Control control)
    {
        control.BackColor = control is TextBox || control is ListView ? Color.FromArgb(33, 44, 53) : Color.FromArgb(26, 35, 44);
        control.ForeColor = Color.FromArgb(236, 241, 247);
        if (control is Button)
        {
            var button = (Button)control;
            button.FlatStyle = FlatStyle.Flat;
            button.FlatAppearance.BorderColor = Color.FromArgb(104, 124, 141);
        }
        foreach (Control child in control.Controls)
            Dark(child);
    }

    [DllImport("user32.dll", CharSet = CharSet.Unicode)]
    private static extern IntPtr FindWindow(string className, string title);
    [DllImport("user32.dll")]
    private static extern bool ShowWindow(IntPtr window, int command);
    [DllImport("user32.dll")]
    private static extern bool SetForegroundWindow(IntPtr window);
}
