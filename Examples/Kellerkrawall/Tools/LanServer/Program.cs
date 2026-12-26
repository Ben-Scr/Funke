// Serves the web build in the local network and passes the players' small state objects around.
// Usage: dotnet run -- [folder with index.html] [port]
using System.Collections.Concurrent;
using System.Net;
using System.Net.NetworkInformation;
using System.Net.Sockets;
using System.Security.Cryptography;
using System.Security.Cryptography.X509Certificates;
using System.Text.Json;
using System.Threading.Channels;
using Microsoft.Extensions.FileProviders;

const int MaxPresenceBytes = 8 * 1024, MaxPeers = 32;

string folder = Path.GetFullPath(args.Length > 0 ? args[0] : "game");
int port = args.Length > 1 ? int.Parse(args[1]) : 7777;
if (!File.Exists(Path.Combine(folder, "index.html")))
{
    Console.Error.WriteLine($"Kein Spiel in {folder}. Gib den Ordner mit der index.html an.");
    return 1;
}

IPAddress[] addresses = NetworkInterface.GetAllNetworkInterfaces()
    .Where(n => n.OperationalStatus == OperationalStatus.Up && n.NetworkInterfaceType != NetworkInterfaceType.Loopback)
    // Adapters without a gateway belong to virtual machines and lead nowhere for other devices.
    .OrderByDescending(n => n.GetIPProperties().GatewayAddresses.Count)
    .SelectMany(n => n.GetIPProperties().UnicastAddresses).Select(a => a.Address)
    .Where(a => a.AddressFamily == AddressFamily.InterNetwork && IsLocal(a)).Distinct().ToArray();
string[] urls = addresses.Take(2).Select(a => $"http://{a}:{port}").ToArray();

var builder = WebApplication.CreateBuilder(new WebApplicationOptions { ContentRootPath = folder });
builder.Logging.SetMinimumLevel(LogLevel.Warning).AddFilter("Microsoft.Extensions.Hosting", LogLevel.None);
builder.WebHost.ConfigureKestrel(k =>
{
    k.Limits.MaxRequestBodySize = MaxPresenceBytes;
    k.ListenAnyIP(port);
    // WebGPU exists only on secure pages, so the game itself always runs over HTTPS.
    k.ListenAnyIP(port + 1, o => o.UseHttps(LoadCertificate(addresses)));
});
var app = builder.Build();
var peers = new ConcurrentDictionary<string, Peer>();
int lastId = 0;

app.Use(async (context, next) =>
{
    if (context.Connection.RemoteIpAddress is not { } remote || !IsLocal(remote)) { context.Response.StatusCode = 403; return; }
    if (!context.Request.IsHttps) { context.Response.Redirect($"https://{context.Request.Host.Host}:{port + 1}/"); return; }
    context.Response.Headers.CacheControl = "no-cache";
    await next();
});

app.MapGet("/lan/info", () => Results.Json(new { kellerkrawall = true, urls }));

app.MapGet("/lan/events", async (HttpContext context, string key) =>
{
    if (key.Length is < 16 or > 64 || peers.Count >= MaxPeers) { context.Response.StatusCode = 400; return; }
    // A page that reconnects brings its old key and keeps its seat.
    var peer = new Peer(peers.TryGetValue(key, out var old) ? old.Id : "p" + Interlocked.Increment(ref lastId));
    peer.Presence = old?.Presence;
    peers[key] = peer;
    context.Response.ContentType = "text/event-stream";
    peer.Send("hello", new { me = peer.Id, peers = peers.Values.Where(p => p.Presence is not null).ToDictionary(p => p.Id, p => p.Presence) });
    try
    {
        while (true)
        {
            using var beat = CancellationTokenSource.CreateLinkedTokenSource(context.RequestAborted);
            beat.CancelAfter(TimeSpan.FromSeconds(10));
            string message;
            try { message = await peer.Outbox.Reader.ReadAsync(beat.Token); }
            catch (OperationCanceledException) when (!context.RequestAborted.IsCancellationRequested) { message = ": still here\n\n"; }
            await context.Response.WriteAsync(message, context.RequestAborted);
            await context.Response.Body.FlushAsync(context.RequestAborted);
        }
    }
    catch (Exception e) when (e is OperationCanceledException or IOException) { }
    finally { if (peers.TryRemove(new KeyValuePair<string, Peer>(key, peer))) Broadcast("left", new { id = peer.Id }); }
});

app.MapPost("/lan/presence", async (HttpContext context, string key) =>
{
    if (!peers.TryGetValue(key, out var peer)) return Results.NotFound();
    try { peer.Presence = await JsonSerializer.DeserializeAsync<JsonElement>(context.Request.Body); }
    catch (JsonException) { return Results.BadRequest(); }
    Broadcast("set", new { id = peer.Id, p = peer.Presence });
    return Results.NoContent();
});

var files = new PhysicalFileProvider(folder);
app.UseDefaultFiles(new DefaultFilesOptions { FileProvider = files });
app.UseStaticFiles(new StaticFileOptions { FileProvider = files });

try { await app.StartAsync(); }
catch (IOException)
{
    Console.Error.WriteLine($"Port {port} oder {port + 1} ist schon belegt. Häng einen anderen an, zum Beispiel {port + 100}.");
    return 1;
}
Console.WriteLine("Kellerkrawall läuft im lokalen Netzwerk.");
foreach (string url in urls.DefaultIfEmpty($"http://localhost:{port}")) Console.WriteLine($"  {url}");
Console.WriteLine("Der Browser warnt einmal vor dem selbst erstellten Zertifikat: Erweitert, dann trotzdem öffnen.");
Console.WriteLine("Beenden mit Strg+C.");
await app.WaitForShutdownAsync();
return 0;

void Broadcast(string kind, object data) { foreach (var p in peers.Values) p.Send(kind, data); }

static bool IsLocal(IPAddress address)
{
    if (address.IsIPv4MappedToIPv6) address = address.MapToIPv4();
    if (IPAddress.IsLoopback(address) || address.IsIPv6LinkLocal || address.IsIPv6UniqueLocal) return true;
    byte[] b = address.GetAddressBytes();
    return b.Length == 4 && (b[0] == 10 || (b[0] == 172 && b[1] is >= 16 and <= 31) || (b[0] == 192 && b[1] == 168) || (b[0] == 169 && b[1] == 254));
}

// Kept between starts, so every device has to accept it only once per address.
static X509Certificate2 LoadCertificate(IPAddress[] addresses)
{
    string directory = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData, Environment.SpecialFolderOption.Create), "Kellerkrawall");
    string file = Path.Combine(directory, "lan-" + string.Join("_", addresses.Select(a => a.ToString()).Order()) + ".pfx");
    if (File.Exists(file))
    {
        var stored = X509CertificateLoader.LoadPkcs12FromFile(file, null);
        if (stored.NotAfter > DateTime.Now.AddDays(7)) return stored;
        stored.Dispose();
    }
    using var key = ECDsa.Create(ECCurve.NamedCurves.nistP256);
    var request = new CertificateRequest("CN=Kellerkrawall LAN", key, HashAlgorithmName.SHA256);
    var names = new SubjectAlternativeNameBuilder();
    names.AddDnsName("localhost"); names.AddIpAddress(IPAddress.Loopback);
    foreach (var address in addresses) names.AddIpAddress(address);
    request.CertificateExtensions.Add(names.Build());
    request.CertificateExtensions.Add(new X509EnhancedKeyUsageExtension([new Oid("1.3.6.1.5.5.7.3.1")], false));
    using var fresh = request.CreateSelfSigned(DateTimeOffset.Now.AddDays(-1), DateTimeOffset.Now.AddDays(365));
    byte[] packed = fresh.Export(X509ContentType.Pfx);
    Directory.CreateDirectory(directory);
    File.WriteAllBytes(file, packed);
    if (!OperatingSystem.IsWindows()) File.SetUnixFileMode(file, UnixFileMode.UserRead | UnixFileMode.UserWrite);
    return X509CertificateLoader.LoadPkcs12(packed, null);
}

sealed class Peer(string id)
{
    public string Id { get; } = id;
    public JsonElement? Presence { get; set; }
    public Channel<string> Outbox { get; } = Channel.CreateBounded<string>(new BoundedChannelOptions(256) { FullMode = BoundedChannelFullMode.DropOldest });
    public void Send(string kind, object data) => Outbox.Writer.TryWrite($"event: {kind}\ndata: {JsonSerializer.Serialize(data)}\n\n");
}
