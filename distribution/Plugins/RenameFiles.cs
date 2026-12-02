using System;
using System.Collections.Generic;
using System.Drawing;
using System.IO;
using System.Linq;
using System.Text.RegularExpressions;
using System.Windows.Forms;

internal static class RenameFiles
{
    private sealed class Rename
    {
        public string Source;
        public string Target;
        public string Status;
    }

    [STAThread]
    private static void Main(string[] args)
    {
        PluginWindow.Run("batch-rename", args, Create);
    }

    private static Form Create()
    {
        var form = PluginWindow.Create("批量重命名");
        form.AllowDrop = true;
        var files = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
        var list = new ListView { Dock = DockStyle.Fill, View = View.Details, FullRowSelect = true };
        list.Columns.Add("原文件名", 225);
        list.Columns.Add("新文件名", 225);
        list.Columns.Add("状态", 245);
        var status = PluginWindow.Status("拖入文件，或点击「添加文件」。");
        var prefix = new TextBox { Width = 110, AccessibleName = "文件名前缀" };
        var find = new TextBox { Width = 105, AccessibleName = "查找文本" };
        var replace = new TextBox { Width = 105, AccessibleName = "替换文本" };
        var tools = PluginWindow.Tools();
        var rules = PluginWindow.Tools();

        Func<List<Rename>> preview = delegate
        {
            var rows = files.OrderBy(path => path, StringComparer.CurrentCultureIgnoreCase).Select(path =>
            {
                var stem = Path.GetFileNameWithoutExtension(path);
                if (find.TextLength != 0)
                    stem = stem.Replace(find.Text, replace.Text);
                var name = prefix.Text + stem + Path.GetExtension(path);
                var valid = ValidName(name);
                var target = valid ? Path.Combine(Path.GetDirectoryName(path), name) : null;
                return new Rename
                {
                    Source = path, Target = target,
                    Status = !valid ? "文件名无效" : target == path ? "名称不变" :
                        !File.Exists(path) ? "原文件已不存在" :
                        File.Exists(target) || Directory.Exists(target) ? "名称冲突" : "待重命名"
                };
            }).ToList();
            foreach (var duplicates in rows.Where(row => row.Target != null).GroupBy(row => row.Target, StringComparer.OrdinalIgnoreCase))
                if (duplicates.Count() > 1)
                    foreach (var row in duplicates.Where(row => row.Status == "待重命名"))
                        row.Status = "名称冲突";
            return rows;
        };
        Action<List<Rename>> show = rows =>
        {
            list.BeginUpdate();
            list.Items.Clear();
            foreach (var row in rows)
            {
                var item = new ListViewItem(new[] { Path.GetFileName(row.Source), Path.GetFileName(row.Target) ?? "—", row.Status });
                item.ToolTipText = row.Source;
                list.Items.Add(item);
            }
            list.EndUpdate();
        };
        Action redraw = () => { show(preview()); status.Text = files.Count + " 个文件"; };
        Action<string[]> add = paths =>
        {
            foreach (var path in paths.Where(File.Exists))
                files.Add(Path.GetFullPath(path));
            redraw();
        };

        tools.Controls.Add(PluginWindow.Button("添加文件", (sender, eventArgs) =>
        {
            using (var dialog = new OpenFileDialog { Multiselect = true, CheckFileExists = true })
                if (dialog.ShowDialog(form) == DialogResult.OK)
                    add(dialog.FileNames);
        }));
        tools.Controls.Add(PluginWindow.Button("清空", (sender, eventArgs) => { files.Clear(); redraw(); }));
        tools.Controls.Add(PluginWindow.Button("执行重命名", (sender, eventArgs) =>
        {
            var rows = preview();
            var ready = rows.Count(row => row.Status == "待重命名");
            if (ready == 0)
            {
                status.Text = "没有可以重命名的文件。";
                return;
            }
            if (MessageBox.Show(form, "确认修改 " + ready + " 个文件的名称？", form.Text,
                    MessageBoxButtons.OKCancel, MessageBoxIcon.Question) != DialogResult.OK)
                return;
            var done = 0;
            foreach (var row in rows.Where(item => item.Status == "待重命名"))
                try
                {
                    File.Move(row.Source, row.Target);
                    files.Remove(row.Source);
                    row.Status = "已完成";
                    done++;
                }
                catch (Exception ex) when (ex is IOException || ex is UnauthorizedAccessException)
                {
                    row.Status = "失败 · " + ex.Message;
                }
            show(rows);
            status.Text = "完成 " + done + " 项，跳过或失败 " + (rows.Count - done) + " 项。";
        }));
        foreach (var pair in new[] { Tuple.Create("前缀", prefix), Tuple.Create("查找", find), Tuple.Create("替换为", replace) })
        {
            rules.Controls.Add(new Label { Text = pair.Item1, AutoSize = true, Margin = new Padding(9, 8, 3, 3) });
            rules.Controls.Add(pair.Item2);
            pair.Item2.TextChanged += (sender, eventArgs) => redraw();
        }
        form.DragEnter += (sender, e) =>
        {
            if (e.Data.GetDataPresent(DataFormats.FileDrop))
                e.Effect = DragDropEffects.Copy;
        };
        form.DragDrop += (sender, e) => add((string[])e.Data.GetData(DataFormats.FileDrop));
        form.Controls.Add(list);
        form.Controls.Add(status);
        form.Controls.Add(rules);
        form.Controls.Add(tools);
        return form;
    }

    private static bool ValidName(string name)
    {
        return name.Length > 0 && name.Length <= 255 && name.IndexOfAny(Path.GetInvalidFileNameChars()) < 0 &&
            !name.EndsWith(".") && !name.EndsWith(" ") &&
            !Regex.IsMatch(name.Split('.')[0], @"^(CON|PRN|AUX|NUL|COM[1-9¹²³]|LPT[1-9¹²³])$",
                RegexOptions.IgnoreCase | RegexOptions.CultureInvariant);
    }
}
