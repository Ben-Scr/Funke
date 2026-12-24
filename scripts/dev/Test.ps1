<#
.SYNOPSIS
    Build and run Funke tests with failure-only output.

.EXAMPLE
    scripts\dev\Test.ps1                       # engine + editor doctest suites
    scripts\dev\Test.ps1 -Filter "*Prefab*"    # doctest test-case filter (wildcards)
    scripts\dev\Test.ps1 -Suite CSharp -Filter "Vector3"
    scripts\dev\Test.ps1 -Suite Engine -NoBuild -List
    scripts\dev\Test.ps1 -Suite Skills          # agent skills: frontmatter, JSON keys, C# examples compile
#>
[CmdletBinding()]
param(
    # Engine, Editor, CSharp, Skills, All. Default: Engine,Editor.
    [string[]]$Suite = @("Engine", "Editor"),

    [ValidateSet("Debug", "Release", "Dist")]
    [string]$Config = "Release",

    # doctest: -tc filter (wildcards, comma = OR). CSharp: dotnet test --filter expression or substring.
    [string]$Filter = "",

    [switch]$NoBuild,
    [switch]$List,
    [switch]$VerboseOutput
)

$ErrorActionPreference = "Continue"
$repoRoot = (Resolve-Path (Join-Path $PSScriptRoot "..\..")).Path
. (Join-Path $PSScriptRoot "LoaderExitCodes.ps1")
$Suite = @($Suite | ForEach-Object { $_ -split ',' } | Where-Object { $_ })
if ($Suite -contains "All") { $Suite = @("Engine", "Editor", "CSharp", "Skills") }
foreach ($s in $Suite) { if (@("Engine", "Editor", "CSharp", "Skills") -notcontains $s) { throw "Unknown suite '$s'." } }

if (-not $NoBuild) {
    $buildTargets = @()
    if ($Suite -contains "Engine") { $buildTargets += "EngineTests" }
    if ($Suite -contains "Editor") { $buildTargets += "EditorTests" }
    # The skill check compiles examples against ScriptCore and reads component keys from funke.
    if ($Suite -contains "Skills") { $buildTargets += "CLI" }
    if ($buildTargets.Count -gt 0) {
        $buildTargets = @("ScriptCore") + $buildTargets
        & (Join-Path $PSScriptRoot "Build.ps1") -Project $buildTargets -Config $Config -Warnings none
        if ($LASTEXITCODE -ne 0) { Write-Host "[test] build failed - not running tests" -ForegroundColor Red; exit 1 }
    }
}

$failed = $false
Push-Location $repoRoot
try {
    # The doctest suites are separate processes: start them all at once (the editor suite used to wait
    # for the engine suite), then report them in order below.
    $running = @{}
    foreach ($s in $Suite) {
        if ($s -eq "CSharp" -or $s -eq "Skills" -or $List) { continue }
        $name = "Funke-$s-Tests"
        $exe = Join-Path $repoRoot "bin\$Config-windows-x86_64\$name\$name.exe"
        if (-not (Test-Path -LiteralPath $exe)) { continue }
        $docArgs = @("--no-intro", "--no-version")
        if ($Filter) { $docArgs += "--test-case=`"$Filter`"" }
        $stdout = Join-Path $repoRoot "bin-int\_agent\test-$s.stdout.txt"
        $stderr = Join-Path $repoRoot "bin-int\_agent\test-$s.stderr.txt"
        $process = Start-Process -FilePath $exe -ArgumentList $docArgs -NoNewWindow -PassThru `
            -RedirectStandardOutput $stdout -RedirectStandardError $stderr
        [void]$process.Handle  # without a cached handle ExitCode stays empty after exit
        $running[$s] = [pscustomobject]@{ Process = $process; Stdout = $stdout; Stderr = $stderr }
    }
    foreach ($s in $Suite) {
        if ($s -eq "Skills") {
            if ($List) { continue }
            $checkArgs = @((Join-Path $PSScriptRoot "CheckSkills.py"))
            if ($VerboseOutput) { $checkArgs += "--verbose" }
            $out = @(& python -I @checkArgs 2>&1 | ForEach-Object { "$_" })
            $code = $LASTEXITCODE
            if ($VerboseOutput -or $code -ne 0) { $out | Write-Host } else { $out | Select-Object -Last 1 | Write-Host }
            if ($code -ne 0) { $failed = $true; Write-Host "[test] Skills FAILED" -ForegroundColor Red } else { Write-Host "[test] Skills ok" -ForegroundColor Green }
            continue
        }
        if ($s -eq "CSharp") {
            # ScriptCore and the FNK script analyzer have separate test projects (different Roslyn bindings).
            $out = @(); $code = 0
            foreach ($csProject in "Tests\Funke-ScriptCore-Tests\Funke-ScriptCore-Tests.csproj", "Tests\Funke-ScriptCore-Analyzers-Tests\Funke-ScriptCore-Analyzers-Tests.csproj") {
                $csArgs = @("test", $csProject, "-c", $Config, "--nologo", "-v", "q")
                if ($NoBuild) { $csArgs += "--no-build" }
                if ($List) { $csArgs += "--list-tests" }
                if ($Filter) {
                    # Plain words become a substring match on the test name; doctest's wildcards around them are not needed.
                    $expr = $Filter.Trim('*')
                    if ($Filter -notmatch '[=~&|!]') { $expr = "FullyQualifiedName~$expr" }
                    $csArgs += @("--filter", $expr)
                }
                $out += & dotnet @csArgs 2>&1 | ForEach-Object { "$_" }
                if ($LASTEXITCODE -ne 0) { $code = $LASTEXITCODE }
            }
            if ($VerboseOutput -or $List -or $code -ne 0) { $out | Write-Host }
            else { $out | Where-Object { $_ -match 'Passed!|Failed!|error|Total tests|Bestanden|Fehler' } | Write-Host }
            # dotnet test succeeds when a filter matches nothing.
            if ($Filter -and -not $List -and $code -eq 0 -and -not ($out -match '\.dll \(net')) {
                $code = 1
                Write-Host "[test] no C# test matches '$Filter'" -ForegroundColor Red
            }
            if ($code -ne 0) { $failed = $true; Write-Host "[test] CSharp FAILED" -ForegroundColor Red } else { Write-Host "[test] CSharp ok" -ForegroundColor Green }
            continue
        }

        $name = "Funke-$s-Tests"
        $exe = Join-Path $repoRoot "bin\$Config-windows-x86_64\$name\$name.exe"
        if (-not (Test-Path -LiteralPath $exe)) { Write-Host "[test] missing $exe" -ForegroundColor Red; $failed = $true; continue }
        if ($running.ContainsKey($s)) {
            $run = $running[$s]
            $run.Process.WaitForExit()
            $code = $run.Process.ExitCode
            $out = @(Get-Content -LiteralPath $run.Stdout -ErrorAction SilentlyContinue) + @(Get-Content -LiteralPath $run.Stderr -ErrorAction SilentlyContinue)
            Remove-Item -LiteralPath $run.Stdout, $run.Stderr -ErrorAction SilentlyContinue
        }
        else {
            $docArgs = @("--no-intro", "--no-version")
            if ($List) { $docArgs += "--list-test-cases" }
            if ($Filter) { $docArgs += "--test-case=$Filter" }
            $out = & $exe @docArgs 2>&1 | ForEach-Object { "$_" }
            $code = $LASTEXITCODE
        }
        $log = Join-Path $repoRoot "bin-int\_agent\test-$s.log"
        # A suite that dies before main() prints nothing; still report its exit code below.
        [System.IO.File]::WriteAllLines($log, [string[]]@($out))
        if ($VerboseOutput -or $List) { $out | Write-Host }
        elseif ($code -eq 0) {
            # Success: the totals only. Skip messages and probe printouts are in the log for -VerboseOutput.
            $out | Where-Object { $_ -match '^\[doctest\] test cases:' } | Select-Object -Last 1 | Write-Host
        }
        else {
            # The engine logs to stdout; keep only doctest's own lines (failures carry file:line).
            $out | Where-Object { $_ -notmatch '^\[\d\d:\d\d:\d\d\] \[' -and $_ -notmatch '^=+$' -and $_.Trim() } | Write-Host
            if ($code -ne 0) { Write-Host "[test] full output incl. engine log: bin-int\_agent\test-$s.log" }
        }
        if ($code -ne 0) {
            $failed = $true
            $loaderFailure = Get-LoaderFailure $code
            if ($loaderFailure) { Write-Host "[test] $s did not start: $loaderFailure" -ForegroundColor Red }
            Write-Host "[test] $s FAILED (exit $code)" -ForegroundColor Red
        }
        else { Write-Host "[test] $s ok" -ForegroundColor Green }
    }
}
finally { Pop-Location }

if ($failed) { exit 1 } else { exit 0 }
