<#
.SYNOPSIS
    QAL-023: creates a clean detached checkout of a commit for bound export builds (-BuildEvidence -SourceRoot).

.DESCRIPTION
    build_export_evidence.py accepts a source checkout only at the expected commit with no changes except the pinned
    vendor patches. The development checkout rarely is one, so this script makes a detached `git worktree` of
    -Commit (default HEAD) at -Path:
      - submodules cloned from this checkout's own submodules (no network),
      - scripts/vendor_patches.py apply, then verify --require-applied,
      - junctions to this checkout's git-ignored prebuilt dependencies (External/dawn, External/SDL-build,
        vendor/cmake, vendor/dotnet11, vendor/emsdk) where they exist,
    and finally runs the same source identity check build_export_evidence.py runs.

    Remove it again with -Remove: the junctions are deleted first, so nothing reaches the linked folders.

.EXAMPLE
    scripts\dev\CleanCheckout.ps1 -Path bin-int\_agent\clean\src
    scripts\dev\AndroidSmoke.ps1 -Serial 55021JEBF04033 -BuildEvidence -SourceRoot bin-int\_agent\clean\src
    scripts\dev\WebSmoke.ps1 -Adapter software -BuildEvidence -SourceRoot bin-int\_agent\clean\src
    scripts\dev\CleanCheckout.ps1 -Path bin-int\_agent\clean\src -Remove
#>
param(
    [Parameter(Mandatory = $true)] [string] $Path,
    [string] $Commit = "HEAD",
    [switch] $Remove
)
$ErrorActionPreference = 'Stop'
$repo = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
$target = [System.IO.Path]::GetFullPath((Join-Path (Get-Location) $Path))
$linked = @('External\dawn', 'External\SDL-build', 'vendor\cmake', 'vendor\dotnet11', 'vendor\emsdk')

# Windows PowerShell turns a native tool's stderr into terminating errors under 'Stop' when output is redirected.
function Invoke-Native([string] $Tool, [string[]] $Arguments) {
    $previous = $ErrorActionPreference
    $ErrorActionPreference = 'Continue'
    try { & $Tool @Arguments 2>&1 | ForEach-Object { "$_" } } finally { $ErrorActionPreference = $previous }
    if ($LASTEXITCODE -ne 0) { throw "$Tool $($Arguments -join ' ') failed ($LASTEXITCODE)" }
}
function Invoke-Git([string[]] $Arguments) { Invoke-Native 'git' $Arguments }

if ($Remove) {
    foreach ($item in $linked) {
        $link = Join-Path $target $item
        if ((Test-Path $link) -and ((Get-Item $link -Force).Attributes -band [IO.FileAttributes]::ReparsePoint)) {
            cmd /c rmdir "$link" | Out-Null
        }
    }
    Invoke-Git @('-C', $repo, 'worktree', 'remove', '--force', $target)
    Write-Host "Removed $target"
    exit 0
}

if (Test-Path $target) { throw "$target already exists; use a new path or -Remove the old checkout." }
$sha = "$(Invoke-Git @('-C', $repo, 'rev-parse', '--verify', "$Commit^{commit}"))".Trim()
Invoke-Git @('-C', $repo, 'worktree', 'add', '--detach', $target, $sha)

# Clone every submodule from this checkout's copy, so no network is needed and the pinned commits must exist here.
$overrides = @()
foreach ($line in (& git -C $target config -f .gitmodules --get-regexp '\.path$')) {
    $submodule = ($line -split '\s+', 2)[1]
    $overrides += @('-c', "submodule.$submodule.url=$(Join-Path $repo $submodule)")
}
Invoke-Git (@('-C', $target) + $overrides + @('-c', 'protocol.file.allow=always', 'submodule', 'update', '--init', '--quiet'))

Push-Location $target
try {
    Invoke-Native 'python' @('scripts/vendor_patches.py', 'apply')
    Invoke-Native 'python' @('scripts/vendor_patches.py', 'verify', '--require-applied')
} finally { Pop-Location }

foreach ($item in $linked) {
    $source = Join-Path $repo $item
    $link = Join-Path $target $item
    if ((Test-Path $source) -and -not (Test-Path $link)) {
        New-Item -ItemType Junction -Path $link -Target $source | Out-Null
        Write-Host "Linked $item"
    }
}

Invoke-Native 'python' @('-c', "import sys; sys.path.insert(0, sys.argv[1]); from pathlib import Path; import build_export_evidence as b; print('Clean checkout at', sys.argv[3], '- vendor patches:', ', '.join(b.source_identity(Path(sys.argv[2]), sys.argv[3])) or 'none')", (Join-Path $repo 'scripts\ci'), $target, $sha)
Write-Host "Use: -SourceRoot `"$target`""
