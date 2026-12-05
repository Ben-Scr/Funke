param([Parameter(Mandatory=$true)][string]$EngineRoot, [string]$Funke, [switch]$PrepareOnly)
$ErrorActionPreference = 'Stop'
$script = Join-Path $PSScriptRoot 'Tools/build_apk.py'
$buildArgs = @($script, '--engine-root', $EngineRoot)
if ($Funke) { $buildArgs += @('--funke', $Funke) }
if ($PrepareOnly) { $buildArgs += '--prepare-only' }
& python @buildArgs
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
