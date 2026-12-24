---
name: funke-package-networking
description: "Use the Funke.Networking package from C#: host, dedicated server and client over UDP and WebSocket, typed messages, channels, connection approval, networked objects with spawn and ownership, NetworkTransform2D and 3D, LAN discovery. Use when adding multiplayer to a Funke game, when peers do not connect, messages do not arrive or objects do not move on other screens, and to know what the package does not do."
---

# Funke.Networking

## Install and state

- Published 1.0.0. Members marked "source only" need the unpublished source 1.0.1; check `version` in `Packages/Funke.Networking/funke-package.lua` (`funke-packages-guide`).
- C# only, namespace `Funke.Networking`. No module needed. On Android the package adds the `INTERNET` permission.
- Everything runs on the main thread, polled once per frame before `OnUpdate`. Handlers may touch entities.
- Client and server only; a host is a server plus a local player. Desktop, Android and iOS join over UDP or WebSocket and can host. Web joins over WebSocket only and cannot host.

## Sessions

| Member | Meaning |
|---|---|
| `NetworkManager.StartHost(settings = null)`, `StartServer(settings = null)` | `NetworkException` when the port is in use |
| `NetworkManager.StartClient(string address, string connectData = "", settings = null)` | `"192.168.0.5"`, `"host:7777"`, `"ws://host:7778"`, `"wss://host/game"` |
| `NetworkManager.Stop(reason = "Stopped")`, event `Stopped(reason)` | |
| `IsRunning`, `IsServer`, `IsClient`, `IsHost`, `LocalClientId`, `ServerClientId` (0) | a host is server and client; remote clients get ids 1, 2, ... |
| `NetworkServer.ClientConnected(client)`, `ClientDisconnected(client, reason)` | also fire for the host's own player |
| `NetworkClient.Connected`, `Disconnected(reason)` | results arrive as events; the reason is a sentence for players |
| `NetworkServer.Clients`, `GetClient(id)`, `Kick(client, reason)`, `NetworkClient.IsConnected`, `RoundTripMs` | |
| `NetworkServer.ConnectionApproval` | `Func<NetConnectRequest, string?>`: null accepts, a string rejects with that reason |
| `NetConnection` | `Id`, `Address`, `IsLocal`, `ConnectData`, `UserData`, `Send`, `Disconnect(reason)`; `Capabilities` (source only) |

`NetworkManager.Settings` (`NetworkSettings`): `GameId`, `ProtocolVersion` (1), `Port` (7777), `WebSocketPort` (7778, 0 turns browsers off), `MaxConnections` (16), `TickRate` (30), `ConnectTimeout` (5), `Timeout` (10), `ServerName`, `SimulatedLatencyMin`, `SimulatedLatencyMax`, `SimulatedPacketLoss` (UDP, for tests). Source only: the `MaxPending...` and `Max...PerPoll` budgets.

## Messages

A message is a struct or class implementing `INetMessage`. Write and read fields in the same order. Types are matched by full type name on both sides.

`NetWriter` has `Write(...)` overloads for `bool`, integers, `float`, `double`, `string`, the vector types, `Color` and nested messages, plus `WritePacked` and `WriteBytes`. `NetReader` has the matching `ReadBool`, `ReadInt`, `ReadFloat`, `ReadString`, `ReadVector2`, `ReadVector3`, `ReadColor`, `ReadPackedInt`, `ReadBytes`, `Read<T>()`.

| Call | Direction |
|---|---|
| `NetworkClient.Send(message, channel = NetChannel.Reliable)` | client to server |
| `NetworkServer.Send(client or clientId, message, channel)` | server to one client |
| `NetworkServer.SendToAll(message, channel, exceptClientId = -1)` | server to all |
| `NetworkServer.RegisterHandler<T>(Action<NetConnection, T>)`, `NetworkClient.RegisterHandler<T>(Action<T>)` | handlers, registered separately per side |

`NetChannel`: `Reliable` (once, in order, up to 1 MiB), `ReliableUnordered`, `Unreliable` and `Sequenced` (may be lost, at most 1000 bytes). Over WebSocket every channel is ordered TCP.

```csharp
using Funke;
using Funke.Networking;

public struct Chat : INetMessage
{
    public string Text;
    public void Serialize(NetWriter writer) => writer.Write(Text);
    public void Deserialize(NetReader reader) => Text = reader.ReadString();
}

public class Lobby : EntityScript
{
    public Entity PlayerPrefab = Entity.Invalid;   // prefab with NetworkObject and NetworkTransform2D

    public override void OnStart()
    {
        NetworkManager.Settings.GameId = "MyGame";
        NetworkServer.ConnectionApproval = request => request.ConnectData == "" ? "Pick a name first." : null;
        NetworkServer.ClientConnected += OnClientConnected;
        NetworkClient.Disconnected += OnDisconnected;
        NetworkServer.RegisterHandler<Chat>((from, chat) =>
            NetworkServer.SendToAll(new Chat { Text = $"{from.ConnectData}: {chat.Text}" }));
        NetworkClient.RegisterHandler<Chat>(chat => Log.Info(chat.Text));
    }

    public override void OnDestroy()
    {
        NetworkServer.ClientConnected -= OnClientConnected;
        NetworkClient.Disconnected -= OnDisconnected;
        NetworkManager.Stop();
    }

    public void Host() => NetworkManager.StartHost();
    public void Join(string address, string name) => NetworkManager.StartClient(address, connectData: name);
    public void Say(string text) => NetworkClient.Send(new Chat { Text = text });

    // Server only; also runs for the host's own player.
    private void OnClientConnected(NetConnection client)
        => NetworkServer.Spawn(PlayerPrefab, new Vector3(0f, 0f, 0f), 0f, ownerId: client.Id);

    private void OnDisconnected(string reason) => Log.Warn("Left the game: " + reason);
}
```

## Networked objects

A script on the player prefab moves it only where it is owned: start `OnUpdate` with `if (NetworkObject.Of(Entity) is not { IsOwner: true }) return;`.

| Member | Meaning |
|---|---|
| `NetworkServer.Spawn(Entity prefab, int ownerId = 0)` | instantiates on every peer, also for late joiners |
| `Spawn(prefab, Vector3 position, float rotation = 0f, ownerId)`, `Spawn(prefab, position, Vector3 rotation, ownerId)` | 2D, 3D |
| `NetworkServer.Despawn(Entity)`, `NetworkObject.Of(Entity)` | remove everywhere; the entity's `NetworkObject` or null |
| `OwnerId`, `IsOwner`, `IsSpawned`, `DestroyWithOwner` (true), `SetOwner(clientId)`, event `OwnerChanged` | the server changes the owner |
| `SendToServer`, `SendToClients`, `SendToOwner`, `SendToClient(client, …)` | per-object messages |
| `RegisterServerHandler<T>(Action<NetConnection, T>)`, `RegisterClientHandler<T>(Action<T>)` | the server handler accepts any connected sender |
| `RegisterServerHandler<T>(NetworkObjectAuthorization.OwnerOnly, handler)`, `RegisterPublicServerHandler<T>` | source only; also `ServerOnly`, `CustomAuthorization` |
| `NetworkTransform2D`, `NetworkTransform3D` | `Authority` (`NetAuthority.Server` or `Owner`), `SyncPosition`, `SyncRotation`, `SyncScale`, `InterpolationDelay`, `TeleportDistance`, `Teleport()` |

Scene entities with a `NetworkObject` script are linked across peers by their scene GUID. Script class names in scene JSON: `Funke.Networking.NetworkObject`, `Funke.Networking.NetworkTransform2D`.

Large worlds: `NetworkSettings.Interest = NetworkGridInterest.For2D(range, hysteresis)` or `For3D` (ground plane) sends each client only the objects near the ones it owns, or near `NetConnection.Viewpoint`. Own objects, `NetworkObject.AlwaysRelevant` and objects without a transform always arrive. Spawned objects are despawned and spawned again on the client, so `OnStart` repeats and a new copy knows only prefab, owner and transform: send other state with `SendToClient` in the server event `ObserverAdded`. Scene objects stay but get no updates out of range. Default null sends everything to everybody.

LAN discovery: `NetworkDiscovery.StartSearch()`, `StopSearch()`, `Servers`, event `ServerFound(DiscoveredServer)`. Join with `NetworkManager.StartClient(server.EndPoint)`.

## Rules

- Scripts on networked entities run on every peer. Guard owner logic with `IsOwner` and server logic with `NetworkManager.IsServer`.
- Objects moved by their owning client need `Authority = Owner`. The default is `Server`.
- Copies without authority are positioned every frame; make their rigidbodies kinematic.
- Spawn and despawn on the server only, and only prefabs.
- Every peer must load the same scene before objects spawn; send your own message to switch scenes.
- Set `GameId` to your game. Bump `ProtocolVersion` when messages change.
- Unsubscribe static events when the script goes away.
- Never trust client payloads; validate on the server.
- A page served over `https://` must join with `wss://`; the server needs a TLS proxy for that.

## Limits

- No hosted relay, NAT punch-through or matchmaking. Internet play needs forwarded ports, a public server or a relay you run: `NetworkSettings.Route = NetRoute.Relay` + `RelayProvider` on the host, `StartClient("relay://" + code)` on clients, join code from `NetworkManager.RelayChanged` (README section Relay, example `RelayLobby.cs`). `LocalRelayProvider` holds the signing key: development only, never in a published game.
- No scene synchronization, client-side prediction, rollback or lag compensation.
- No synchronized variables or RPC attributes. Besides transforms, state travels in your messages.
- No replication of animation, physics or audio. No voice chat or host migration.
- No encryption for UDP or `ws://`.

Source: Funke-PackageRegistry repository, `packages/Funke.Networking/` (`README.md`, `Source/`).
