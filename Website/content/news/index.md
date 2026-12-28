---
title: News
summary: What is in the first public beta of Funke, and what has been added since.
---
## Since the beta: in development

These changes are in the repository and will be part of the next version. If you [build from source](../learn/install.md), you already have them.

**A new editor.** The editor is now written with Funke's own UI package, on every desktop system. It has a new look, several themes, and does less work while nothing happens.

**Video.** `VideoPlayer` plays a file into a texture, for an image in the UI or a sprite in the world.

**Joints in 3D.** Fixed, hinge and distance joints with limits and motors, and two more joints in 2D: `DistanceJoint2D` and `WheelJoint2D`.

**A character controller.** `CharacterController3D` walks up steps and slopes, stops at walls and can push things.

**Better looking scenes.** Shadows for point and spot lights, ambient occlusion, transparency that no longer has to be sorted, and particles that receive light.

**Phone features on Android.** Notifications, sharing, camera, files, location, fingerprint and links that open your game.

**Help while you write code.** A script analyzer warns about typical mistakes, such as a callback without `override`. `funke api` looks up the C# API in the terminal, and `funke package add` installs directly from the registry.

**Tools for tests and AI agents.** `funke editor` drives an open editor from a terminal, and `funke mcp` offers the same to an AI agent.

The [changelog](../../../CHANGELOG.md) has every change, including fixes and speed improvements.

## 2026.1.0 beta 1

The first public beta. The editor runs on Windows, Linux and macOS and exports games for the system it runs on. Android, iOS and the web are available through platform packages.

It is a beta: Windows is tested the most, and some parts are young. The [known limitations](../../../Github-Docs/Documentation/Known-Limitations.md) say what is missing.
