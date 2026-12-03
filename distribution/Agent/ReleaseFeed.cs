using System.Net;
using System.Net.Http.Headers;
using DeskTools.Releases;
using static DeskTools.Releases.ReleaseIO;

namespace DeskTools.Agent;

internal sealed class ReleaseFeed
{
    private readonly Trust trust;
    private readonly Uri origin;
    private readonly string cache;
    private static readonly HttpClient Http = new(new HttpClientHandler { AllowAutoRedirect = false })
    {
        Timeout = TimeSpan.FromMinutes(3)
    };

    public ReleaseFeed(string settings, string cache)
    {
        trust = Load(settings, Json.Trust);
        Channel(trust.Channel);
        if (!Uri.TryCreate(trust.Origin, UriKind.Absolute, out var address) ||
            (address.Scheme != Uri.UriSchemeHttps &&
             !(trust.AllowLoopbackHttp && address.IsLoopback && address.Scheme == Uri.UriSchemeHttp)) ||
            address.UserInfo != "" || address.Query != "" || address.Fragment != "" || !address.AbsolutePath.EndsWith('/'))
            throw new InvalidDataException("下载站地址必须为 HTTPS 站点。");
        origin = address;
        this.cache = cache;
    }

    public string ArtifactKey => trust.ArtifactKey;

    public async Task<Catalog> Catalog()
    {
        var bytes = await Metadata($"catalog/{trust.Channel}.json");
        var catalog = Verify(bytes, Json.Catalog, trust.CatalogKey);
        if (catalog.Channel != trust.Channel || catalog.Sequence <= 0 || catalog.Expires <= DateTimeOffset.UtcNow)
            throw new InvalidDataException("发布目录已过期或渠道无效。");
        var path = Path.Combine(cache, trust.Channel + ".sequence.json");
        using var gate = await LocalPaths.WaitForLock(path + ".lock");
        var recorded = File.Exists(path) ? Load(path, Json.Int64) : 0;
        if (catalog.Sequence < recorded)
            throw new InvalidDataException("发布目录序号早于本机已验证的目录。");
        if (catalog.Sequence > recorded)
            Write(path, catalog.Sequence, Json.Int64);
        return catalog;
    }

    public async Task<byte[]> Metadata(string relative, Asset? expected = null, CancellationToken cancellation = default)
    {
        using var deadline = CancellationTokenSource.CreateLinkedTokenSource(cancellation);
        deadline.CancelAfter(TimeSpan.FromSeconds(15));
        using var response = await Http.GetAsync(Address(relative), HttpCompletionOption.ResponseHeadersRead, deadline.Token);
        response.EnsureSuccessStatusCode();
        var length = response.Content.Headers.ContentLength;
        if (length > MetadataLimit || expected?.Size > MetadataLimit)
            throw new InvalidDataException("发布元数据过大。");
        using var body = await response.Content.ReadAsStreamAsync(deadline.Token);
        using var buffer = new MemoryStream();
        var chunk = new byte[16 * 1024];
        for (int read; (read = await body.ReadAsync(chunk, deadline.Token)) > 0;)
        {
            if (buffer.Length + read > MetadataLimit)
                throw new InvalidDataException("发布元数据过大。");
            buffer.Write(chunk, 0, read);
        }
        var bytes = buffer.ToArray();
        if (expected != null)
            MatchAsset(bytes, expected);
        return bytes;
    }

    public async Task<string> Download(string relative, string key, long size, Action<long> progress,
        CancellationToken cancellation = default)
    {
        Hash(key);
        if (size < 0 || size > FileLimit)
            throw new InvalidDataException("下载大小超出限制。");
        var downloads = Path.Combine(cache, "downloads");
        Directory.CreateDirectory(downloads);
        var part = SafePath(downloads, key + ".partial");
        var offset = File.Exists(part) ? new FileInfo(part).Length : 0;
        if (offset == size && File.Exists(part))
            return part;
        if (offset > size)
        {
            File.Delete(part);
            offset = 0;
        }
        using var request = new HttpRequestMessage(HttpMethod.Get, Address(relative));
        if (offset > 0)
            request.Headers.Range = new RangeHeaderValue(offset, null);
        using var response = await Http.SendAsync(request, HttpCompletionOption.ResponseHeadersRead, cancellation);
        response.EnsureSuccessStatusCode();
        if (response.StatusCode == HttpStatusCode.PartialContent)
        {
            var range = response.Content.Headers.ContentRange;
            if (range?.From != offset || range.To != size - 1 || range.Length != size)
                throw new InvalidDataException("服务器断点响应不一致。");
        }
        else
            offset = 0;

        using var deadline = CancellationTokenSource.CreateLinkedTokenSource(cancellation);
        deadline.CancelAfter(TimeSpan.FromMinutes(30));
        using var input = await response.Content.ReadAsStreamAsync(deadline.Token);
        using var output = new FileStream(part, offset > 0 ? FileMode.Append : FileMode.Create);
        var buffer = new byte[128 * 1024];
        progress(offset);
        for (int read; (read = await input.ReadAsync(buffer, deadline.Token)) > 0;)
        {
            offset += read;
            if (offset > size)
                throw new InvalidDataException("服务器文件超出清单大小。");
            await output.WriteAsync(buffer.AsMemory(0, read), deadline.Token);
            progress(offset);
        }
        if (offset != size)
            throw new EndOfStreamException("下载中断，可重试。");
        return part;
    }

    public string Link(Asset asset) => Address(asset.Path).AbsoluteUri;

    private Uri Address(string relative)
    {
        SafePath(Path.GetTempPath().TrimEnd(Path.DirectorySeparatorChar), relative);
        return new Uri(origin, string.Join("/", relative.Split('/').Select(Uri.EscapeDataString)));
    }
}
