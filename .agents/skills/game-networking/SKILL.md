---
name: game-networking
description: "Implement multiplayer and protect trust boundaries: topology and authority, state synchronization, prediction and reconciliation, connection lifecycle, validation of packets, files and mods, and testing under latency and loss. Use when adding or debugging multiplayer, desyncs, lag handling, cheating exposure or untrusted input."
---

# Networking and security

## Design

1. Decide topology, trust model, who is authoritative for what, tick rate, bandwidth budget and player count. List the state that must be synchronized; everything else stays local.
2. The authoritative side validates every message and action and bounds sizes, rates and queues. A client's claim about damage, inventory or identity is never trusted.
3. Use snapshots with interpolation for others, prediction with reconciliation for the local player where the game needs it. Send reliably only what must arrive; handle reordering, duplicates and loss for the rest.
4. Implement the connection lifecycle: lobby, join, leave, timeout, reconnect. Host migration only if the design supports it.
5. Version the protocol and refuse incompatible peers with a clear message.

Peer to peer does not remove cheating or NAT problems. Validation is never switched off for convenience.

## Untrusted input

- Packets, save files, mods and downloaded content are untrusted: check lengths, ranges and types before use, and keep file access inside the allowed folders.
- Rate-limit actions and connections.
- No credentials or keys in the game build or the repository.
- Write the threat model down: what an attacker could want and which boundary stops it.

## Done when

- State stays consistent across peers under 100 to 300 ms latency, jitter, packet loss and a disconnect in the middle of an action.
- Bandwidth per player is measured and inside the budget.
- Malformed messages, unauthorized actions and floods are rejected without a crash or resource exhaustion.
- Desync detection and recovery were exercised, not assumed.

## In Funke

- Multiplayer comes from the `Funke.Networking` package (UDP and WebSocket transports) in the `Funke-PackageRegistry` checkout; check its README for the current API and release state. Contract notes: `Github-Docs/Documentation/Packages/Input-Networking-Contracts.md`.
- Test several peers on one machine by starting the runtime more than once, each with its own `--prefs-profile=<name>` so their saves do not collide, and `--background` so no window takes focus.
- Run the simulation in `OnFixedUpdate` so every peer steps the same way.

## Related skills

`game-architecture`, `game-persistence`, `game-release` (telemetry and privacy), `game-testing`, `game-performance`.
