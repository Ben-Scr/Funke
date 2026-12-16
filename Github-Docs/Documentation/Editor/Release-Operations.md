# Desktop engine release operations

This procedure publishes the engine installers. Game export uses [Building and Shipping](Building-and-Shipping.md).

The project owner explicitly approved **`v2026.1.0-beta.1` as an unsigned preview for early testers**. `scripts/release_policy.py` contains this exact exception. It does not extend to later betas, release candidates or stable versions. That first preview does not need signing accounts; its notes disclose Windows/macOS warnings or launch blocks and the outstanding manual acceptance. All CI, clean identity and checksum checks remain required. The signing setup below is for subsequent signed releases.

## Protect and select the source

Protect the default branch from deletion and force pushes. Require `windows-build`, `linux-build` and `ci-evidence` from the GitHub Actions integration. Validate a commit on `dev` before promoting that same commit to `master`. Protect existing `refs/tags/v*` tags from updates and deletion. Rulesets are repository settings, not checkout files.

The version in `Version.props`, the exact `CHANGELOG.md` heading and the planned `v<version>` tag must agree, and no changelog fragments may be left in `changes/` (merge them with `python scripts/dev/Changelog.py assemble` first). Use the full commit identity in release records. Local uncommitted changes are not part of a CI artifact.

The release notes link the [release compatibility contract](../Reference/Release-Compatibility.md) and its machine-readable [matrix](../Reference/Release-Compatibility-Matrix.json). Review the matrix for every version bump: set its `engineVersion` to the new version only after its cases still hold (the engine test `Release compatibility matrix cases hold` fails until then), and add a case for every allowed or refused upgrade direction the notes mention.

## Signing setup

In GitHub Settings → Environments, configure `windows-release-signing` and `macos-release-signing` before provisioning credentials. For each environment, choose **Selected branches and tags**, add a **Tag** rule for `v*`, and leave the branch allowlist empty. Require release-owner approval. Use an active tag creation ruleset to limit who may create `refs/tags/v*`, alongside the existing update and deletion rules.

Store each platform's credentials exclusively as secrets of its signing environment. Repository or organization secrets available to this repository would also be accessible to ordinary workflows. Keep the `unsigned-ci` environment free of signing credentials.

CI checks the tag against the checked-out commit, `Version.props` and the changelog before selecting a signing environment. A tag that requires signing fails if GitHub reports it as unprotected. Branch builds, pull requests and the approved unsigned preview use `unsigned-ci`.

### Windows: choose a supported signing provider first

The current Windows CI imports `FUNKE_SIGNING_CERTIFICATE_BASE64` as a PFX and reads its password from `FUNKE_SIGNING_CERTIFICATE_PASSWORD`. `FUNKE_SIGNING_TIMESTAMP_URL` is a repository variable for an RFC 3161 timestamp endpoint. `FUNKE_SIGNING_PUBLISHER` is a required variable holding the signing certificate's common name: a signed tag run stops with `Release signing is blocked` without it, and the final bundle ZIP and the final setup are verified against that publisher with `VerifyRelease.ps1 -RequireSignature`. The packaging scripts also support `-SigningCertificateThumbprint` with an accessible private key in the Windows certificate store, but the hosted CI currently selects the PFX path only.

This is not a complete onboarding solution for a new public certificate. Public code-signing keys are normally held in hardware or by a remote signing service; a certificate-only `.cer` is not an exportable PFX private key. Provider integration must cover the engine binaries, setup, Inno's uninstaller and the detached CMS checksum signature. Do not replace these requirements with a self-signed certificate or disable the release verification gates. See [Microsoft's signing options](https://learn.microsoft.com/en-us/windows/apps/package-and-deploy/code-signing-options) and [DigiCert's key storage requirements](https://knowledge.digicert.com/general-information/private-keys).

For a private individual in Germany, Azure Artifact Signing Public Trust is currently unavailable: individual enrollment is limited to the USA and Canada. An eligible organization has different regional availability. See the [Artifact Signing prerequisites](https://learn.microsoft.com/en-us/azure/artifact-signing/quickstart).

Two options to evaluate are [SignPath Foundation](https://signpath.org/apply) for eligible open-source projects and [Certum Code Signing](https://www.certum.eu/en/code-signing-certificates/) for individuals. SignPath acceptance is not automatic; its [conditions](https://signpath.org/terms) include an existing released project, a qualifying open-source license and release-process requirements. Certum offers individual identity verification and hardware/cloud signing. Confirm the unattended build integration before purchasing. Neither provider is integrated into this repository yet; their account credentials must not be entered into the existing PFX secrets.

### macOS: Developer ID and notarization

1. Enroll in the [Apple Developer Program](https://developer.apple.com/help/account/membership/program-enrollment) as an individual or organization and complete identity verification and the current agreements.
2. Create a **Developer ID Application** certificate using a certificate signing request. For this DMG workflow, use an exportable certificate and its matching private key, packaged as a password-protected `.p12`. The certificate-only download is insufficient. A Developer ID Installer certificate is for signed installer packages and is not the identity required here. See [Apple's certificate instructions](https://developer.apple.com/help/account/certificates/create-developer-id-certificates).
3. Create an App Store Connect **team API key** under Users and Access → Integrations → App Store Connect API. Use a role with notarization access. Preserve its `.p8` private key, Key ID and Issuer ID. The Issuer ID is not the Apple Team ID. The current helper passes `--issuer`, so provision a team key for this integration. See [Apple's API key setup](https://developer.apple.com/help/app-store-connect/get-started/app-store-connect-api).
4. Add the following environment secrets under Settings → Environments → `macos-release-signing`.

| Secret | Value |
| --- | --- |
| `MACOS_CERTIFICATE_P12_BASE64` | Base64 of the complete binary `.p12`, including its private key |
| `MACOS_CERTIFICATE_PASSWORD` | The `.p12` export password |
| `MACOS_SIGNING_IDENTITY` | Exact identity, such as `Developer ID Application: Legal Name (TEAMID)` |
| `APPLE_API_KEY_P8_BASE64` | Base64 of the downloaded `.p8` file |
| `APPLE_API_KEY_ID` | The API key's Key ID |
| `APPLE_API_ISSUER_ID` | The team API key's Issuer ID |

Base64 is an encoding, not encryption. Keep credential files and their encoded values outside the repository, release assets and logs. Configure all six together: partial configuration intentionally fails. `installer/macos/signing.py` prepares an isolated keychain and notarization profile; the build signs, notarizes, staples and verifies the app and DMG, and the cleanup step removes the temporary credentials. See [macOS installer development](../../../installer/macos/README.md).

### Verified signing gates

QAL-012, 11 December 2026, Windows 11 x64 with Windows PowerShell 5.1, at `9cad085a` with uncommitted changes. The test signer was a self-signed certificate created in memory. It was never imported into a certificate store, and its PFX was deleted after the run. Only its public certificate and the results were kept: `bin-int/_agent/release/qal-012/` (`run-gates.ps1`, `qal-012-evidence.json`).

| Gate | Result |
| --- | --- |
| `BuildWindows.ps1 -PublishBundle -RequireSigning`, or a tag whose policy requires signing (`-ReleaseTag v2026.1.0`), without a certificate | Stops after about 1 s with `Release signing is blocked: a signing identity is required …`. No build step runs. Before this change, the check ran only at the signing step, after the complete Release and Dist build. A missing PFX path is also reported as blocked. |
| `BuildInstaller.ps1 -RequireSigning`, or `GITHUB_REF_TYPE=tag` with `v2026.1.0`, without a certificate | Stops after about 1 s with the same blocked message, before the payload is prepared. |
| Unsigned setup in `VerifyRelease.ps1` without `-RequireSignature` | Passes and reports `signature: UNSIGNED test artifact (checksum only)`. |
| Unsigned setup with `-RequireSignature` | Rejected: `Authenticode signature is required but the release artifact is unsigned.` Previously, a setup could only be checked through a detached `.p7s`, which the installer build never creates. |
| Setup signed by the test certificate with an RFC 3161 timestamp (`http://timestamp.digicert.com`) | Authenticode status `UnknownError`: the root is not trusted. The timestamp signer was `DigiCert SHA256 RSA4096 Timestamp Responder 2026 1`. `-RequireSignature` rejects it, even with `-ExpectedSignerThumbprint` set to the test certificate. Without `-RequireSignature` it passes as a test artifact with a warning. A wrong `-ExpectedPublisher` is rejected. |
| `SignInstaller.ps1` with the test PFX | Fails at `signtool verify /pa`: an untrusted chain does not pass the installer signing step. |
| Setup modified after signing (one byte at offset 0x400) | Status `HashMismatch`, and `signtool verify` also fails. `VerifyRelease.ps1` rejects it with `modified after signing`, with or without `-RequireSignature`, even when the checksum file was regenerated. With the original checksum file, it reports `SHA-256 mismatch`. |
| The newly built, unsigned `FunkeSetup-2026.1.0-beta.1-Windows-x64.exe` (SHA-256 `4cea1d4b…`, see [PM-24](../Engine-Core/Physics-Modules-Verification.md#release-sdk-and-windows-installer-on-11-december-2026)) | Without `-RequireSignature`: OK, `UNSIGNED test artifact`. With it: rejected as unsigned. The fresh publish bundle failed `verify_windows_release.ps1` even earlier, on its mixed dirty build identity, because other sessions edited the tree during the build. The bundle's Authenticode gate was therefore exercised only with mocked signatures in `test_windows_pe_policy.py`. |
| ZIP with a detached checksum signature from the test certificate | `-RequireSignature` without a signer pin validates the chain and rejects it. With `-ExpectedSignerThumbprint`, which BuildWindows uses to check its own output, it passes. A different pinned thumbprint is rejected. A modified ZIP fails the checksum. A rewritten checksum invalidates the `.p7s`. A missing `.p7s` with `-RequireSignature` is rejected. |

Gates added or fixed in this pass:

- `BuildWindows.ps1` checks for a missing signing identity before it builds anything.
- `VerifyRelease.ps1` checks the Authenticode signature of `.exe`, `.msi` and `.dll` artifacts. A modified signed file always fails. `-RequireSignature` requires a trusted chain and a timestamp. `-ExpectedPublisher` checks the signer's common name. The result line states whether the artifact is unsigned.
- `VerifyRelease.ps1` and `BuildWindows.ps1` loaded `System.Security.Cryptography.Pkcs`, which does not exist in Windows PowerShell 5.1. On that host, every detached checksum signature failed to verify, and a signed bundle could not be created locally. Both scripts now fall back to `System.Security`. CI uses PowerShell 7 and was not affected.
- `verify_windows_release.ps1 -RequireSigned` also requires a timestamp on every first-party binary. When the signer is known, it also checks the signer thumbprint. `BuildWindows.ps1` now uses the same default timestamp URL as `BuildInstaller.ps1`. Before this change, signed engine binaries were not timestamped unless `FUNKE_SIGNING_TIMESTAMP_URL` was set, so their signatures would have become invalid when the certificate expired.
- Regression tests: `scripts/ci/test_release_scripts.py` (`ReleaseSignatureVerificationTests`, which use real signtool signatures under both PowerShell hosts when available), `scripts/ci/test_release_policy.py` and `scripts/ci/test_windows_pe_policy.py`. For macOS, `scripts/ci/test_macos_installer.py` covers the fail-closed paths of `signing.py` and `BuildMacInstaller.py` with mocked tools. These paths are: required signing without secrets, identities other than Developer ID Application, invalid Base64 or missing `GITHUB_ENV` with cleanup, use outside macOS, notarization preconditions, hardened runtime with timestamp, and a missing or rejected notary status.

#### Re-verification on 14 December 2026

Windows 11 x64, Windows PowerShell 5.1, signtool 10.0.26100.0, at `bd62b08e` with uncommitted changes. This run used a throwaway self-signed code-signing certificate created with `New-SelfSignedCertificate -Type CodeSigningCert -CertStoreLocation Cert:\CurrentUser\My -KeyExportPolicy NonExportable` (`CN=Funke QAL-012 Throwaway (untrusted)`, thumbprint `0A9DAF37D46ED0976A2E4E0A64BDAC6DDEF0ED4C`, valid two hours). Nothing was added to a Root or TrustedPublisher store. The cmdlet also placed a public copy in `CurrentUser\CA`; both copies and the key were deleted after the run, and a final check found the thumbprint in none of `My`, `CA`, `Root` or `TrustedPublisher`. The signed test file was a copy of `funke.exe` renamed to `FunkeSetup-0.0.0-Windows-x64.exe`.

| Command | Result |
| --- | --- |
| `VerifyRelease.ps1` on the local `FunkeSetup-2026.1.0-beta.1-Windows-x64.exe` (SHA-256 `4cea1d4bb0363c779bf7d9468b4893f0543c5ba837b4677746f04b7f5dfffa8e`, Authenticode `NotSigned`) | Exit 0, `signature: UNSIGNED test artifact (checksum only)` |
| Same, `-RequireSignature` | Exit 1, `Release signing is blocked: -RequireSignature needs -ExpectedPublisher or -ExpectedSignerThumbprint …` |
| Same, `-RequireSignature -ExpectedPublisher 'Funke Release'` | Exit 1, `Authenticode signature is required but the release artifact is unsigned.` |
| `SignInstaller.ps1` without `FUNKE_INSTALLER_SIGN_*` | Exit 1, `No installer signing certificate was configured.`; the file stays `NotSigned` |
| `SignInstaller.ps1` with both a PFX path and a thumbprint, or an unknown thumbprint | Exit 1, `… path or thumbprint, not both.` / `… not found in the My certificate stores.` |
| `SignInstaller.ps1` with the throwaway thumbprint, no timestamp | signtool signs, then `signtool verify /pa` fails: exit 1, `Installer signature verification failed (signtool exit code 1).` The file is left with Authenticode status `UnknownError` (untrusted root), SHA-256 `65649d32d70b0dac0b64396511d7f5fcb71ebbd4df0c23f12c0502ad6c774ebc` |
| `VerifyRelease.ps1` on that copy | Exit 0 with a warning, `signature: untrusted Authenticode (UnknownError)` |
| Same, `-RequireSignature` with `-ExpectedSignerThumbprint 0A9DAF37…` | Exit 1, `Authenticode signature is not trusted for a public release (UnknownError)` |
| Same, `-ExpectedPublisher 'Funke Release'` | Exit 1, `Authenticode signer 'Funke QAL-012 Throwaway (untrusted)' is not the expected publisher 'Funke Release'.` |
| Byte 0x1000 XOR 0xFF after signing, fresh `.sha256` (SHA-256 `0eeeb355fa2852a37d87beba8702156497b1e2f2a206acc0537e429085bbede5`) | Authenticode `HashMismatch`; `VerifyRelease.ps1` exit 1, `… the release artifact was modified after signing.`; `signtool verify /pa` exit 1 |
| Same tampered file with the original `.sha256` | Exit 1, `Release archive SHA-256 mismatch.` |
| `python -m unittest test_release_scripts` (in `scripts/ci`) | 45 tests OK, including `ReleaseSignatureVerificationTests` under both PowerShell hosts |
| `python -m unittest scripts.ci.test_macos_installer scripts.ci.test_release_policy scripts.ci.test_github_release` (repo root) | 53 tests OK |

Gates added in this pass:

- `VerifyRelease.ps1 -RequireSignature` needs a pinned signer (`-ExpectedPublisher` or `-ExpectedSignerThumbprint`). Before, any certificate trusted on the verifying machine passed, including a developer's locally trusted test certificate.
- CI ran `VerifyRelease.ps1` only on the bundle ZIP. The final setup was checked only by `BuildInstaller.ps1` for status `Valid`, without timestamp or publisher. The Windows job now runs `VerifyRelease.ps1` on the final setup after the installer smoke test and before the upload, with `-RequireSignature` and the publisher for signed tags. Both verify steps pin `FUNKE_SIGNING_PUBLISHER`, which signed tags now require. `test_ci_verifies_the_final_bundle_and_installer_against_the_pinned_publisher` keeps these steps in place.

macOS was checked by reading `installer/macos/signing.py` and `scripts/BuildMacInstaller.py` and running their unit tests: required signing without secrets, partial secrets and non-Developer-ID identities fail before any keychain change; a tag that requires signing forces `--require-signing`, which fails before output without an identity and notary profile; every Mach-O is signed with `--options runtime --timestamp` and the app with `codesign --verify --deep --strict`; a notary status other than `Accepted` is fatal; the app is stapled, validated and assessed with `spctl --assess --type execute`; the DMG is signed, notarized, stapled and validated; `prepare_github_release.py` refuses a DMG manifest without `signed` and `notarized` for a tag that requires signing. `codesign`, `notarytool`, `stapler` and `spctl` could not run here. The DMG itself gets no `spctl --assess --type open` check; add one when a notarized DMG can be tested.

**Still blocked:**

- A trusted Windows publisher chain needs the owner's code-signing certificate, or a signing provider from the section above.
- Developer ID signing, notarization, stapling and Gatekeeper on a real build need a Mac with Xcode and an Apple Developer account. Neither is available here.
- A signed tag run needs the protected signing environments.

Neither self-signed certificates nor mocked tools replace these checks.

## Preparation draft and signed tag handoff

When comparing an editor bundle to its CI run, check the embedded `BuildMetadata.json`. The archive name follows the host platform and architecture. The Windows build also names its private symbol ZIP. The current Linux and macOS archive jobs produce no symbol archive and record `null` for that field. The archived Linux candidate at `67e570bf` carries the older Windows names in both fields. Verify that candidate using its actual filename, digest, commit and run identity.

An unsigned preparation draft may hold CI installer candidates, provided the notes and provenance explicitly identify their signing status. Keep it unpublished. Its source commit remains the commit recorded in those candidates, even if newer release automation is subsequently merged.

For a signed release, configure signing and complete the pre-tag acceptance first. The approved unsigned preview uses its explicit exception and discloses the remaining manual acceptance instead. Push the matching version tag at the reviewed `master` commit. The tag CI runs the complete matrix and the applicable signing gates. `prepare_github_release.py` then creates a draft or refreshes the existing draft for that version. It:

- verifies the remote tag points to the tested commit;
- requires the full artifact inventory and successful CI evidence from the same run attempt;
- checks installer identities, checksums and macOS signing/notarization metadata according to the exact tag policy;
- replaces candidate provenance and combined checksums with records for the new tag artifacts;
- refuses published releases and unexpected draft assets, including private symbols;
- verifies the uploaded asset sizes and GitHub SHA-256 digests before updating the release notes;
- leaves the result as an unpublished draft.

No preliminary draft deletion or tag replacement is needed. After a partial upload failure, correct the issue and rerun the job while the release remains a draft. Do not publish a draft during an upload. Unknown extra assets require review rather than automatic removal.

## Final acceptance and symbol retention

CI covers the installer smoke paths documented in the platform installer guides. It does not prove installation on a machine missing every prerequisite or replace the manual release acceptance. Record the exact installer hash, OS, machine identity, result and log location for each case:

- Clean Windows 10/11 x64 without .NET/VC++: prerequisite installation, UAC cancellation and retry, restart handling, install, C# authoring/export, upgrade and uninstall preserving projects.
- macOS on supported Apple Silicon: Gatekeeper acceptance of the notarized download, installation, C# authoring/export and launch of the exported game.
- Linux on the supported baseline: dependency installation, per-user installation, C# authoring/export and launch of the exported game.

Store each private symbol ZIP and its SHA-256 with the exact build ID in durable, access-controlled backup storage for the full supported release lifetime. A local working copy and GitHub's expiring CI artifacts are not that backup. Repeat this for the final signed build; an earlier candidate's symbols do not substitute for a later build's symbols.

Symbol record for `2026.1.0-beta.1+67e570bf2940` (8 December 2026): `Funke-Editor-2026.1.0-beta.1+67e570bf2940-Windows-x64-symbols.zip`, 12 files, SHA-256 `79a3a7d79ff898f17862e93e32e50f6a1bdb6a6d2384f676e72e79858e61df2a`, taken from artifact `Funke-Private-Symbols-2026.1.0-beta.1+67e570bf2940` of run 43692056238. The project owner chose to keep it in `%USERPROFILE%\Funke-Symbols\2026.1.0-beta.1+67e570bf2940\` on the release machine, together with a `MANIFEST.txt`. Only the owner's account, SYSTEM and Administrators can read it. It is a single copy on one disk, with no off-machine backup.

Review the signed assets, changelog, included licenses, final acceptance and backup record before publishing the draft. No publication is performed by the CI helper.

For the approved first preview, review the unsigned artifacts and their known limitations before publishing as a pre-release. Keep the unresolved clean-machine cases explicitly pending; do not present the preview as production-qualified. Preserve the corresponding private symbols under the exact build ID in either case.
