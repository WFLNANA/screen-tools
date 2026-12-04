using System;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.Runtime.InteropServices;
using System.Threading;
using System.Windows.Forms;

internal static class PluginWindow
{
    private static bool dark;
    private static Color Background => dark ? Color.FromArgb(22, 28, 38) : Color.FromArgb(243, 245, 248);
    private static Color Surface => dark ? Color.FromArgb(35, 45, 60) : Color.White;
    private static Color Ink => dark ? Color.FromArgb(244, 244, 244) : Color.FromArgb(23, 35, 56);
    private static Color Muted => dark ? Color.FromArgb(180, 192, 209) : Color.FromArgb(86, 100, 122);
    private static Color Border => dark ? Color.FromArgb(56, 70, 90) : Color.FromArgb(212, 223, 231);
    private static Color Accent => dark ? Color.FromArgb(60, 104, 216) : Color.FromArgb(43, 86, 197);
    private static Color FocusColor => dark ? Color.FromArgb(148, 185, 255) : Color.FromArgb(72, 122, 193);

    internal static void Run(string id, string title, string[] args, Func<Form> create)
    {
        bool first;
        using (var instance = new Mutex(true, @"Local\DeskTools.Plugin." + id, out first))
        {
            if (!first)
            {
                var window = FindWindow(null, title);
                if (window != IntPtr.Zero)
                {
                    ShowWindow(window, 9);
                    SetForegroundWindow(window);
                }
                return;
            }
            Application.EnableVisualStyles();
            Application.SetCompatibleTextRenderingDefault(false);
            var theme = Array.IndexOf(args, "--theme");
            int appsUseLightTheme;
            dark = theme >= 0 && theme + 1 < args.Length ? args[theme + 1] == "dark" :
                int.TryParse(Convert.ToString(Microsoft.Win32.Registry.GetValue(
                    @"HKEY_CURRENT_USER\Software\Microsoft\Windows\CurrentVersion\Themes\Personalize",
                    "AppsUseLightTheme", 1)), out appsUseLightTheme) && appsUseLightTheme == 0;
            using (var form = create())
            {
                ApplyTheme(form);
                Application.Run(form);
            }
        }
    }

    internal static Form Create(string title)
    {
        return new Form
        {
            Text = title, Font = new Font("Microsoft YaHei UI", 10), Size = new Size(780, 525),
            Icon = Icon.ExtractAssociatedIcon(typeof(PluginWindow).Assembly.Location),
            ShowIcon = false,
            SizeGripStyle = SizeGripStyle.Hide,
            Padding = new Padding(24, 16, 24, 16),
            MinimumSize = new Size(570, 400), StartPosition = FormStartPosition.CenterScreen
        };
    }

    internal static FlowLayoutPanel Tools(Form form = null)
    {
        var row = new FlowLayoutPanel
        {
            Dock = DockStyle.Top, AutoSize = true, WrapContents = true, Padding = new Padding(0, 4, 0, 8)
        };
        if (form == null)
            return row;
        if (form.Icon != null)
        {
            var image = form.Icon.ToBitmap();
            var icon = new PictureBox
            {
                Image = image, Size = new Size(22, 22), SizeMode = PictureBoxSizeMode.Zoom,
                Margin = new Padding(0, 9, 7, 0)
            };
            icon.Disposed += (sender, args) => image.Dispose();
            row.Controls.Add(icon);
        }
        var font = new Font(form.Font.FontFamily, 13, FontStyle.Bold);
        var title = new Label { Text = form.Text, Font = font, AutoSize = true, Margin = new Padding(0, 11, 12, 0) };
        title.Disposed += (sender, args) => font.Dispose();
        row.Controls.Add(title);
        return row;
    }

    internal static Button Button(string title, EventHandler action = null, bool primary = false)
    {
        var button = new ThemedButton(primary)
        {
            Text = title, AutoSize = true, MinimumSize = new Size(76, 34), Padding = new Padding(8, 2, 8, 2)
        };
        if (action != null)
            button.Click += action;
        return button;
    }

    internal static ActivityStatus Status(string text)
    {
        return new ActivityStatus { Text = text, Dock = DockStyle.Bottom, Height = 36, TextAlign = ContentAlignment.MiddleLeft };
    }

    internal static bool Confirm(Form owner, string title, string message, string action)
    {
        using (var dialog = Create(title))
        {
            dialog.MinimumSize = Size.Empty;
            dialog.ClientSize = new Size(390, 128);
            dialog.FormBorderStyle = FormBorderStyle.FixedDialog;
            dialog.StartPosition = FormStartPosition.CenterParent;
            dialog.MinimizeBox = dialog.MaximizeBox = dialog.ShowInTaskbar = false;
            dialog.ShowIcon = false;
            var buttons = new FlowLayoutPanel { Dock = DockStyle.Bottom, Height = 40, FlowDirection = FlowDirection.RightToLeft };
            var accept = Button(action, primary: true);
            accept.DialogResult = DialogResult.OK;
            var cancel = Button("取消");
            cancel.DialogResult = DialogResult.Cancel;
            buttons.Controls.Add(accept);
            buttons.Controls.Add(cancel);
            dialog.Controls.Add(new Label { Text = message, Dock = DockStyle.Fill, TextAlign = ContentAlignment.MiddleLeft });
            dialog.Controls.Add(buttons);
            dialog.CancelButton = dialog.AcceptButton = cancel;
            ApplyTheme(dialog);
            dialog.ActiveControl = cancel;
            return dialog.ShowDialog(owner) == DialogResult.OK;
        }
    }

    internal static void ApplyTheme(Control control)
    {
        control.BackColor = control is TextBox || control is ListView || control is ListBox ? Surface : Background;
        control.ForeColor = control is ActivityStatus ? Muted : Ink;
        if (control is TextBox)
            ((TextBox)control).BorderStyle = BorderStyle.FixedSingle;
        var list = control as ListView;
        if (list != null)
        {
            list.BorderStyle = BorderStyle.FixedSingle;
            list.OwnerDraw = true;
            list.DrawColumnHeader += (sender, header) =>
            {
                using (var fill = new SolidBrush(Surface))
                using (var pen = new Pen(Border))
                {
                    header.Graphics.FillRectangle(fill, header.Bounds);
                    header.Graphics.DrawLine(pen, header.Bounds.Left, header.Bounds.Bottom - 1,
                        header.Bounds.Right, header.Bounds.Bottom - 1);
                }
                var box = Rectangle.Inflate(header.Bounds, -8, 0);
                TextRenderer.DrawText(header.Graphics, header.Header.Text, list.Font, box, Muted,
                    TextFormatFlags.Left | TextFormatFlags.VerticalCenter | TextFormatFlags.EndEllipsis);
            };
            list.DrawItem += (sender, item) => { if (list.View != View.Details) item.DrawDefault = true; };
            list.DrawSubItem += (sender, item) => { item.DrawDefault = true; };
            list.ClientSizeChanged += (sender, args) => FillLastColumn(list);
            FillLastColumn(list);
        }
        var form = control as Form;
        if (form != null)
        {
            var mode = dark ? 1 : 0;
            DwmSetWindowAttribute(form.Handle, 20, ref mode, sizeof(int));
        }
        foreach (Control child in control.Controls)
            ApplyTheme(child);
    }

    private static void FillLastColumn(ListView list)
    {
        int last = list.Columns.Count - 1;
        if (last < 0)
            return;
        int remaining = list.ClientSize.Width;
        for (int i = 0; i < last; i++)
            remaining -= list.Columns[i].Width;
        list.Columns[last].Width = Math.Max(95, remaining);
    }

    private sealed class ThemedButton : Button
    {
        private readonly bool primary;

        internal ThemedButton(bool primary)
        {
            this.primary = primary;
            FlatStyle = FlatStyle.Flat;
            FlatAppearance.BorderSize = 0;
            UseVisualStyleBackColor = false;
            Cursor = Cursors.Hand;
        }

        protected override void OnPaint(PaintEventArgs e)
        {
            e.Graphics.Clear(BackColor);
            e.Graphics.SmoothingMode = SmoothingMode.AntiAlias;
            var face = primary && Enabled ? Accent : Surface;
            if (Enabled && ClientRectangle.Contains(PointToClient(MousePosition)))
                face = MouseButtons == MouseButtons.Left ? ControlPaint.Dark(face) : ControlPaint.Light(face, 0.08f);
            var bounds = new Rectangle(1, 1, Width - 3, Height - 3);
            using (var shape = Rounded(bounds))
            using (var fill = new SolidBrush(face))
            using (var edge = new Pen(Focused ? FocusColor : primary && Enabled ? Accent : Border, Focused ? 2 : 1))
            {
                e.Graphics.FillPath(fill, shape);
                e.Graphics.DrawPath(edge, shape);
            }
            var text = Enabled ? primary ? Color.White : Ink : Muted;
            TextRenderer.DrawText(e.Graphics, Text, Font, ClientRectangle, text,
                TextFormatFlags.HorizontalCenter | TextFormatFlags.VerticalCenter | TextFormatFlags.EndEllipsis);
        }

        private static GraphicsPath Rounded(Rectangle bounds)
        {
            const int size = 16;
            var path = new GraphicsPath();
            path.AddArc(bounds.Left, bounds.Top, size, size, 180, 90);
            path.AddArc(bounds.Right - size, bounds.Top, size, size, 270, 90);
            path.AddArc(bounds.Right - size, bounds.Bottom - size, size, size, 0, 90);
            path.AddArc(bounds.Left, bounds.Bottom - size, size, size, 90, 90);
            path.CloseFigure();
            return path;
        }
    }

    internal sealed class ActivityStatus : Label
    {
        private readonly System.Windows.Forms.Timer timer = new System.Windows.Forms.Timer { Interval = 50 };
        private bool busy;
        private int angle;

        internal ActivityStatus()
        {
            timer.Tick += (sender, args) => { angle = (angle + 24) % 360; Invalidate(); };
        }

        internal bool Busy
        {
            set
            {
                busy = value;
                Padding = new Padding(value ? 24 : 0, 0, 0, 0);
                bool animate;
                timer.Enabled = value && (!SystemParametersInfo(0x1042, 0, out animate, 0) || animate);
                Invalidate();
            }
        }

        protected override void OnPaint(PaintEventArgs e)
        {
            base.OnPaint(e);
            if (!busy)
                return;
            e.Graphics.SmoothingMode = SmoothingMode.AntiAlias;
            using (var track = new Pen(Border, 2))
            using (var mark = new Pen(FocusColor, 2) { StartCap = LineCap.Round, EndCap = LineCap.Round })
            {
                var bounds = new Rectangle(3, (Height - 14) / 2, 14, 14);
                e.Graphics.DrawEllipse(track, bounds);
                e.Graphics.DrawArc(mark, bounds, angle - 90, 105);
            }
        }

        protected override void Dispose(bool disposing)
        {
            if (disposing)
                timer.Dispose();
            base.Dispose(disposing);
        }
    }

    [DllImport("dwmapi.dll")]
    private static extern int DwmSetWindowAttribute(IntPtr window, int attribute, ref int value, int size);
    [DllImport("user32.dll")]
    private static extern bool SystemParametersInfo(uint action, uint parameter, [MarshalAs(UnmanagedType.Bool)] out bool value, uint flags);
    [DllImport("user32.dll", CharSet = CharSet.Unicode)]
    private static extern IntPtr FindWindow(string className, string title);
    [DllImport("user32.dll")]
    private static extern bool ShowWindow(IntPtr window, int command);
    [DllImport("user32.dll")]
    private static extern bool SetForegroundWindow(IntPtr window);
}
