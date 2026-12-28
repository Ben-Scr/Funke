using System.Buffers.Binary;
using System.IO.Compression;
using System.Net;
using System.Net.Http.Json;
using System.Net.Sockets;
using System.Text.Json;
using System.Text.Json.Serialization;

// Funke-PackageTool: Lightweight CLI for package operations.
// Called by the engine via _popen(). All output is JSON to stdout, errors to stderr.
// Stateless — every invocation is independent.

var handler = new HttpClientHandler { AllowAutoRedirect = true };
using var http = new HttpClient(handler);
http.DefaultRequestHeaders.UserAgent.ParseAdd("Funke-PackageTool/1.0");
http.Timeout = TimeSpan.FromSeconds(15);

var jsonOpts = new JsonSerializerOptions
{
    PropertyNamingPolicy = JsonNamingPolicy.CamelCase,
    DefaultIgnoreCondition = JsonIgnoreCondition.WhenWritingNull,
    WriteIndented = false
};

if (args.Length == 0)
{
    Console.Error.WriteLine("Usage: Funke-PackageTool <command> [args]");
    Console.Error.WriteLine("Commands: nuget-search, nuget-versions, github-index, github-download, unzip, zip, registry-fetch, registry-download");
    return 1;
}

try
{
    return args[0] switch
    {
        "nuget-search" => await NuGetSearch(args),
        "nuget-versions" => await NuGetVersions(args),
        "github-index" => await GitHubIndex(args),
        "github-download" => await GitHubDownload(args),
        "thumbnail-download" => await ThumbnailDownload(args),
        "unzip" => Unzip(args),
        "zip" => Zip(args),
        "registry-fetch" => await RegistryFetch(args),
        "registry-download" => await RegistryDownload(args),
        _ => Error($"Unknown command: {args[0]}")
    };
}
catch (HttpRequestException ex)
{
    Console.Error.WriteLine($"Network error: {ex.Message}");
    Console.WriteLine("[]");
    return 1;
}
catch (TaskCanceledException)
{
    Console.Error.WriteLine("Request timed out");
    Console.WriteLine("[]");
    return 1;
}
catch (Exception ex)
{
    Console.Error.WriteLine($"Error: {ex.Message}");
    return 1;
}


// ── NuGet v3 Search ──────────────────────────────────────────────

async Task<int> NuGetSearch(string[] args)
{
    if (args.Length < 2) return Error("Usage: nuget-search <query> [--take N]");

    string query = args[1];
    int take = 20;

    for (int i = 2; i < args.Length - 1; i++)
    {
        if (args[i] == "--take" && int.TryParse(args[i + 1], out int t))
            take = t;
    }

    string url = $"https://azuresearch-usnc.nuget.org/query?q={Uri.EscapeDataString(query)}&take={take}&prerelease=false&semVerLevel=2.0.0";
    var response = await http.GetFromJsonAsync<NuGetSearchResponse>(url);

    if (response?.Data == null)
    {
        Console.WriteLine("[]");
        return 0;
    }

    var results = response.Data.Select(p => new
    {
        id = p.Id,
        version = p.Version,
        description = Truncate(p.Description, 200),
        authors = string.Join(", ", p.Authors ?? []),
        downloads = p.TotalDownloads,
        verified = p.Verified
    });

    Console.WriteLine(JsonSerializer.Serialize(results, jsonOpts));
    return 0;
}


// ── NuGet v3 Versions ────────────────────────────────────────────

async Task<int> NuGetVersions(string[] args)
{
    if (args.Length < 2) return Error("Usage: nuget-versions <packageId>");

    string packageId = args[1].ToLowerInvariant();
    string url = $"https://api.nuget.org/v3-flatcontainer/{packageId}/index.json";
    var response = await http.GetFromJsonAsync<NuGetVersionsResponse>(url);

    if (response?.Versions == null)
    {
        Console.WriteLine("[]");
        return 0;
    }

    // Return newest first
    var versions = response.Versions.AsEnumerable().Reverse().Take(30);
    Console.WriteLine(JsonSerializer.Serialize(versions, jsonOpts));
    return 0;
}


// ── GitHub Funke Fetch ───────────────────────────────────────────

async Task<int> GitHubIndex(string[] args)
{
    if (args.Length < 2) return Error("Usage: github-index <url>");

    string url = args[1];
    string json = await http.GetStringAsync(url);
    Console.WriteLine(json);
    return 0;
}


// ── GitHub File Download ─────────────────────────────────────────
//
// Streams the response body to disk in 64 KB chunks and emits a JSON
// progress line per ~100 ms so callers can show a real progress bar.
// Uses a dedicated HttpClient with an infinite timeout — the top-level
// `http` client has a 15 s timeout that would kill any non-trivial
// download. Errors propagate as exceptions and are reported by the
// outer try/catch.

async Task<int> ThumbnailDownload(string[] args)
{
    if (args.Length != 3 || !Uri.TryCreate(args[1], UriKind.Absolute, out var uri)
        || !IsPermittedThumbnailUri(uri)) return Error("Invalid thumbnail URL.");
    const int limit = 8 * 1024 * 1024;
    using var cancel = new CancellationTokenSource(TimeSpan.FromSeconds(8));
    using var thumbnailHandler = new SocketsHttpHandler
    {
        AllowAutoRedirect = false,
        UseProxy = false,
        ConnectCallback = ConnectThumbnailHost
    };
    using var thumbnailHttp = new HttpClient(thumbnailHandler);
    thumbnailHttp.DefaultRequestHeaders.UserAgent.ParseAdd("Funke-PackageTool/1.0");
    using var response = await GetThumbnailResponse(thumbnailHttp, uri, cancel.Token);
    response.EnsureSuccessStatusCode();
    if (response.Content.Headers.ContentLength > limit) return Error("Thumbnail exceeds 8 MiB.");
    bool success = false;
    try
    {
        await using var input = await response.Content.ReadAsStreamAsync(cancel.Token);
        await using var output = File.Create(args[2]);
        var buffer = new byte[16384];
        int total = 0, read;
        while ((read = await input.ReadAsync(buffer, cancel.Token)) != 0)
        {
            total += read;
            if (total > limit) return Error("Thumbnail exceeds 8 MiB.");
            await output.WriteAsync(buffer.AsMemory(0, read), cancel.Token);
        }
        success = true;
        return 0;
    }
    finally { if (!success) File.Delete(args[2]); }
}

static bool IsPermittedThumbnailUri(Uri uri)
{
    if (!uri.Scheme.Equals(Uri.UriSchemeHttps, StringComparison.OrdinalIgnoreCase)
        || uri.HostNameType != UriHostNameType.Dns
        || uri.Port != 443
        || !string.IsNullOrEmpty(uri.UserInfo)) return false;

    // Asset Library media is curated on GitHub. Exact host matching prevents
    // lookalike domains while retaining the hosts used by GitHub content URLs.
    return IsAllowedThumbnailHost(uri.IdnHost);
}

static bool IsAllowedThumbnailHost(string host)
{
    return host.Equals("github.com", StringComparison.OrdinalIgnoreCase)
        || host.Equals("raw.githubusercontent.com", StringComparison.OrdinalIgnoreCase)
        || host.Equals("objects.githubusercontent.com", StringComparison.OrdinalIgnoreCase)
        || host.Equals("codeload.github.com", StringComparison.OrdinalIgnoreCase)
        || host.Equals("media.githubusercontent.com", StringComparison.OrdinalIgnoreCase)
        || host.Equals("user-images.githubusercontent.com", StringComparison.OrdinalIgnoreCase)
        || host.Equals("private-user-images.githubusercontent.com", StringComparison.OrdinalIgnoreCase)
        || host.Equals("release-assets.githubusercontent.com", StringComparison.OrdinalIgnoreCase);
}

static bool IsRedirect(HttpStatusCode status)
{
    int code = (int)status;
    return code is 300 or 301 or 302 or 303 or 307 or 308;
}

static async Task<HttpResponseMessage> GetThumbnailResponse(HttpClient client, Uri initialUri,
    CancellationToken cancellationToken)
{
    const int maxRedirects = 5;
    Uri current = initialUri;
    for (int redirects = 0; ; redirects++)
    {
        if (!IsPermittedThumbnailUri(current))
            throw new HttpRequestException("Thumbnail redirect target is not permitted.");

        using var request = new HttpRequestMessage(HttpMethod.Get, current);
        var response = await client.SendAsync(request, HttpCompletionOption.ResponseHeadersRead,
            cancellationToken);
        if (!IsRedirect(response.StatusCode)) return response;

        Uri? location = response.Headers.Location;
        response.Dispose();
        if (location == null || redirects == maxRedirects
            || !Uri.TryCreate(current, location, out var next)
            || !IsPermittedThumbnailUri(next))
            throw new HttpRequestException("Thumbnail redirect target is not permitted.");
        current = next;
    }
}

static async ValueTask<Stream> ConnectThumbnailHost(SocketsHttpConnectionContext context,
    CancellationToken cancellationToken)
{
    string host = context.DnsEndPoint.Host;
    int port = context.DnsEndPoint.Port;
    if (port != 443 || !IsAllowedThumbnailHost(host))
        throw new HttpRequestException("Thumbnail connection target is not permitted.");

    IPAddress[] addresses;
    try
    {
        addresses = await Dns.GetHostAddressesAsync(host, cancellationToken);
    }
    catch (Exception ex) when (ex is not OperationCanceledException)
    {
        throw new HttpRequestException("Thumbnail host could not be resolved.", ex);
    }
    if (addresses.Length == 0 || addresses.Any(address => !IsPublicAddress(address)))
        throw new HttpRequestException("Thumbnail URL resolves to a blocked network address.");

    Exception? lastError = null;
    foreach (IPAddress address in addresses)
    {
        var socket = new Socket(address.AddressFamily, SocketType.Stream, ProtocolType.Tcp);
        try
        {
            await socket.ConnectAsync(new IPEndPoint(address, port), cancellationToken);
            return new NetworkStream(socket, ownsSocket: true);
        }
        catch (OperationCanceledException)
        {
            socket.Dispose();
            throw;
        }
        catch (Exception ex) when (ex is not OperationCanceledException)
        {
            lastError = ex;
            socket.Dispose();
        }
    }
    cancellationToken.ThrowIfCancellationRequested();
    throw new HttpRequestException("Thumbnail host could not be reached.", lastError);
}

static bool IsPublicAddress(IPAddress address)
{
    if (address.IsIPv4MappedToIPv6) address = address.MapToIPv4();
    byte[] bytes = address.GetAddressBytes();
    if (address.AddressFamily == AddressFamily.InterNetwork)
    {
        byte a = bytes[0], b = bytes[1], c = bytes[2];
        return a != 0
            && a != 10
            && !(a == 100 && b >= 64 && b <= 127)
            && a != 127
            && !(a == 169 && b == 254)
            && !(a == 172 && b >= 16 && b <= 31)
            && !(a == 192 && b == 0 && (c == 0 || c == 2))
            && !(a == 192 && b == 88 && c == 99)
            && !(a == 192 && b == 168)
            && !(a == 198 && (b == 18 || b == 19))
            && !(a == 198 && b == 51 && c == 100)
            && !(a == 203 && b == 0 && c == 113)
            && a < 224;
    }

    if (address.AddressFamily != AddressFamily.InterNetworkV6 || IPAddress.IsLoopback(address))
        return false;

    // Public IPv6 unicast is 2000::/3. Exclude special-use and documentation ranges.
    bool globalUnicast = (bytes[0] & 0xe0) == 0x20;
    bool special2001 = bytes[0] == 0x20 && bytes[1] == 0x01 && bytes[2] < 0x02;
    bool documentation = (bytes[0] == 0x20 && bytes[1] == 0x01
            && bytes[2] == 0x0d && bytes[3] == 0xb8)
        || (bytes[0] == 0x3f && (bytes[1] & 0xf0) == 0xf0);
    bool sixToFour = bytes[0] == 0x20 && bytes[1] == 0x02;
    return globalUnicast && !special2001 && !documentation && !sixToFour;
}

async Task<int> GitHubDownload(string[] args)
{
    if (args.Length < 3) return Error("Usage: github-download <url> <outputPath> [expectedSha256]");

    string url = args[1];
    string outputPath = args[2];
    string expectedSha = args.Length >= 4 ? args[3].Trim().ToLowerInvariant() : "";
    if (!string.IsNullOrEmpty(expectedSha) && !IsSha256Hex(expectedSha))
        return Error("Expected SHA-256 must be exactly 64 hexadecimal characters.");

    string? dir = Path.GetDirectoryName(outputPath);
    if (!string.IsNullOrEmpty(dir)) Directory.CreateDirectory(dir);
    string temporary = outputPath + "." + Guid.NewGuid().ToString("N") + ".tmp";
    try
    {
        long copied = await DownloadBounded(url, temporary);
        if (!string.IsNullOrEmpty(expectedSha))
        {
            string actualSha = await ComputeSha256(temporary);
            if (actualSha != expectedSha) return Error($"SHA-256 mismatch (expected {expectedSha}, got {actualSha})");
        }
        File.Move(temporary, outputPath, overwrite: true);
        Console.WriteLine(JsonSerializer.Serialize(new { @event = "complete", success = true, path = outputPath, size = copied }, jsonOpts));
        return 0;
    }
    finally { if (File.Exists(temporary)) File.Delete(temporary); }
}


// ── Local Zip Packing ────────────────────────────────────────────
//
// Packs <projectDir> into <outZip>. Files land at the zip root (no
// wrapper folder) — that's the shape the launcher's asset-library
// importer expects to find `project.json` at. Excludes the
// build/IDE noise that PublishProject.py also strips: `bin/`, `obj/`,
// `.vs/`, `.vscode/`, `__pycache__/`, `.idea/`, plus `*.user`, `*.suo`,
// `.DS_Store`, `Thumbs.db`.
//
// Refuses to overwrite an existing output zip — callers stage to a
// unique temp name and rename on success.

int Zip(string[] args)
{
    if (args.Length < 3) return Error("Usage: zip <projectDir> <outZip>");

    string projectDir = args[1];
    string outZip = args[2];

    if (!Directory.Exists(projectDir))
        return Error($"Project dir not found: {projectDir}");
    if (File.Exists(outZip))
        return Error($"Output zip already exists: {outZip}");

    var excludedDirs = new HashSet<string>(StringComparer.OrdinalIgnoreCase)
    {
        "bin", "obj", ".vs", ".vscode", "__pycache__", ".idea",
    };
    string[] excludedGlobs = { "*.user", "*.suo", ".DS_Store", "Thumbs.db" };

    static bool MatchesGlob(string name, string[] globs)
    {
        foreach (var g in globs)
        {
            // Trivial fnmatch for `*.ext` and exact-match patterns.
            if (g.StartsWith("*."))
            {
                if (name.EndsWith(g.Substring(1), StringComparison.OrdinalIgnoreCase))
                    return true;
            }
            else if (string.Equals(g, name, StringComparison.OrdinalIgnoreCase))
            {
                return true;
            }
        }
        return false;
    }

    string? outDir = Path.GetDirectoryName(outZip);
    if (!string.IsNullOrEmpty(outDir)) Directory.CreateDirectory(outDir);

    // PNG and Ogg usually contain compressed data. Check a block away from
    // the headers so lightly compressed exports still benefit from Deflate.
    const int sampleSize = 32 * 1024;
    byte[]? sample = null;
    CompressionLevel ZipLevel(FileInfo file, FileStream input)
    {
        if ((!file.Extension.Equals(".png", StringComparison.OrdinalIgnoreCase)
             && !file.Extension.Equals(".ogg", StringComparison.OrdinalIgnoreCase))
            || input.Length < 8 * sampleSize)
            return CompressionLevel.Optimal;

        sample ??= new byte[sampleSize];
        input.Position = (input.Length - sampleSize) / 2;
        input.ReadExactly(sample);
        input.Position = 0;
        using var compressed = new MemoryStream(sampleSize + 1024);
        using (var probe = new DeflateStream(compressed, CompressionLevel.Optimal, leaveOpen: true))
            probe.Write(sample);
        return compressed.Length * 100 < sampleSize * 98
            ? CompressionLevel.Optimal : CompressionLevel.NoCompression;
    }

    int fileCount = 0;
    using (var zip = ZipFile.Open(outZip, ZipArchiveMode.Create))
    {
        var rootInfo = new DirectoryInfo(projectDir);
        // BFS so we can prune excluded directories without recursing.
        var queue = new Queue<DirectoryInfo>();
        queue.Enqueue(rootInfo);
        while (queue.Count > 0)
        {
            var current = queue.Dequeue();
            foreach (var sub in current.EnumerateDirectories())
            {
                if (!excludedDirs.Contains(sub.Name)) queue.Enqueue(sub);
            }
            foreach (var file in current.EnumerateFiles())
            {
                if (MatchesGlob(file.Name, excludedGlobs)) continue;

                string rel = Path.GetRelativePath(rootInfo.FullName, file.FullName)
                    .Replace('\\', '/');
                using var src = file.OpenRead();
                var entry = zip.CreateEntry(rel, ZipLevel(file, src));
                using var dst = entry.Open();
                src.CopyTo(dst);
                fileCount++;
            }
        }
    }

    long size = new FileInfo(outZip).Length;
    Console.WriteLine(JsonSerializer.Serialize(new
    {
        @event = "complete",
        success = true,
        outZip,
        size,
        fileCount,
    }, jsonOpts));
    return 0;
}


// ── Local Zip Extraction ─────────────────────────────────────────
//
// Extracts <archive> into <outDir>. <outDir> is created if missing.
// Refuses to overwrite existing files (the asset-library worker stages
// into a fresh dir per download, so overwrite would mask a bug rather
// than be useful). System.IO.Compression is in-box on .NET 10.

int Unzip(string[] args)
{
    if (args.Length < 3) return Error("Usage: unzip <archive> <outDir>");

    string archive = args[1];
    string outDir = args[2];

    if (!File.Exists(archive))
        return Error($"Archive not found: {archive}");

    outDir = Path.GetFullPath(outDir);
    RejectLinkedPath(outDir);
    if (Directory.Exists(outDir) && Directory.EnumerateFileSystemEntries(outDir).Any())
        return Error("Extraction destination must be absent or empty.");
    string parent = Path.GetDirectoryName(outDir) ?? throw new InvalidDataException("Invalid extraction destination.");
    Directory.CreateDirectory(parent);
    string stage = Path.Combine(parent, ".extract-" + Guid.NewGuid().ToString("N") + ".tmp");
    try
    {
        ExtractArchiveBounded(archive, stage);
        RejectLinkedPath(outDir);
        if (Directory.Exists(outDir)) Directory.Delete(outDir, recursive: false);
        Directory.Move(stage, outDir);
        Console.WriteLine(JsonSerializer.Serialize(new { @event = "complete", success = true, outDir }, jsonOpts));
        return 0;
    }
    finally { if (Directory.Exists(stage)) Directory.Delete(stage, recursive: true); }
}


// ── Funke Registry Fetch ─────────────────────────────────────────
//
// Downloads the registry JSON (a small file — the global Funke package
// index) to `outputJsonPath`. Writing to disk lets the engine parse it
// with its own Json.hpp and cache it for offline reads, rather than
// having to capture stdout. Output is atomic: stage to a sibling .tmp
// then rename, so a half-written file never appears in the cache.

async Task<int> RegistryFetch(string[] args)
{
    if (args.Length < 3) return Error("Usage: registry-fetch <registryUrl> <outputJsonPath>");

    string url = args[1];
    string outputPath = args[2];

    string? dir = Path.GetDirectoryName(outputPath);
    if (!string.IsNullOrEmpty(dir))
        Directory.CreateDirectory(dir);

    // Handle network / status-code errors inline so we don't fall through to
    // the outer catch (which prints "[]" — a no-results sentinel for the NuGet
    // commands that would be noise here).
    try
    {
        string json = await http.GetStringAsync(url);

        string tempPath = Path.Combine(dir ?? "", $".registry-{Guid.NewGuid():N}.tmp");
        var output = new FileStream(tempPath, FileMode.CreateNew, FileAccess.Write, FileShare.None);
        try
        {
            await using (output)
            await using (var writer = new StreamWriter(output))
                await writer.WriteAsync(json);
            File.Move(tempPath, outputPath, overwrite: true);
        }
        catch
        {
            try { File.Delete(tempPath); } catch (IOException) { } catch (UnauthorizedAccessException) { }
            throw;
        }

        Console.WriteLine(JsonSerializer.Serialize(new
        {
            @event = "complete",
            success = true,
            path = outputPath,
            bytes = json.Length
        }, jsonOpts));
        return 0;
    }
    catch (HttpRequestException ex)
    {
        Console.Error.WriteLine($"Registry fetch failed: {ex.Message}");
        return 1;
    }
    catch (TaskCanceledException)
    {
        Console.Error.WriteLine("Registry fetch timed out.");
        return 1;
    }
}


// ── Funke Registry Download ──────────────────────────────────────
//
// Downloads a package zip, verifies its SHA-256 against `expectedSha256`
// (lowercase hex) and extracts it into `<destPackagesDir>/<topFolder>/`.
// `<destPackagesDir>` is conventionally `<project>/Packages` — the zip's
// single top-level folder becomes the installed package directory.
//
// Failure semantics mirror Localization::LanguageDownloader: never let
// a partial or unverified file land in the destination. Temp files are
// cleaned up in every failure path.
//
// The zip MUST contain exactly one top-level folder, and that folder
// MUST contain `funke-package.lua` at its root.

async Task<int> RegistryDownload(string[] args)
{
    if (args.Length < 4) return Error("Usage: registry-download <zipUrl> <expectedSha256> <destPackagesDir>");

    string zipUrl = args[1];
    string expectedSha = args[2].Trim().ToLowerInvariant();
    string destPackagesDir = args[3];
    if (!IsSha256Hex(expectedSha))
        return Error("Expected SHA-256 must be exactly 64 hexadecimal characters.");

    RejectLinkedPath(destPackagesDir);
    Directory.CreateDirectory(destPackagesDir);

    string token = Guid.NewGuid().ToString("N");
    string tempZip = Path.Combine(destPackagesDir, $".registry-{token}.zip.tmp");
    string tempExtract = Path.Combine(destPackagesDir, $".registry-{token}.extract.tmp");
    // Captured by Cleanup so a post-Move failure rolls back the install
    // and the next attempt doesn't hit "Package already installed."
    string? installedDirToRollback = null;

    void Cleanup()
    {
        try { if (File.Exists(tempZip)) File.Delete(tempZip); } catch { }
        try { if (Directory.Exists(tempExtract)) Directory.Delete(tempExtract, recursive: true); } catch { }
        try {
            if (installedDirToRollback != null && Directory.Exists(installedDirToRollback))
                Directory.Delete(installedDirToRollback, recursive: true);
        } catch { }
    }

    try
    {
        await DownloadBounded(zipUrl, tempZip);
        string actualSha = await ComputeSha256(tempZip);
        if (actualSha != expectedSha)
            return Error($"SHA-256 mismatch (expected {expectedSha}, got {actualSha})");
        ExtractArchiveBounded(tempZip, tempExtract);

        // 4. Locate the single top-level folder and verify it has funke-package.lua.
        string[] topDirs = Directory.GetDirectories(tempExtract);
        string[] topFiles = Directory.GetFiles(tempExtract);
        if (topDirs.Length != 1 || topFiles.Length != 0)
        {
            Cleanup();
            Console.Error.WriteLine("Invalid package zip: expected exactly one top-level folder containing the package");
            return 1;
        }

        string topDir = topDirs[0];
        string packageFolderName = Path.GetFileName(topDir);
        if (!IsSafePathComponent(packageFolderName))
        {
            Cleanup();
            Console.Error.WriteLine($"Invalid package zip: unsafe package folder name ({packageFolderName})");
            return 1;
        }
        string manifestPath = Path.Combine(topDir, "funke-package.lua");
        if (!File.Exists(manifestPath))
        {
            Cleanup();
            Console.Error.WriteLine($"Invalid package zip: funke-package.lua not found at {packageFolderName}/");
            return 1;
        }

        // 5. Move the extracted folder into <destPackagesDir>/<packageFolderName>/.
        string destPackageDir = Path.Combine(destPackagesDir, packageFolderName);
        if (Directory.Exists(destPackageDir))
        {
            Cleanup();
            Console.Error.WriteLine($"Package already installed: {packageFolderName}. Uninstall first to reinstall.");
            return 1;
        }

        Directory.Move(topDir, destPackageDir);
        installedDirToRollback = destPackageDir; // arm rollback in case of later failure

        // Cleanup the now-empty extract dir + temp zip.
        try { Directory.Delete(tempExtract, recursive: true); } catch { }
        try { File.Delete(tempZip); } catch { }

        // 6. Parse name + version from the manifest (best-effort regex; the
        // engine re-parses with its own loader after install). The manifest
        // was just moved out of tempExtract, so re-anchor the path to the
        // new install location before reading.
        string installedManifestPath = Path.Combine(destPackageDir, "funke-package.lua");
        string manifestText = await File.ReadAllTextAsync(installedManifestPath);
        string name = ExtractLuaField(manifestText, "name") ?? packageFolderName;
        string version = ExtractLuaField(manifestText, "version") ?? "";

        // Install succeeded — disarm the rollback so Cleanup() leaves it alone.
        installedDirToRollback = null;

        Console.WriteLine(JsonSerializer.Serialize(new
        {
            @event = "complete",
            success = true,
            name,
            version,
            installPath = destPackageDir
        }, jsonOpts));
        return 0;
    }
    catch (HttpRequestException ex)
    {
        Cleanup();
        Console.Error.WriteLine($"Registry download failed: {ex.Message}");
        return 1;
    }
    catch (TaskCanceledException)
    {
        Cleanup();
        Console.Error.WriteLine("Registry download timed out.");
        return 1;
    }
    catch (Exception ex)
    {
        Cleanup();
        Console.Error.WriteLine($"Registry download error: {ex.Message}");
        return 1;
    }
    finally { Cleanup(); }
}

async Task<long> DownloadBounded(string url, string destination)
{
    const long maxBytes = 512L * 1024L * 1024L;
    using var totalDeadline = new CancellationTokenSource(TimeSpan.FromMinutes(15));
    using var idleDeadline = CancellationTokenSource.CreateLinkedTokenSource(totalDeadline.Token);
    using var client = new HttpClient { Timeout = Timeout.InfiniteTimeSpan };
    client.DefaultRequestHeaders.UserAgent.ParseAdd("Funke-PackageTool/1.0");
    idleDeadline.CancelAfter(TimeSpan.FromSeconds(30));
    using var response = await client.GetAsync(url, HttpCompletionOption.ResponseHeadersRead, idleDeadline.Token);
    response.EnsureSuccessStatusCode();
    long? total = response.Content.Headers.ContentLength;
    if (total > maxBytes) throw new InvalidDataException($"Download exceeds the {maxBytes} byte limit.");
    await using var input = await response.Content.ReadAsStreamAsync(idleDeadline.Token);
    await using var output = new FileStream(destination, FileMode.CreateNew, FileAccess.Write, FileShare.None);
    var buffer = new byte[64 * 1024];
    long copied = 0;
    var lastEmit = DateTime.UtcNow - TimeSpan.FromSeconds(1);
    while (true)
    {
        idleDeadline.CancelAfter(TimeSpan.FromSeconds(30));
        int read = await input.ReadAsync(buffer, idleDeadline.Token);
        if (read == 0) break;
        if (read > maxBytes - copied) throw new InvalidDataException($"Download exceeds the {maxBytes} byte limit.");
        await output.WriteAsync(buffer.AsMemory(0, read), idleDeadline.Token);
        copied += read;
        if ((DateTime.UtcNow - lastEmit).TotalMilliseconds >= 100)
        {
            Console.WriteLine(JsonSerializer.Serialize(new {
                @event = "progress", stage = "download", bytes = copied, total,
                progress = total > 0 ? (double?)copied / total.Value : null
            }, jsonOpts));
            lastEmit = DateTime.UtcNow;
        }
    }
    if (total.HasValue && copied != total.Value) throw new InvalidDataException("Incomplete download.");
    return copied;
}

// macOS keeps /var, /tmp and /etc as root-owned links into /private; the temp directory sits behind /var.
string ResolveSystemLinks(string fullPath)
{
    if (!OperatingSystem.IsMacOS()) return fullPath;
    foreach (string alias in new[] { "/var", "/tmp", "/etc" })
        if (fullPath == alias || fullPath.StartsWith(alias + "/", StringComparison.Ordinal))
            return "/private" + fullPath;
    return fullPath;
}

void RejectLinkedPath(string path)
{
    for (var current = new DirectoryInfo(ResolveSystemLinks(Path.GetFullPath(path))); current != null; current = current.Parent)
        if (current.LinkTarget != null || (current.Exists && (current.Attributes & FileAttributes.ReparsePoint) != 0))
            throw new InvalidDataException($"Linked extraction destination is not supported: {current.FullName}");
}

void ExtractArchiveBounded(string archivePath, string destination)
{
    const long maxBytes = 2L * 1024L * 1024L * 1024L;
    const int maxEntries = 10000;
    using var archive = ZipFile.OpenRead(archivePath);
    if (archive.Entries.Count > maxEntries) throw new InvalidDataException($"Archive exceeds {maxEntries} entries.");
    var targets = new HashSet<string>(OperatingSystem.IsWindows() ? StringComparer.OrdinalIgnoreCase : StringComparer.Ordinal);
    var entries = new List<(ZipArchiveEntry Entry, string Relative, bool Directory)>();
    long declared = 0;
    foreach (var entry in archive.Entries)
    {
        string relative = entry.FullName.Replace('\\', '/');
        bool directory = relative.EndsWith('/');
        string[] segments = relative.TrimEnd('/').Split('/');
        int unixType = (entry.ExternalAttributes >> 16) & 0xF000;
        if ((unixType != 0 && unixType != 0x8000 && unixType != 0x4000)
            || (entry.ExternalAttributes & (int)FileAttributes.ReparsePoint) != 0)
            throw new InvalidDataException($"Archive link or special file is not supported: {entry.FullName}");
        foreach (string segment in segments)
        {
            string basename = segment.Split('.')[0].ToUpperInvariant();
            bool reserved = basename is "CON" or "PRN" or "AUX" or "NUL"
                || (basename.Length == 4 && (basename.StartsWith("COM") || basename.StartsWith("LPT"))
                    && basename[3] >= '1' && basename[3] <= '9');
            if (string.IsNullOrEmpty(segment) || segment is "." or ".." || segment.EndsWith('.') || segment.EndsWith(' ')
                || segment.Any(c => c < 32 || "<>:\"|?*".Contains(c)) || reserved)
                throw new InvalidDataException($"Unsafe archive path: {entry.FullName}");
        }
        string normalized = string.Join('/', segments);
        if (!targets.Add(normalized)) throw new InvalidDataException($"Duplicate archive path: {entry.FullName}");
        if (entry.Length < 0 || entry.Length > maxBytes - declared || (directory && entry.Length != 0))
            throw new InvalidDataException($"Archive exceeds {maxBytes} extracted bytes or has invalid directory data.");
        declared += entry.Length;
        entries.Add((entry, normalized, directory));
    }
    RejectLinkedPath(destination);
    Directory.CreateDirectory(destination);
    // ZipArchive has one input cursor. Read it sequentially, then checksum and write independent
    // files in parallel. Large entries stream through the same buffer without joining a batch.
    const int batchLimit = 16 * 1024 * 1024;
    const int maxBufferedEntry = 4 * 1024 * 1024;
    var buffer = new byte[Math.Clamp(declared, 64 * 1024, batchLimit)];
    var pending = new List<(string Target, int Start, int Length, uint Crc, string Name)>();
    var options = new ParallelOptions { MaxDegreeOfParallelism = Math.Min(4, Environment.ProcessorCount) };
    int used = 0;
    void FlushBatch()
    {
        if (pending.Count == 0) return;
        void WriteEntry(int index)
        {
            var file = pending[index];
            var bytes = buffer.AsSpan(file.Start, file.Length);
            if (~ZipChecksum.Update(uint.MaxValue, bytes) != file.Crc)
                throw new InvalidDataException($"Archive checksum mismatch: {file.Name}");
            Directory.CreateDirectory(Path.GetDirectoryName(file.Target)!);
            using var output = new FileStream(file.Target, FileMode.CreateNew, FileAccess.Write, FileShare.None);
            output.Write(bytes);
        }
        if (pending.Count == 1) WriteEntry(0);
        else Parallel.For(0, pending.Count, options, WriteEntry);
        pending.Clear();
        used = 0;
    }

    long extracted = 0;
    foreach (var item in entries)
    {
        string target = Path.Combine(destination, item.Relative.Replace('/', Path.DirectorySeparatorChar));
        if (item.Directory) { Directory.CreateDirectory(target); continue; }
        using var input = item.Entry.Open();
        if (item.Entry.Length <= maxBufferedEntry)
        {
            int length = (int)item.Entry.Length;
            if (pending.Count == 128 || length > buffer.Length - used) FlushBatch();
            if (length > maxBytes - extracted) throw new InvalidDataException("Archive extraction limit exceeded.");
            input.ReadExactly(buffer.AsSpan(used, length));
            if (input.ReadByte() != -1) throw new InvalidDataException("Archive data exceeds its declared size.");
            pending.Add((target, used, length, item.Entry.Crc32, item.Entry.FullName));
            used += length;
            extracted += length;
            continue;
        }

        FlushBatch();
        Directory.CreateDirectory(Path.GetDirectoryName(target)!);
        using var output = new FileStream(target, FileMode.CreateNew, FileAccess.Write, FileShare.None);
        long written = 0;
        uint crc = uint.MaxValue;
        int read;
        while ((read = input.Read(buffer)) != 0)
        {
            if (read > maxBytes - extracted || read > item.Entry.Length - written)
                throw new InvalidDataException("Archive data exceeds its declared size or extraction limit.");
            output.Write(buffer, 0, read);
            crc = ZipChecksum.Update(crc, buffer.AsSpan(0, read));
            extracted += read; written += read;
        }
        if (written != item.Entry.Length) throw new InvalidDataException("Truncated archive entry.");
        if (~crc != item.Entry.Crc32) throw new InvalidDataException($"Archive checksum mismatch: {item.Entry.FullName}");
    }
    FlushBatch();
}

bool IsSha256Hex(string value)
{
    return value.Length == 64 && value.All(Uri.IsHexDigit);
}

bool IsSafePathComponent(string value)
{
    if (string.IsNullOrWhiteSpace(value) || value == "." || value == ".."
        || value.Contains("..", StringComparison.Ordinal))
        return false;

    return value.IndexOfAny(Path.GetInvalidFileNameChars()) < 0
        && !value.Contains('/')
        && !value.Contains('\\')
        && !Path.IsPathRooted(value);
}

async Task<string> ComputeSha256(string path)
{
    using var sha = System.Security.Cryptography.SHA256.Create();
    await using var input = File.OpenRead(path);
    byte[] hash = await sha.ComputeHashAsync(input);
    return Convert.ToHexString(hash).ToLowerInvariant();
}

// Pulls a top-level string value from `funke-package.lua` for use in the
// install-success payload. Loose pattern match — the engine's loader is
// authoritative once the package is on disk.
string? ExtractLuaField(string lua, string field)
{
    var pattern = new System.Text.RegularExpressions.Regex(
        $@"\b{System.Text.RegularExpressions.Regex.Escape(field)}\s*=\s*""([^""\\]*(?:\\.[^""\\]*)*)""",
        System.Text.RegularExpressions.RegexOptions.None);
    var match = pattern.Match(lua);
    return match.Success ? match.Groups[1].Value : null;
}


// ── Helpers ──────────────────────────────────────────────────────

int Error(string msg)
{
    Console.Error.WriteLine(msg);
    return 1;
}

string Truncate(string? s, int max) =>
    s == null ? "" : s.Length <= max ? s : s[..max] + "...";


// Slicing-by-eight CRC-32 using the ZIP polynomial. Each table advances one more byte.
static class ZipChecksum
{
    static readonly uint[] Table = BuildTable();

    static uint[] BuildTable()
    {
        var table = new uint[8 * 256];
        for (int i = 0; i < 256; ++i)
        {
            uint value = (uint)i;
            for (int slice = 0; slice < 8; ++slice)
            {
                for (int bit = 0; bit < 8; ++bit)
                    value = (value >> 1) ^ ((value & 1) != 0 ? 0xEDB88320u : 0u);
                table[slice * 256 + i] = value;
            }
        }
        return table;
    }

    public static uint Update(uint crc, ReadOnlySpan<byte> data)
    {
        var table = Table;
        while (data.Length >= 8)
        {
            uint first = crc ^ BinaryPrimitives.ReadUInt32LittleEndian(data);
            crc = table[7 * 256 + (byte)first] ^ table[6 * 256 + (byte)(first >> 8)]
                ^ table[5 * 256 + (byte)(first >> 16)] ^ table[4 * 256 + (byte)(first >> 24)]
                ^ table[3 * 256 + data[4]] ^ table[2 * 256 + data[5]]
                ^ table[256 + data[6]] ^ table[data[7]];
            data = data[8..];
        }
        foreach (byte value in data) crc = (crc >> 8) ^ table[(byte)(crc ^ value)];
        return crc;
    }
}

// ── NuGet API response models ────────────────────────────────────

class NuGetSearchResponse
{
    [JsonPropertyName("data")]
    public List<NuGetPackageResult>? Data { get; set; }
}

class NuGetPackageResult
{
    [JsonPropertyName("id")]
    public string Id { get; set; } = "";

    [JsonPropertyName("version")]
    public string Version { get; set; } = "";

    [JsonPropertyName("description")]
    public string? Description { get; set; }

    [JsonPropertyName("authors")]
    public List<string>? Authors { get; set; }

    [JsonPropertyName("totalDownloads")]
    public long TotalDownloads { get; set; }

    [JsonPropertyName("verified")]
    public bool Verified { get; set; }
}

class NuGetVersionsResponse
{
    [JsonPropertyName("versions")]
    public List<string>? Versions { get; set; }
}
