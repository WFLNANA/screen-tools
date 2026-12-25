using System.Net;
using System.Net.Http.Headers;
using DeskTools.Releases;
using static DeskTools.Releases.ReleaseIO;

namespace DeskTools.Agent;

internal sealed class ReleaseFeed
{
    private readonly Trust trust;
    private readonly Uri origin;
    private readonly Uri? cdn;
    private readonly string cache;
    private static readonly HttpClient Http = new(new HttpClientHandler { AllowAutoRedirect = false })
    {
        Timeout = TimeSpan.FromMinutes(3)
    };

    public ReleaseFeed(string settings, string cache)
    {
        trust = Load(settings, Json.Trust);
        Channel(trust.Channel);
        origin = BaseUri(trust.Origin);
        if (trust.CdnOrigin != null)
            cdn = BaseUri(trust.CdnOrigin);
        else if (origin.AbsoluteUri == "https://likeme.cc/desktools/downloads/")
            cdn = new Uri("https://dl.likeme.cc/desktools/downloads/");
        this.cache = cache;
    }

    private Uri BaseUri(string url)
    {
        if (!Uri.TryCreate(url, UriKind.Absolute, out var address) ||
            (address.Scheme != Uri.UriSchemeHttps &&
             !(trust.AllowLoopbackHttp && address.IsLoopback && address.Scheme == Uri.UriSchemeHttp)) ||
            address.UserInfo != "" || address.Query != "" || address.Fragment != "" || !address.AbsolutePath.EndsWith('/'))
            throw new InvalidDataException("下载站地址必须为 HTTPS 站点。");
        return address;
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
        // Mutable channel catalogs always come directly from the publisher.
        if (cdn != null && expected != null)
        {
            try { return await ReadMetadata(Address(relative, cdn), expected, cancellation); }
            catch (Exception e) when (RetryOrigin(e, cancellation)) { }
        }
        return await ReadMetadata(Address(relative), expected, cancellation);
    }

    private static bool RetryOrigin(Exception error, CancellationToken cancellation) =>
        !cancellation.IsCancellationRequested &&
        error is HttpRequestException or IOException or InvalidDataException or OperationCanceledException;

    private static async Task<byte[]> ReadMetadata(Uri url, Asset? expected, CancellationToken cancellation)
    {
        using var deadline = CancellationTokenSource.CreateLinkedTokenSource(cancellation);
        deadline.CancelAfter(TimeSpan.FromSeconds(15));
        using var response = await Http.GetAsync(url, HttpCompletionOption.ResponseHeadersRead, deadline.Token);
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

    public async Task<string> Download(string relative, string key, long size, Action<long> progress, Action<string> verify,
        CancellationToken cancellation = default)
    {
        Hash(key);
        if (size < 0 || size > FileLimit)
            throw new InvalidDataException("下载大小超出限制。");
        var downloads = Path.Combine(cache, "downloads");
        Directory.CreateDirectory(downloads);
        var part = SafePath(downloads, key + ".partial");
        async Task<string> Attempt(Uri url)
        {
            cancellation.ThrowIfCancellationRequested();
            await Receive(url, part, size, progress, cancellation);
            try { verify(part); }
            catch { File.Delete(part); throw; }
            return part;
        }
        if (cdn != null)
        {
            try { return await Attempt(Address(relative, cdn)); }
            catch (Exception e) when (RetryOrigin(e, cancellation))
            {
                // A partial edge response may contain corrupt bytes. Restart from the origin.
                File.Delete(part);
            }
        }
        return await Attempt(Address(relative));
    }

    private static async Task Receive(Uri url, string part, long size, Action<long> progress, CancellationToken cancellation)
    {
        var offset = File.Exists(part) ? new FileInfo(part).Length : 0;
        if (offset == size && File.Exists(part))
            return;
        if (offset > size)
        {
            File.Delete(part);
            offset = 0;
        }
        using var request = new HttpRequestMessage(HttpMethod.Get, url);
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
        else if (response.StatusCode == HttpStatusCode.OK)
            offset = 0;
        else
            throw new InvalidDataException("下载响应状态无效。");
        if (response.Content.Headers.ContentLength is long length && length != size - offset)
            throw new InvalidDataException("下载响应大小与清单不符。");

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
    }

    public async Task<string> Link(Asset asset)
    {
        if (cdn != null)
        {
            var url = Address(asset.Path, cdn);
            using var deadline = new CancellationTokenSource(TimeSpan.FromSeconds(5));
            using var request = new HttpRequestMessage(HttpMethod.Head, url);
            try
            {
                using var response = await Http.SendAsync(request, deadline.Token);
                if (response.StatusCode == HttpStatusCode.OK && response.Content.Headers.ContentLength == asset.Size)
                    return url.AbsoluteUri;
            }
            catch (Exception e) when (RetryOrigin(e, default)) { }
        }
        return Address(asset.Path).AbsoluteUri;
    }

    private Uri Address(string relative, Uri? root = null)
    {
        SafePath(Path.GetTempPath().TrimEnd(Path.DirectorySeparatorChar), relative);
        return new Uri(root ?? origin, string.Join("/", relative.Split('/').Select(Uri.EscapeDataString)));
    }
}
