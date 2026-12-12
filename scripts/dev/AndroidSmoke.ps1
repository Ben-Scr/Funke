<#
.SYNOPSIS
    QAL-014: exports Tests/AndroidSmoke as real APKs and runs them on a connected Android device.

.DESCRIPTION
    Runs scripts/ci/android_smoke_lane.py. It builds Development APKs with `funke build --platform Android` and
    checks them with scripts/ci/platform_export_smoke.py on the device named by -Serial:
      pass                                           must pass: start, C# updates, texture + audio assets, touch,
                                                     Home/resume in the same process, Back -> quit, relaunch with
                                                     the saved PlayerPrefs value and file
      wrong-pixel, missing-marker, script-exception  must fail
    The dedicated test package com.funkesmoke.androidsmoke is uninstalled before every case and at the end.
    -BuildEvidence (QAL-023) builds the ok APK with the production Android builder under build_export_evidence.py and
    adds bound-pass, foreign-artifact, wrong-commit, wrong-target, command-receipt and mock-receipt; it needs a clean
    checkout (-SourceRoot, for example a detached worktree with the vendor patches applied).

    Needs the Android toolchain the builder finds (SDK, NDK, JDK 17+, CMake), Python with Pillow and an
    authorized arm64 device (`adb devices`). Evidence lands in bin-int\_agent\androidsmoke-<time>\.

.EXAMPLE
    scripts\dev\AndroidSmoke.ps1 -Serial 55021JEBF04033
    scripts\dev\AndroidSmoke.ps1 -Serial 55021JEBF04033 -Case pass
    scripts\dev\AndroidSmoke.ps1 -Serial 55021JEBF04033 -BuildEvidence -SourceRoot C:\work\funke-clean
#>
param(
    [Parameter(Mandatory = $true)] [string] $Serial,
    [string] $WorkDir = "",
    [string] $Adb = "",
    [string] $Funke = "",
    [string[]] $Case = @(),
    [switch] $BuildEvidence,
    [string] $SourceRoot = ""
)
$ErrorActionPreference = 'Stop'
$repo = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
if (-not $WorkDir) { $WorkDir = Join-Path $repo "bin-int\_agent\androidsmoke-$(Get-Date -Format 'yyyyMMdd-HHmmss')" }
if (-not $Funke) { $Funke = Join-Path $repo 'bin\Release-windows-x86_64\Funke-CLI\funke.exe' }
$arguments = @((Join-Path $repo 'scripts\ci\android_smoke_lane.py'), '--work-dir', $WorkDir, '--serial', $Serial,
    '--funke', $Funke)
if ($Adb) { $arguments += @('--adb', $Adb) }
foreach ($name in $Case) { $arguments += @('--case', $name) }
if ($BuildEvidence) { $arguments += '--build-evidence' }
if ($SourceRoot) { $arguments += @('--source-root', $SourceRoot) }
& python @arguments
exit $LASTEXITCODE
