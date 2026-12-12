<#
.SYNOPSIS
    QAL-018: exports Tests/WebSmoke for Web and runs it in a real browser, plus the negative cases.

.DESCRIPTION
    Runs scripts/ci/web_smoke_lane.py, the same lane the CI job web-export-smoke runs on Linux. It builds real Web
    exports with `funke build --platform Web --development` and checks them with scripts/ci/platform_export_smoke.py
    in headless Chrome or Edge:
      pass, async-loading, physics-off, physics-on   must pass
      wrong-pixel, missing-marker, broken-artifact, no-webgpu, script-exception, no-script-runtime,
      adapter-mismatch                               must fail
    -BuildEvidence (QAL-023) builds the ok export with the production Web builder under build_export_evidence.py and
    adds bound-pass, foreign-artifact, wrong-commit, wrong-target and command-receipt; it needs a clean checkout
    (-SourceRoot, for example a detached worktree with the vendor patches applied).

    -Adapter hardware (default here) requires a hardware WebGPU adapter: the release check. -Adapter software forces
    Chrome's SwiftShader adapter like CI; such a pass is labelled software and is no hardware evidence.

    Needs the Web platform (.NET 11 with wasm-tools, Ninja, CMake), Node, Python with Pillow, and playwright-core:
        npm install --prefix bin-int\_agent\tools\playwright playwright-core

.EXAMPLE
    scripts\dev\WebSmoke.ps1
    scripts\dev\WebSmoke.ps1 -Adapter software
    scripts\dev\WebSmoke.ps1 -Browser msedge -WorkDir C:\Temp\websmoke -Case pass,physics-on
#>
param(
    [string] $WorkDir = "",
    [ValidateSet('chrome', 'msedge')] [string] $Browser = 'chrome',
    [ValidateSet('hardware', 'software')] [string] $Adapter = 'hardware',
    [string] $Playwright = "",
    [string] $Funke = "",
    [string] $PlatformCache = "",
    [string[]] $Case = @(),
    [switch] $BuildEvidence,
    [string] $SourceRoot = ""
)
$ErrorActionPreference = 'Stop'
$repo = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
if (-not $WorkDir) { $WorkDir = Join-Path $repo "bin-int\_agent\websmoke-$(Get-Date -Format 'yyyyMMdd-HHmmss')" }
if (-not $Playwright) { $Playwright = Join-Path $repo 'bin-int\_agent\tools\playwright' }
if (-not $Funke) { $Funke = Join-Path $repo 'bin\Release-windows-x86_64\Funke-CLI\funke.exe' }
if (-not (Test-Path (Join-Path $Playwright 'node_modules\playwright-core'))) {
    throw "playwright-core not found in $Playwright. Install it: npm install --prefix `"$Playwright`" playwright-core"
}
if ($PlatformCache) { $env:FUNKE_PLATFORM_CACHE = $PlatformCache }
$arguments = @((Join-Path $repo 'scripts\ci\web_smoke_lane.py'), '--work-dir', $WorkDir, '--adapter', $Adapter,
    '--browser-channel', $Browser, '--funke', $Funke, '--node-path', (Join-Path $Playwright 'node_modules'))
foreach ($name in $Case) { $arguments += @('--case', $name) }
if ($BuildEvidence) { $arguments += '--build-evidence' }
if ($SourceRoot) { $arguments += @('--source-root', $SourceRoot) }
& python @arguments
exit $LASTEXITCODE
