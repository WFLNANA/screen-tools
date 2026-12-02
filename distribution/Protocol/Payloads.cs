using System.IO.Compression;

namespace DeskTools.Releases;

public static class Payloads
{
    public static void CopyBounded(Stream input, Stream output, long size)
    {
        if (size < 0 || size > ReleaseIO.FileLimit)
            throw new InvalidDataException("文件大小超出限制。");
        var buffer = new byte[128 * 1024];
        for (int read; (read = input.Read(buffer, 0, buffer.Length)) != 0;)
        {
            if (read > size)
                throw new InvalidDataException("文件超出清单大小。");
            output.Write(buffer, 0, read);
            size -= read;
        }
        if (size != 0)
            throw new EndOfStreamException("文件下载不完整。");
    }

    public static void Inflate(string archive, string destination, PayloadFile file)
    {
        Directory.CreateDirectory(Path.GetDirectoryName(destination)!);
        using (var input = new GZipStream(File.OpenRead(archive), CompressionMode.Decompress))
        using (var output = File.Create(destination))
            CopyBounded(input, output, file.Size);
        if (!ReleaseIO.Matches(destination, file.Sha256, file.Size))
            throw new InvalidDataException("更新文件校验失败：" + file.Path);
    }

    public static bool VerifiedTree(string root, PayloadFile[] files)
    {
        if (!Directory.Exists(root) || File.GetAttributes(root).HasFlag(FileAttributes.ReparsePoint))
            return false;
        var remaining = files.ToDictionary(file => file.Path, StringComparer.OrdinalIgnoreCase);
        var directories = new Stack<string>();
        directories.Push(root);
        while (directories.TryPop(out var directory))
            foreach (var path in Directory.EnumerateFileSystemEntries(directory))
            {
                var attributes = File.GetAttributes(path);
                if (attributes.HasFlag(FileAttributes.ReparsePoint))
                    return false;
                if (attributes.HasFlag(FileAttributes.Directory))
                {
                    directories.Push(path);
                    continue;
                }
                var relative = Path.GetRelativePath(root, path).Replace(Path.DirectorySeparatorChar, '/');
                if (!remaining.Remove(relative, out var file) || !ReleaseIO.Matches(path, file.Sha256, file.Size))
                    return false;
            }
        return remaining.Count == 0;
    }

    public static void ExtractPlugin(string archive, string destination, PluginRelease release)
    {
        ReleaseIO.ValidateFiles(release.Files, release.Entry);
        if (!release.Entry.EndsWith(".exe", StringComparison.OrdinalIgnoreCase) || release.Protocol != 1)
            throw new InvalidDataException("插件启动协议无效。");
        var remaining = release.Files.ToDictionary(file => file.Path, StringComparer.OrdinalIgnoreCase);
        using var zip = ZipFile.OpenRead(archive);
        foreach (var entry in zip.Entries)
        {
            if (!remaining.Remove(entry.FullName, out var expected) ||
                entry.Length != expected.Size || ((entry.ExternalAttributes >> 16) & 0xF000) == 0xA000 ||
                (entry.ExternalAttributes & (int)FileAttributes.ReparsePoint) != 0)
                throw new InvalidDataException("插件包中存在意外的文件：" + entry.FullName);
            var path = ReleaseIO.SafePath(destination, expected.Path);
            Directory.CreateDirectory(Path.GetDirectoryName(path)!);
            using (var input = entry.Open())
            using (var output = File.Create(path))
                CopyBounded(input, output, expected.Size);
            if (!ReleaseIO.Matches(path, expected.Sha256, expected.Size))
                throw new InvalidDataException("插件文件校验失败：" + expected.Path);
        }
        if (remaining.Count != 0)
            throw new InvalidDataException("插件包缺少清单内的文件。");
    }
}
