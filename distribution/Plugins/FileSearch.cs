using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.Linq;
using System.Runtime.InteropServices;
using System.Threading;
using System.Threading.Tasks;
using System.Windows.Forms;

internal static class FileSearch
{
    private const int Limit = 2000;

    [STAThread]
    private static void Main(string[] args)
    {
        PluginWindow.Run("file-search", args, Create);
    }

    private static Form Create()
    {
        var form = PluginWindow.Create("文件快速搜索");
        var toolbar = PluginWindow.Tools();
        var query = new TextBox { Width = 200, AccessibleName = "搜索关键词" };
        var folderLabel = PluginWindow.Status("请选择搜索目录。");
        var status = PluginWindow.Status("");
        var list = new ListView { Dock = DockStyle.Fill, View = View.Details, FullRowSelect = true, MultiSelect = false };
        list.Columns.Add("文件名", 240);
        list.Columns.Add("所在位置", 470);
        string folder = null;
        CancellationTokenSource active = null;

        var stop = PluginWindow.Button("取消", (sender, e) => { if (active != null) active.Cancel(); });
        stop.Enabled = false;
        var search = PluginWindow.Button("搜索", primary: true);
        search.Enabled = false;
        var choose = PluginWindow.Button("选择目录", (sender, e) =>
        {
            using (var dialog = new FolderBrowserDialog { SelectedPath = folder ?? "", ShowNewFolderButton = false })
                if (dialog.ShowDialog(form) == DialogResult.OK)
                {
                    folder = dialog.SelectedPath;
                    folderLabel.Text = folder;
                    search.Enabled = query.Text.Trim().Length > 0;
                }
        });
        query.TextChanged += (sender, e) => search.Enabled = active == null && folder != null && query.Text.Trim().Length > 0;
        search.Click += async (sender, e) =>
        {
            active = new CancellationTokenSource();
            choose.Enabled = search.Enabled = false;
            stop.Enabled = true;
            status.Text = "正在搜索…";
            status.Busy = true;
            list.Items.Clear();
            var directory = folder;
            var keyword = query.Text.Trim();
            var token = active.Token;
            try
            {
                var paths = await Task.Run(() => Find(directory, keyword, token), token);
                if (form.IsDisposed)
                    return;
                list.BeginUpdate();
                list.Items.AddRange(paths.Select(path =>
                    new ListViewItem(new[] { Path.GetFileName(path), Path.GetDirectoryName(path) }) { Tag = path }).ToArray());
                list.EndUpdate();
                status.Text = paths.Count == Limit ? "已显示前 2000 项。请缩小搜索范围。" : "找到 " + paths.Count + " 项。";
            }
            catch (OperationCanceledException)
            {
                if (!form.IsDisposed)
                    status.Text = "搜索已取消。";
            }
            finally
            {
                active.Dispose();
                active = null;
                if (!form.IsDisposed)
                {
                    status.Busy = false;
                    choose.Enabled = true;
                    search.Enabled = query.Text.Trim().Length > 0;
                    stop.Enabled = false;
                }
            }
        };
        Action<bool> open = parent =>
        {
            if (list.SelectedItems.Count == 0)
                return;
            var path = (string)list.SelectedItems[0].Tag;
            try { Process.Start(new ProcessStartInfo(parent ? Path.GetDirectoryName(path) : path) { UseShellExecute = true }); }
            catch (Exception ex) when (ex is System.ComponentModel.Win32Exception || ex is IOException)
            {
                status.Text = ex.Message;
            }
        };
        Action copyPath = () =>
        {
            if (list.SelectedItems.Count == 0)
                return;
            try
            {
                Clipboard.SetText((string)list.SelectedItems[0].Tag);
                status.Text = "已复制文件路径。";
            }
            catch (ExternalException)
            {
                status.Text = "剪贴板正在使用，请重试。";
            }
        };
        list.KeyDown += (sender, e) =>
        {
            if (e.KeyData != (Keys.Control | Keys.C) || list.SelectedItems.Count == 0)
                return;
            copyPath();
            e.SuppressKeyPress = true;
        };
        list.DoubleClick += (sender, e) => open(false);
        toolbar.Controls.Add(choose);
        toolbar.Controls.Add(new Label { Text = "文件名", AutoSize = true, Margin = new Padding(9, 8, 3, 3) });
        toolbar.Controls.Add(query);
        toolbar.Controls.Add(search);
        toolbar.Controls.Add(stop);
        toolbar.Controls.Add(PluginWindow.Button("打开文件", (sender, e) => open(false)));
        toolbar.Controls.Add(PluginWindow.Button("打开目录", (sender, e) => open(true)));
        toolbar.Controls.Add(PluginWindow.Button("复制路径", (sender, e) => copyPath()));
        form.AcceptButton = search;
        form.FormClosing += (sender, e) => { if (active != null) active.Cancel(); };
        form.Controls.Add(list);
        form.Controls.Add(status);
        folderLabel.Dock = DockStyle.Top;
        form.Controls.Add(folderLabel);
        form.Controls.Add(toolbar);
        return form;
    }

    private static List<string> Find(string directory, string query, CancellationToken token)
    {
        var matches = new List<string>();
        var pending = new Stack<string>();
        pending.Push(directory);
        while (pending.Count > 0)
        {
            var path = pending.Pop();
            token.ThrowIfCancellationRequested();
            try
            {
                foreach (var file in Directory.EnumerateFiles(path))
                {
                    token.ThrowIfCancellationRequested();
                    if (Path.GetFileName(file).IndexOf(query, StringComparison.CurrentCultureIgnoreCase) >= 0)
                    {
                        matches.Add(file);
                        if (matches.Count == Limit)
                            return matches;
                    }
                }
                foreach (var child in Directory.EnumerateDirectories(path))
                {
                    token.ThrowIfCancellationRequested();
                    if ((File.GetAttributes(child) & FileAttributes.ReparsePoint) == 0)
                        pending.Push(child);
                }
            }
            catch (Exception ex) when (ex is IOException || ex is UnauthorizedAccessException) { }
        }
        return matches;
    }
}
