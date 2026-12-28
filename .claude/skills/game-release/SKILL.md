---
name: game-release
description: "Build and ship a game: reproducible builds, release-candidate checks, asset licences and provenance, telemetry and privacy, patches and post-launch support. Use when preparing a build for other people, a store submission or a patch, or when auditing asset rights before distribution."
---

# Release

## Builds

- Pin toolchain and dependency versions. Keep debug and release settings apart.
- Package assets, licence texts and, kept privately, symbols. No secrets, keys or test data in the artifact.
- Build from a clean checkout, install or unpack the output on a machine that is not the dev machine, and launch it.
- Record checksums and keep the previous build for rollback.

## Release candidate

1. Freeze a versioned candidate and the matrix of targets it must run on.
2. Test clean install, upgrade from the previous version, uninstall, and that old saves still load.
3. Review store assets, age ratings and each platform's requirements.
4. Write the known-issues list and the rollback plan.

Required checks pass on the actual target builds. Certification that was not obtained is never claimed.

## Asset rights

1. Per asset: source, author, licence, and for generated assets the tool and reference used.
2. Track modifications and what the licence requires for redistribution.
3. Flag unknown or incompatible rights.
4. Produce the attribution list from the records.

No asset ships without a reviewed origin, and no licence is assumed.

## Telemetry and privacy

1. Collect only metrics with a stated purpose and a retention period.
2. No secrets and no identifiers beyond what the purpose needs.
3. Provide the disclosures and controls the target markets require.
4. Test that disabled telemetry sends nothing, and the deletion path.

Legal compliance is a matter for legal review and is not asserted by the build process.

## Patches

1. Triage reported issues by reproduction.
2. Keep saves compatible; back up before a migration.
3. Test the patch on top of the previous release, not only on a fresh install.
4. Prepare rollback and versioned release notes.

## In Funke

- Building: `funke build --project <root> --release` (Release uses the Dist runtime without stats or log overlays), `--platform Android`, `--profile <name>`, `--output <dir>`. Build profiles (`.build`), icon, splash, shipped settings and platform packages: `funke-build-and-ship`; guides `Github-Docs/Documentation/Editor/Building-and-Shipping.md`, `Editor/Platform-Packages.md`, `Editor/Build-Asset-Validation.md`.
- Before building: `funke validate --project <root>`, and check that every shipped scene is in `buildScenes`.
- Desktop builds bundle a private .NET runtime by default; Windows players still need the Visual C++ Redistributable. Other limits: `Known-Limitations.md`.
- Keep `LICENSE.txt` files next to third-party fonts, packs and audio in `Assets/`.
- Engine releases (not games) follow `Editor/Release-Operations.md`.

## Related skills

`game-platforms`, `game-persistence`, `game-testing`, `game-production`, `game-polish`, `game-itch-publishing` (store page and texts).
