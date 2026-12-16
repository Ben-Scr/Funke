<#
.SYNOPSIS
    Install the skills from Skills\ into .claude\skills and .agents\skills.

    Skills\ is the source of truth. It is organised in category folders of any depth
    (Skills\funke\scripting\funke-script-input\SKILL.md); agents only find skills one
    level deep, so every folder that contains a SKILL.md is copied flat under its own
    name. Installed skills that no longer exist in Skills\ are removed.

    -Check only reports differences (exit 1 if any).
#>
[CmdletBinding()]
param([switch]$Check)

$ErrorActionPreference = "Stop"
$repoRoot = (Resolve-Path (Join-Path $PSScriptRoot "..\..")).Path
$sourceRoot = Join-Path $repoRoot "Skills"
$targets = @((Join-Path $repoRoot ".claude\skills"), (Join-Path $repoRoot ".agents\skills"))

if (-not (Test-Path -LiteralPath $sourceRoot)) { Write-Host "error: $sourceRoot not found"; exit 1 }

function Get-SkillFiles([string]$dir) {
    $files = @{}
    if (Test-Path -LiteralPath $dir) {
        Get-ChildItem -LiteralPath $dir -Recurse -File |
            Where-Object { $_.FullName -notmatch '\\__pycache__\\' } |
            ForEach-Object { $files[$_.FullName.Substring($dir.Length).TrimStart('\')] = $_.FullName }
    }
    return $files
}

# Every folder with a SKILL.md is one skill; its folder name is the installed name.
$skills = @{}
$duplicates = 0
Get-ChildItem -LiteralPath $sourceRoot -Recurse -File -Filter "SKILL.md" | ForEach-Object {
    $dir = $_.Directory.FullName
    $name = $_.Directory.Name
    if ($skills.ContainsKey($name)) {
        Write-Host "error: skill '$name' exists twice: $($skills[$name]) and $dir"
        $duplicates++
    }
    else { $skills[$name] = $dir }
}
if ($duplicates -gt 0) { exit 1 }

$diffs = 0
foreach ($target in $targets) {
    $label = Split-Path (Split-Path $target -Parent) -Leaf
    if (-not $Check) { New-Item -ItemType Directory -Force -Path $target | Out-Null }

    foreach ($name in ($skills.Keys | Sort-Object)) {
        $source = Get-SkillFiles $skills[$name]
        $destDir = Join-Path $target $name
        $dest = Get-SkillFiles $destDir

        foreach ($rel in $source.Keys) {
            $to = Join-Path $destDir $rel
            if ($dest.ContainsKey($rel) -and (Get-FileHash -LiteralPath $source[$rel]).Hash -eq (Get-FileHash -LiteralPath $to).Hash) { continue }
            $diffs++
            if ($Check) { Write-Host "differs: $label\$name\$rel"; continue }
            New-Item -ItemType Directory -Force -Path (Split-Path $to -Parent) | Out-Null
            Copy-Item -LiteralPath $source[$rel] -Destination $to -Force
        }
        foreach ($rel in $dest.Keys) {
            if ($source.ContainsKey($rel)) { continue }
            $diffs++
            if ($Check) { Write-Host "stale file: $label\$name\$rel"; continue }
            Remove-Item -LiteralPath $dest[$rel] -Force
        }
    }

    if (Test-Path -LiteralPath $target) {
        Get-ChildItem -LiteralPath $target -Directory | Where-Object { -not $skills.ContainsKey($_.Name) } | ForEach-Object {
            $diffs++
            if ($Check) { Write-Host "not in Skills: $label\$($_.Name)" }
            else {
                Remove-Item -LiteralPath $_.FullName -Recurse -Force
                Write-Host "removed: $label\$($_.Name)"
            }
        }
    }
}

if ($diffs -eq 0) { Write-Host "skills in sync ($($skills.Count) skills)" }
elseif (-not $Check) { Write-Host "installed $($skills.Count) skills into .claude\skills and .agents\skills ($diffs changes)" }
if ($Check -and $diffs -gt 0) { exit 1 }
exit 0
