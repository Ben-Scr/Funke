<#
.SYNOPSIS
    QAL-021: runs the Tests/MonoBench C# workloads on the desktop JIT and on Web (Mono interpreter) and compares them.

.DESCRIPTION
    Runs scripts/ci/mono_bench_lane.py. It exports Tests/MonoBench for Windows and Web with funke build (Release by
    default), then runs each export -Rounds times, alternating the order every round, and writes summary.json and
    summary.md to the work directory. Every desktop window starts with --background and muted; the browser is
    headless. Exports are deleted afterwards unless -KeepExports is given.

    Needs the same tools as scripts\dev\WebSmoke.ps1 (Web platform, Node, playwright-core).

.EXAMPLE
    scripts\dev\MonoBench.ps1
    scripts\dev\MonoBench.ps1 -Rounds 7 -Target web
#>
param(
    [string] $WorkDir = "",
    [int] $Rounds = 5,
    [ValidateSet('desktop', 'web')] [string[]] $Target = @(),
    [ValidateSet('release', 'development')] [string] $Config = 'release',
    [ValidateSet('chrome', 'msedge')] [string] $Browser = 'chrome',
    [ValidateSet('hardware', 'software')] [string] $Adapter = 'hardware',
    [string] $Playwright = "",
    [string] $Funke = "",
    [switch] $KeepExports
)
$ErrorActionPreference = 'Stop'
$repo = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
if (-not $WorkDir) { $WorkDir = Join-Path $repo "bin-int\_agent\monobench-$(Get-Date -Format 'yyyyMMdd-HHmmss')" }
if (-not $Playwright) { $Playwright = Join-Path $repo 'bin-int\_agent\tools\playwright' }
if (-not $Funke) { $Funke = Join-Path $repo 'bin\Release-windows-x86_64\Funke-CLI\funke.exe' }
if (-not (Test-Path (Join-Path $Playwright 'node_modules\playwright-core'))) {
    throw "playwright-core not found in $Playwright. Install it: npm install --prefix `"$Playwright`" playwright-core"
}
$arguments = @((Join-Path $repo 'scripts\ci\mono_bench_lane.py'), '--work-dir', $WorkDir, '--rounds', $Rounds,
    '--config', $Config, '--adapter', $Adapter, '--browser-channel', $Browser, '--funke', $Funke,
    '--node-path', (Join-Path $Playwright 'node_modules'))
foreach ($name in $Target) { $arguments += @('--target', $name) }
if ($KeepExports) { $arguments += '--keep-exports' }
& python @arguments
exit $LASTEXITCODE
