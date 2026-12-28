---
title: Community
summary: Where to report a bug, share a game or a package, and help with the engine.
---
Funke lives on GitHub. There is no chat server or forum at the moment, so issues are the place to talk.

## Report a bug

Open an [issue](https://github.com/Ben-Scr/Funke/issues) with the **Bug report** template. These things help most:

- the steps that lead to the problem, as short as you can make them
- the log from `%LOCALAPPDATA%\Funke\Logs`
- after a crash, the dump from `%LOCALAPPDATA%\Funke\CrashDumps`

Have a look at the [known limitations](../../../Github-Docs/Documentation/Known-Limitations.md) first. It may already be listed.

## Share something you made

The [Asset Library](https://github.com/Ben-Scr/Funke-AssetLibrary) takes projects and assets from the community. They appear in the Launcher, one click away for everybody. The [package registry](https://github.com/Ben-Scr/Funke-PackageRegistry) does the same for packages.

## Help with the engine

Bug reports, corrections to the documentation and focused pull requests are welcome.

- Keep a pull request to one change and say how you tested it.
- Follow the style of the code around it.
- Add a test where the change can be tested, and update the documentation when users will notice it.

[Contributing](../../../CONTRIBUTING.md) explains how to build and test single parts of the engine without waiting for a full build.

## Help with this website

The site is part of the repository. Guides are Markdown files in [Website/content](https://github.com/Ben-Scr/Funke/tree/master/Website/content), and the C# reference is made from the engine's own sources. A better sentence is a good first pull request.

## Licence

Funke is released under the [MIT License](../../../LICENSE.txt). You may use and change it for private and commercial projects. Libraries, packages and example assets keep [their own licences](../../../Github-Docs/Documentation/Reference/Third-Party-Libraries.md).
