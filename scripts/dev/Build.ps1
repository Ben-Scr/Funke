<#
.SYNOPSIS
    Fast incremental build with compact output, for local dev and AI agents.

.DESCRIPTION
    Builds one or more Funke projects with the VS2022 MSBuild, prints only
    errors (and warnings in files changed in git) as `path(line): code: msg`,
    and writes the full log to bin-int/_agent/. Regenerates premake projects
    automatically when a .cpp exists on disk that a .vcxproj does not list.
    After building Funke-Engine it copies the DLL to every consumer output
    (Editor, Launcher, Runtime, tests) so nothing keeps running a stale engine,
    and refreshes the Launcher's own copies of the editor, player and CLI.
    Two or more native targets build in parallel in one MSBuild run.

.EXAMPLE
    scripts\dev\Build.ps1 Engine
    scripts\dev\Build.ps1 Editor -Config Debug
    scripts\dev\Build.ps1 -File Funke-Engine\src\Scene\Scene.cpp     # syntax-check one TU
    scripts\dev\Build.ps1 Engine,EngineTests,ScriptCore -Warnings all
    scripts\dev\Build.ps1 ScriptCompiler                               # editor's in-process Roslyn hot-reload compiler
#>
[CmdletBinding()]
param(
    [Parameter(Position = 0)]
    # Engine, Editor (= UIEditor), Runtime, Launcher, CLI, UILauncher, LegacyLauncher, EditorRuntime, EngineTests, EditorTests, Tests, ScriptCore, ScriptCompiler, PackageTool, All
    [string[]]$Project = @(),

    [ValidateSet("Debug", "Release", "Dist")]
    [string]$Config = "Release",

    # Compile only these translation units (no link). Project is inferred from the path.
    [string[]]$File = @(),

    [ValidateSet("changed", "all", "none")]
    [string]$Warnings = "changed",

    [switch]$Regen,
    [switch]$NoRegenCheck,
    [switch]$NoDeploy,
    [switch]$Rebuild,
    [int]$MaxErrors = 25
)

$ErrorActionPreference = "Stop"
$repoRoot = (Resolve-Path (Join-Path $PSScriptRoot "..\..")).Path
$binDir = Join-Path $repoRoot "bin\$Config-windows-x86_64"
$logDir = Join-Path $repoRoot "bin-int\_agent"
New-Item -ItemType Directory -Force -Path $logDir | Out-Null

$nativeProjects = [ordered]@{
    Engine        = "Funke-Engine\Funke-Engine.vcxproj"
    EditorRuntime = "Funke-EditorRuntime\Funke-EditorRuntime.vcxproj"
    Runtime       = "Funke-Runtime\Funke-Runtime.vcxproj"
    Launcher      = "Funke-Launcher\Funke-Launcher.vcxproj"
    CLI           = "Funke-CLI\Funke-CLI.vcxproj"
    LegacyLauncher = "Funke-Launcher\Funke-Launcher-Legacy.vcxproj"
    UIEditor      = "Funke-UIEditor\Funke-Editor.vcxproj"
    EngineTests   = "Tests\Funke-Engine-Tests\Funke-Engine-Tests.vcxproj"
    EditorTests   = "Tests\Funke-Editor-Tests\Funke-Editor-Tests.vcxproj"
}
$managedProjects = [ordered]@{
    ScriptCore     = "Funke-ScriptCore\Funke-ScriptCore.csproj"
    ScriptCompiler = "Funke-ScriptCompiler\Funke-ScriptCompiler.csproj"
    PackageTool    = "Funke-PackageTool\Funke-PackageTool.csproj"
}
# Noise the engine always emits (DLL-interface warnings on exported STL members).
$ignoredWarnings = @("C4251", "C4275", "MSB8028", "MSB8077", "LNK4099")

function Get-MSBuild {
    $known = "C:\Program Files\Microsoft Visual Studio\2022\Community\MSBuild\Current\Bin\MSBuild.exe"
    if (Test-Path -LiteralPath $known) { return $known }
    # VS "18" headers clash with the v143 PCHs, so pin vswhere to VS2022.
    $vswhere = Join-Path ${env:ProgramFiles(x86)} "Microsoft Visual Studio\Installer\vswhere.exe"
    if (Test-Path -LiteralPath $vswhere) {
        $found = & $vswhere -version "[17.0,18.0)" -products * -requires Microsoft.Component.MSBuild -find "MSBuild\**\Bin\MSBuild.exe" | Select-Object -First 1
        if ($found) { return $found }
    }
    throw "VS2022 MSBuild not found."
}

function Get-RelativePath([string]$path) {
    $full = [System.IO.Path]::GetFullPath($path)
    if ($full.StartsWith($repoRoot, [System.StringComparison]::OrdinalIgnoreCase)) {
        return $full.Substring($repoRoot.Length).TrimStart('\')
    }
    return $full
}

function Get-ChangedFiles {
    $set = New-Object 'System.Collections.Generic.HashSet[string]' ([System.StringComparer]::OrdinalIgnoreCase)
    $lines = & git -C $repoRoot status --porcelain --ignore-submodules=all 2>$null
    foreach ($line in $lines) {
        if ($line.Length -gt 3) { [void]$set.Add($line.Substring(3).Trim('"').Replace('/', '\')) }
    }
    return , $set
}

# Sources on disk that no .vcxproj lists. Premake excludes some on purpose
# (removefiles), so callers compare against the set recorded after the last regen.
function Get-UnlistedSources {
    $unlisted = New-Object System.Collections.Generic.List[string]
    foreach ($proj in $nativeProjects.Values) {
        $projPath = Join-Path $repoRoot $proj
        if (-not (Test-Path -LiteralPath $projPath)) { $unlisted.Add("<missing> $proj"); continue }
        $projDir = Split-Path $projPath -Parent
        $srcDirs = if ($proj -eq $nativeProjects.Launcher) { "Funke-UILauncher\src" } elseif ($proj -eq $nativeProjects.Runtime) { "Funke-Runtime\src", "Funke-EditorRuntime\imgui" }
            elseif ($proj -eq $nativeProjects.UIEditor) { "Funke-UIEditor\src", "Funke-EditorCore\src" } else { Get-RelativePath (Join-Path $projDir "src") }
        $srcDirs = @($srcDirs | ForEach-Object { Join-Path $repoRoot $_ } | Where-Object { Test-Path -LiteralPath $_ })
        if (-not $srcDirs) { continue }
        $content = [System.IO.File]::ReadAllText($projPath)
        $listed = New-Object 'System.Collections.Generic.HashSet[string]' ([System.StringComparer]::OrdinalIgnoreCase)
        foreach ($m in [regex]::Matches($content, '<ClCompile Include="([^"]+)"')) {
            [void]$listed.Add([System.IO.Path]::GetFullPath((Join-Path $projDir $m.Groups[1].Value)))
        }
        foreach ($f in Get-ChildItem -LiteralPath $srcDirs -Recurse -File | Where-Object { $_.Extension -eq ".cpp" -or $_.Extension -eq ".c" }) {
            if (-not $listed.Contains($f.FullName)) { $unlisted.Add((Get-RelativePath $f.FullName)) }
        }
    }
    return , $unlisted
}

function Get-StaleReason([string]$baselinePath) {
    if (-not (Test-Path -LiteralPath $baselinePath)) { return "no baseline yet" }
    $baselineTime = (Get-Item -LiteralPath $baselinePath).LastWriteTimeUtc
    $luaFiles = @(Get-Item -LiteralPath (Join-Path $repoRoot "Funke-UILauncher\premake5.lua")) +
        @(Get-ChildItem -LiteralPath $repoRoot -File -Filter *.lua) +
        @(Get-ChildItem -LiteralPath (Join-Path $repoRoot "premake") -File -Filter *.lua -ErrorAction SilentlyContinue) +
        @(Get-ChildItem -LiteralPath (Join-Path $repoRoot "premake\dependencies") -File -Filter *.lua -ErrorAction SilentlyContinue) +
        @($nativeProjects.Values | ForEach-Object { Get-Item -LiteralPath (Join-Path $repoRoot ((Split-Path $_ -Parent) + "\premake5.lua")) -ErrorAction SilentlyContinue })
    foreach ($lua in $luaFiles) {
        if ($lua -and $lua.LastWriteTimeUtc -gt $baselineTime) { return "$(Get-RelativePath $lua.FullName) changed" }
    }
    $known = @(Get-Content -LiteralPath $baselinePath)
    $unlisted = Get-UnlistedSources
    foreach ($file in $unlisted) {
        if ($known -notcontains $file) { return "$file not in any project" }
    }
    return $null
}

function Invoke-Premake {
    Write-Host "[build] regenerating project files (premake5 vs2022)"
    Push-Location $repoRoot
    try {
        $out = & "vendor\bin\premake5.exe" vs2022 2>&1
        if ($LASTEXITCODE -ne 0) { $out | Write-Host; throw "premake failed" }
    }
    finally { Pop-Location }
}

# Parses MSBuild/dotnet console output into deduplicated diagnostics.
function Write-Diagnostics([string[]]$lines, $changed) {
    $pattern = '^\s*(?:\d+>)?(?<loc>.+?)\s*:\s*(?<kind>fatal error|error|warning)\s+(?<code>[A-Za-z]+\d+)\s*:\s*(?<msg>.*?)(?:\s+\[[^\]]+\])?\s*$'
    $seen = New-Object 'System.Collections.Generic.HashSet[string]'
    $errors = New-Object System.Collections.Generic.List[string]
    $warns = New-Object System.Collections.Generic.List[string]
    foreach ($line in $lines) {
        $m = [regex]::Match($line, $pattern)
        if (-not $m.Success) { continue }
        $code = $m.Groups["code"].Value
        $loc = $m.Groups["loc"].Value
        $file = $loc -replace '\(\d+(,\d+)?\)$', ''
        if ($file -match '^[A-Za-z]:\\') { $relFile = Get-RelativePath $file; $loc = $loc.Replace($file, $relFile) } else { $relFile = $file }
        $text = "${loc}: $code $($m.Groups['msg'].Value)"
        if (-not $seen.Add($text)) { continue }
        if ($m.Groups["kind"].Value -like "*error") {
            $errors.Add($text)
        }
        elseif ($Warnings -ne "none" -and $ignoredWarnings -notcontains $code) {
            if ($Warnings -eq "all" -or $changed.Contains($relFile)) { $warns.Add($text) }
        }
    }
    foreach ($w in $warns) { Write-Host "warning $w" -ForegroundColor Yellow }
    $shown = 0
    foreach ($e in $errors) {
        if ($shown -ge $MaxErrors) { Write-Host "... $($errors.Count - $shown) more errors (see log)" -ForegroundColor Red; break }
        Write-Host "error $e" -ForegroundColor Red
        $shown++
    }
    return $errors.Count
}

function Invoke-Logged([string]$name, [string]$exe, [string[]]$arguments, $changed) {
    $log = Join-Path $logDir "$name.log"
    $ErrorActionPreference = "Continue"  # native stderr must not throw
    $sw = [System.Diagnostics.Stopwatch]::StartNew()
    $output = & $exe @arguments 2>&1 | ForEach-Object { "$_" }
    $code = $LASTEXITCODE
    $sw.Stop()
    [System.IO.File]::WriteAllLines($log, [string[]]$output)
    $errorCount = Write-Diagnostics $output $changed
    $secs = [math]::Round($sw.Elapsed.TotalSeconds, 1)
    if ($code -ne 0) {
        if ($errorCount -eq 0) {
            # Failure without a parseable diagnostic (e.g. MSB3073 copy step): show the tail.
            $output | Select-Object -Last 15 | ForEach-Object { Write-Host "  $_" }
        }
        Write-Host "[build] $name FAILED ($errorCount errors, ${secs}s) log: $(Get-RelativePath $log)" -ForegroundColor Red
        return $false
    }
    Write-Host "[build] $name ok (${secs}s)" -ForegroundColor Green
    return $true
}

function Get-ProjectForFile([string]$path) {
    $rel = Get-RelativePath $path
    if ($rel.StartsWith("Funke-UILauncher\", [System.StringComparison]::OrdinalIgnoreCase)) { return "Launcher" }
    if ($rel.StartsWith("Funke-EditorCore\", [System.StringComparison]::OrdinalIgnoreCase)) { return "UIEditor" }
    if ($rel.StartsWith("Funke-EditorRuntime\imgui\", [System.StringComparison]::OrdinalIgnoreCase)) { return "Runtime" }
    if ($rel.StartsWith("Funke-Launcher\", [System.StringComparison]::OrdinalIgnoreCase)) { return "LegacyLauncher" }
    $best = $null
    foreach ($key in $nativeProjects.Keys) {
        $dir = Split-Path $nativeProjects[$key] -Parent
        if ($rel.StartsWith("$dir\", [System.StringComparison]::OrdinalIgnoreCase)) {
            if (-not $best -or $dir.Length -gt (Split-Path $nativeProjects[$best] -Parent).Length) { $best = $key }
        }
    }
    if (-not $best) { throw "No native project owns $rel" }
    return $best
}

# --- outputs held by running processes ---------------------------------------
# Other sessions' editors, games, tests and funke.exe run straight from bin\ and keep their exe/dll/pdb open,
# which failed links (LNK1104/LNK1201, a failed link even deletes its output) and deploys until they quit.
# Windows lets an in-use file be renamed (the holder keeps its mapping), so a locked output is moved aside
# and the new one written in its place. Anything moved aside but not rewritten is restored after the build.
$script:MovedAside = New-Object System.Collections.Generic.List[object]

function Test-FileLocked([string]$path) {
    if (-not (Test-Path -LiteralPath $path)) { return $false }
    try { $stream = [System.IO.File]::Open($path, "Open", "ReadWrite", "None"); $stream.Dispose(); return $false }
    catch { return $true }
}

function Move-LockedAside([string]$path) {
    if (-not (Test-FileLocked $path)) { return $false }
    $aside = "$path.locked-$(Get-Date -Format 'yyyyMMddHHmmssfff')"
    try { [System.IO.File]::Move($path, $aside) }
    catch { return $false }
    $script:MovedAside.Add([pscustomobject]@{ Path = $path; Aside = $aside })
    Write-Host "[build] $(Get-RelativePath $path) is in use - moved aside so this build can replace it"
    return $true
}

# Copy-Item that falls back to moving a locked target aside.
function Install-File([string]$source, [string]$target) {
    try { Copy-Item -LiteralPath $source -Destination $target -Force }
    catch {
        if (-not (Move-LockedAside $target)) { throw }
        Copy-Item -LiteralPath $source -Destination $target -Force
    }
}

# What linking/postbuild of a target writes that a running process may hold.
function Get-TargetOutputs([string]$target) {
    $outputs = New-Object System.Collections.Generic.List[string]
    $exe = @{ Runtime = "Funke-Runtime\Funke-Runtime"; Launcher = "Funke-Launcher\Funke-Launcher";
        LegacyLauncher = "Funke-Launcher\Funke-Launcher-Legacy"; CLI = "Funke-CLI\funke"; UIEditor = "Funke-Editor\Funke-Editor"; EngineTests = "Funke-Engine-Tests\Funke-Engine-Tests"; EditorTests = "Funke-Editor-Tests\Funke-Editor-Tests" }
    if ($target -eq "Engine") {
        foreach ($name in "Funke-Engine\Funke-Engine", "Tracy\Tracy") { foreach ($ext in ".dll", ".pdb") { $outputs.Add((Join-Path $binDir "$name$ext")) } }
    }
    elseif ($exe.ContainsKey($target)) {
        $folder = Join-Path $binDir (Split-Path $exe[$target] -Parent)
        foreach ($ext in ".exe", ".pdb") { $outputs.Add((Join-Path $binDir "$($exe[$target])$ext")) }
        # The post-build step copies the engine, SDL, Tracy, nethost and ScriptCore next to the exe.
        if (Test-Path -LiteralPath $folder) {
            Get-ChildItem -LiteralPath $folder -File -ErrorAction SilentlyContinue |
                Where-Object { $_.Extension -in ".dll", ".exe", ".pdb" } | ForEach-Object { $outputs.Add($_.FullName) }
        }
    }
    return $outputs
}

function Restore-UnreplacedOutputs {
    foreach ($moved in $script:MovedAside) {
        if (-not (Test-Path -LiteralPath $moved.Path) -and (Test-Path -LiteralPath $moved.Aside)) {
            Copy-Item -LiteralPath $moved.Aside -Destination $moved.Path -Force
        }
    }
}

# Earlier moved-aside files whose holder has exited.
function Remove-FreedLeftovers {
    if (-not (Test-Path -LiteralPath $binDir)) { return }
    Get-ChildItem -LiteralPath $binDir -Recurse -File -Filter "*.locked-*" -ErrorAction SilentlyContinue |
        ForEach-Object { Remove-Item -LiteralPath $_.FullName -Force -ErrorAction SilentlyContinue }
}

# Same reason as Sync-EngineDll: only a relinking Editor/Runtime copies ScriptCore, so a C#-only change
# would otherwise leave them (and every game build staged from them) on the old assembly.
function Sync-ScriptCore {
    $sourceDir = Join-Path $binDir "Funke-ScriptCore"
    $source = Join-Path $sourceDir "Funke-ScriptCore.dll"
    if (-not (Test-Path -LiteralPath $source)) { return }
    $srcTime = (Get-Item -LiteralPath $source).LastWriteTimeUtc
    # The bundled editor loads the DLL beside its exe, but refreshes project references from the SDK.
    # Check each copy independently so an already current host cannot mask a stale package.
    $sdkCore = "Funke-Launcher\EngineSDK\Funke-ScriptCore"
    foreach ($consumer in (@("Funke-Editor", "Funke-Launcher", "Funke-Runtime", "Funke-CLI") + $sdkCore)) {
        $target = Join-Path $binDir "$consumer\Funke-ScriptCore.dll"
        if (-not (Test-Path -LiteralPath $target)) { continue }
        $targetItem = Get-Item -LiteralPath $target
        if ($targetItem.LastWriteTimeUtc -eq $srcTime -and $targetItem.Length -eq (Get-Item -LiteralPath $source).Length) { continue }
        try {
            foreach ($ext in ".dll", ".pdb", ".xml", ".api.json", ".deps.json", ".runtimeconfig.json", ".Analyzers.dll", ".props") {
                if ($consumer -in $sdkCore -and $ext -eq ".pdb") { continue }
                $file = Join-Path $sourceDir "Funke-ScriptCore$ext"
                if (Test-Path -LiteralPath $file) { Install-File $file (Join-Path $binDir "$consumer\Funke-ScriptCore$ext") }
            }
            Write-Host "[build] deployed Funke-ScriptCore.dll -> $consumer"
            $script:DeployFailures.Remove("$consumer\Funke-ScriptCore.dll")
        }
        catch {
            Write-Host "[build] could not update $consumer\Funke-ScriptCore.dll (in use? close the app): $($_.Exception.Message)" -ForegroundColor Yellow
            $script:DeployFailures["$consumer\Funke-ScriptCore.dll"] = $_.Exception.Message
        }
    }
}

# The editor loads a private copy from <exe>\ScriptCompiler\ so this build output is never locked by it.
function Sync-ScriptCompiler {
    $sourceDir = Join-Path $binDir "Funke-ScriptCompiler"
    $source = Join-Path $sourceDir "Funke-ScriptCompiler.dll"
    if (-not (Test-Path -LiteralPath $source)) { return }
    $srcTime = (Get-Item -LiteralPath $source).LastWriteTimeUtc
    foreach ($consumer in "Funke-Editor", "Funke-Launcher") {
        if (-not (Test-Path -LiteralPath (Join-Path $binDir $consumer))) { continue }
        $targetDir = Join-Path $binDir "$consumer\ScriptCompiler"
        $target = Join-Path $targetDir "Funke-ScriptCompiler.dll"
        if ((Test-Path -LiteralPath $target) -and (Get-Item -LiteralPath $target).LastWriteTimeUtc -eq $srcTime) { continue }
        try {
            New-Item -ItemType Directory -Force -Path $targetDir | Out-Null
            foreach ($file in "Funke-ScriptCompiler.dll", "Funke-ScriptCompiler.pdb", "Funke-ScriptCompiler.deps.json") {
                $path = Join-Path $sourceDir $file
                if (Test-Path -LiteralPath $path) { Install-File $path (Join-Path $targetDir $file) }
            }
            Write-Host "[build] deployed Funke-ScriptCompiler.dll -> $consumer\ScriptCompiler"
            $script:DeployFailures.Remove("$consumer\ScriptCompiler")
        }
        catch {
            Write-Host "[build] could not update $consumer\ScriptCompiler (in use? close the app): $($_.Exception.Message)" -ForegroundColor Yellow
            $script:DeployFailures["$consumer\ScriptCompiler"] = $_.Exception.Message
        }
    }
}

function Sync-EngineDll {
    $source = Join-Path $binDir "Funke-Engine\Funke-Engine.dll"
    if (-not (Test-Path -LiteralPath $source)) { return }
    $srcTime = (Get-Item -LiteralPath $source).LastWriteTimeUtc
    foreach ($consumer in "Funke-Launcher", "Funke-Runtime", "Funke-CLI", "Funke-Editor", "Funke-Engine-Tests", "Funke-Editor-Tests") {
        $target = Join-Path $binDir "$consumer\Funke-Engine.dll"
        if (-not (Test-Path -LiteralPath $target)) { continue }
        if ((Get-Item -LiteralPath $target).LastWriteTimeUtc -eq $srcTime) { continue }
        try {
            Install-File $source $target
            $pdb = [System.IO.Path]::ChangeExtension($source, ".pdb")
            if (Test-Path -LiteralPath $pdb) {
                try { Install-File $pdb ([System.IO.Path]::ChangeExtension($target, ".pdb")) } catch { }
            }
            Write-Host "[build] deployed Funke-Engine.dll -> $consumer"
            $script:DeployFailures.Remove("$consumer\Funke-Engine.dll")
        }
        catch {
            Write-Host "[build] could not update $consumer\Funke-Engine.dll (in use? close the app): $($_.Exception.Message)" -ForegroundColor Yellow
            $script:DeployFailures["$consumer\Funke-Engine.dll"] = $_.Exception.Message
        }
    }
}

# The Launcher starts its own copies of the editor, player and CLI, which only its postbuild (CopyEngineSdk)
# refreshes; an Editor-only build would leave the Launcher opening an outdated editor.
function Sync-LauncherHosts {
    $launcher = "Funke-Launcher"
    $launcherDir = Join-Path $binDir $launcher
    foreach ($exe in "Funke-Editor\Funke-Editor.exe", "Funke-Runtime\Funke-Runtime.exe", "Funke-CLI\funke.exe", "Pkg.Funke.UI.Native\Pkg.Funke.UI.Native.dll") {
        $source = Join-Path $binDir $exe
        $target = Join-Path $launcherDir (Split-Path $exe -Leaf)
        if (-not (Test-Path -LiteralPath $source)) { continue }
        $targetItem = Get-Item -LiteralPath $target -ErrorAction SilentlyContinue
        # Launcher folders staged before the UI editor shipped lack it; without it the launcher finds no editor.
        if (-not $targetItem -and -not ($exe -like "Funke-Editor*" -and (Test-Path -LiteralPath (Join-Path $launcherDir "Funke-Launcher.exe")))) { continue }
        $sourceItem = Get-Item -LiteralPath $source
        if ($targetItem -and $targetItem.LastWriteTimeUtc -eq $sourceItem.LastWriteTimeUtc -and $targetItem.Length -eq $sourceItem.Length) { continue }
        $name = Split-Path $exe -Leaf
        try {
            Install-File $source $target
            Write-Host "[build] deployed $name -> $launcher"
            $script:DeployFailures.Remove("$launcher\$name")
        }
        catch {
            Write-Host "[build] could not update $launcher\$name (in use? close the app): $($_.Exception.Message)" -ForegroundColor Yellow
            $script:DeployFailures["$launcher\$name"] = $_.Exception.Message
        }
    }
}

function Get-EnginePackageStamps {
    Get-ChildItem -Path (Join-Path $binDir "Pkg.*.Native\*.dll.funkeabi") -ErrorAction SilentlyContinue |
        Where-Object { Select-String -LiteralPath $_.FullName -Pattern '^reuse_sha256=' -Quiet }
}

# Only Editor and Launcher builds reference the engine's own packages. After any other build of the engine they would
# name the previous one, and projects opened from the Launcher could not reuse them.
function Update-EnginePackages {
    $engine = Join-Path $binDir "Funke-Engine\Funke-Engine.dll"
    if (-not (Test-Path -LiteralPath $engine) -or -not (Test-Path -LiteralPath (Join-Path $binDir "Funke-Launcher\EngineSDK"))) { return }
    $hash = (Get-FileHash -LiteralPath $engine).Hash.ToLowerInvariant()
    foreach ($stamp in @(Get-EnginePackageStamps)) {
        if (Select-String -LiteralPath $stamp.FullName -Pattern "^engine_sha256=$hash" -Quiet) { continue }
        $name = $stamp.Directory.Name
        $project = Join-Path $repoRoot "premake\generated\$name\$name.vcxproj"
        if (-not (Test-Path -LiteralPath $project)) { continue }
        if (-not (Invoke-Logged $name $msbuild ($common + @($project, "-p:BuildProjectReferences=false")) $changed)) { continue }
        if (Select-String -LiteralPath $stamp.FullName -Pattern "^engine_sha256=$hash" -Quiet) { continue }
        # Up to date against the new engine without a link: only the postbuild's stamp is missing.
        $command = ([xml](Get-Content -LiteralPath $project -Raw)).Project.ItemDefinitionGroup |
            Where-Object { $_.Condition -like "*'$Config|x64'*" } | ForEach-Object { $_.PostBuildEvent.Command }
        if ($command) { Push-Location (Split-Path $project -Parent); try { & cmd.exe /c $command | Out-Null } finally { Pop-Location } }
    }
}

# The Launcher links project packages against EngineSDK but starts the player beside it. With two engines there,
# the player refuses every package the Launcher builds, and a game with Funke.UI starts without its interface.
function Sync-EngineSdk {
    $source = Join-Path $binDir "Funke-Engine\Funke-Engine.dll"
    $sdk = Join-Path $binDir "Funke-Launcher\EngineSDK"
    $target = Join-Path $sdk "bin\$Config-windows-x86_64\Funke-Engine\Funke-Engine.dll"
    if (-not (Test-Path -LiteralPath $source) -or -not (Test-Path -LiteralPath $target)) { return }
    # A package rebuilt after the engine was staged counts too: with an outdated one there, every project compiles
    # Funke.UI itself on its next Open or Play (~30 s each).
    $stalePackage = Get-EnginePackageStamps | Where-Object {
        $staged = Join-Path $sdk "bin\$Config-windows-x86_64\$($_.Directory.Name)\$($_.Name)"
        -not (Test-Path -LiteralPath $staged) -or (Get-FileHash -LiteralPath $_.FullName).Hash -ne (Get-FileHash -LiteralPath $staged).Hash
    }
    if (-not $stalePackage -and (Get-FileHash -LiteralPath $source).Hash -eq (Get-FileHash -LiteralPath $target).Hash) { return }
    $log = Join-Path $logDir "EngineSDK.log"
    $previous = $ErrorActionPreference
    $ErrorActionPreference = "Continue"
    & python (Join-Path $repoRoot "scripts\CopyEngineSdk.py") $sdk $repoRoot $binDir *> $log
    $code = $LASTEXITCODE
    $ErrorActionPreference = $previous
    if ($code -eq 0) {
        Write-Host "[build] staged Funke-Launcher\EngineSDK for the new engine"
        $script:DeployFailures.Remove("Funke-Launcher\EngineSDK")
    }
    else {
        Write-Host "[build] could not update Funke-Launcher\EngineSDK, see $log" -ForegroundColor Yellow
        $script:DeployFailures["Funke-Launcher\EngineSDK"] = "CopyEngineSdk exit code $code"
    }
}

# --- main -------------------------------------------------------------------

# Consumer copies that stayed stale. A stale Funke-Engine.dll next to a fresh exe dies before main
# (STATUS_ENTRYPOINT_NOT_FOUND) without a word, so this fails the build instead of only warning.
$script:DeployFailures = @{}

# `powershell -File` passes "a,b" as one string; split it here.
$Project = @($Project | ForEach-Object { $_ -split ',' } | Where-Object { $_ })
$File = @($File | ForEach-Object { $_ -split ',' } | Where-Object { $_ })
if ($Project.Count -eq 0 -and $File.Count -eq 0) { $Project = @("Engine") }
$validProjects = @($nativeProjects.Keys) + @($managedProjects.Keys) + @("Tests", "All", "Editor", "UILauncher")
foreach ($p in $Project) { if ($validProjects -notcontains $p) { throw "Unknown project '$p'. Valid: $($validProjects -join ', ')" } }
$expanded = New-Object System.Collections.Generic.List[string]
foreach ($p in $Project) {
    switch ($p) {
        "Editor" { $expanded.Add("UIEditor") }
        "Tests" { $expanded.Add("EngineTests"); $expanded.Add("EditorTests") }
        "All" { foreach ($k in "Engine", "ScriptCore", "ScriptCompiler", "UIEditor", "Runtime", "PackageTool", "LegacyLauncher", "Launcher", "CLI", "EngineTests", "EditorTests") { $expanded.Add($k) } }
        # A .vcxproj built directly ignores the solution's dependson; without the PackageTool output the
        # Launcher postbuild (CopyEngineSdk) stops before staging EngineSDK\Licenses, which game builds need.
        { $_ -in "Launcher", "UILauncher" } { $expanded.Add("PackageTool"); $expanded.Add("LegacyLauncher"); $expanded.Add("Launcher") }
        default { $expanded.Add($p) }
    }
}
$targets = $expanded | Select-Object -Unique

# Builds from parallel sessions share bin-int\ (object files, PCH) and bin\: two MSBuild runs on one project
# fail with locked .obj files or "Permission denied". One build at a time per checkout and configuration;
# the next one waits here and then finds most of the work done.
$lockName = "Local\FunkeBuild-" + [BitConverter]::ToString(
    [Security.Cryptography.SHA1]::Create().ComputeHash([Text.Encoding]::UTF8.GetBytes($repoRoot.ToLowerInvariant() + "|" + $Config))).Replace("-", "").Substring(0, 16)
$lockInfo = Join-Path $logDir "build-lock-$Config.txt"
$buildLock = New-Object System.Threading.Mutex($false, $lockName)
$haveLock = $false
try { $haveLock = $buildLock.WaitOne(0) } catch [System.Threading.AbandonedMutexException] { $haveLock = $true }
if (-not $haveLock) {
    $holder = if (Test-Path -LiteralPath $lockInfo) { (Get-Content -LiteralPath $lockInfo -Raw).Trim() } else { "another session" }
    Write-Host "[build] waiting for the build of $holder"
    $waitStart = Get-Date
    try { [void]$buildLock.WaitOne() } catch [System.Threading.AbandonedMutexException] { }
    $haveLock = $true
    Write-Host ("[build] waited {0:N0}s" -f ((Get-Date) - $waitStart).TotalSeconds)
}
[System.IO.File]::WriteAllText($lockInfo, "pid $PID ($(($Project + $File) -join ',')) since $(Get-Date -Format 'HH:mm:ss')")
try {

Remove-FreedLeftovers

$baselinePath = Join-Path $logDir "premake-unlisted.txt"
$doRegen = [bool]$Regen
if (-not $doRegen -and -not $NoRegenCheck) {
    $reason = Get-StaleReason $baselinePath
    if ($reason) { Write-Host "[build] project files stale: $reason"; $doRegen = $true }
}
if ($doRegen) {
    Invoke-Premake
    $unlisted = Get-UnlistedSources
    [System.IO.File]::WriteAllLines($baselinePath, $unlisted.ToArray())
}

$msbuild = Get-MSBuild
$changed = Get-ChangedFiles
$common = @("-nologo", "-v:minimal", "-clp:NoSummary", "-m", "-p:Configuration=$Config", "-p:Platform=x64", "-p:PreferredToolArchitecture=x64")
$ok = $true

if ($File.Count -gt 0) {
    $groups = @{}
    foreach ($f in $File) {
        $key = Get-ProjectForFile $f
        $projDir = Split-Path (Join-Path $repoRoot $nativeProjects[$key]) -Parent
        $relToProj = [System.IO.Path]::GetFullPath((Join-Path (Get-Location) $f))
        if ($relToProj.StartsWith($projDir, [System.StringComparison]::OrdinalIgnoreCase)) { $relToProj = $relToProj.Substring($projDir.Length).TrimStart('\') }
        elseif ($key -eq "Launcher") { $relToProj = "..\" + (Get-RelativePath $relToProj) }
        if (-not $groups.ContainsKey($key)) { $groups[$key] = New-Object System.Collections.Generic.List[string] }
        $groups[$key].Add($relToProj)
    }
    foreach ($key in $groups.Keys) {
        $msArgs = $common + @((Join-Path $repoRoot $nativeProjects[$key]), "-t:ClCompile", "-p:BuildProjectReferences=false", "-p:SelectedFiles=$($groups[$key] -join '%3B')")
        Write-Verbose ($msArgs -join " ")
        if (-not (Invoke-Logged "compile-$key" $msbuild $msArgs $changed)) { $ok = $false }
    }
}

# Several native targets build in one MSBuild run: they all reference the engine, so it builds once and the
# rest build side by side (Directory.Build.props still caps cl.exe machine-wide). Run one after another, an
# `All` build spent ~170 s after the engine with most cores idle. Managed targets keep their order and go
# first, because the Launcher's postbuild stages PackageTool's output.
$nativeTargets = @($targets | Where-Object { $nativeProjects.Contains($_) })
# Launch Standalone needs the matching player even when building the editor outside the solution.
if ($nativeTargets -contains "UIEditor" -and $nativeTargets -notcontains "Runtime" -and
    (Test-Path -LiteralPath (Join-Path $repoRoot $nativeProjects.Runtime))) {
    $nativeTargets += "Runtime"
}
if ($nativeTargets.Count -ge 2) {
    $targets = @($targets | Where-Object { $managedProjects.Contains($_) }) + @("<parallel>")
}

function Invoke-ParallelNative([string[]]$names) {
    $proj = Join-Path $logDir "parallel-build-$Config-$($names -join '-').proj"
    $items = ($names | ForEach-Object { "    <P Include=`"$([System.Security.SecurityElement]::Escape((Join-Path $repoRoot $nativeProjects[$_])))`" />" }) -join "`r`n"
    $target = if ($Rebuild) { "Rebuild" } else { "Build" }
    $xml = "<Project>`r`n  <ItemGroup>`r`n$items`r`n  </ItemGroup>`r`n  <Target Name=`"Build`">`r`n    <MSBuild Projects=`"@(P)`" Targets=`"$target`" BuildInParallel=`"true`" />`r`n  </Target>`r`n</Project>`r`n"
    [System.IO.File]::WriteAllText($proj, $xml)
    $label = $names -join ","
    $built = Invoke-Logged $label $msbuild ($common + @($proj)) $changed
    if (-not $built -and (Select-String -LiteralPath (Join-Path $logDir "$label.log") -Pattern 'LNK1104|LNK1201|LNK1168|MSB3021|MSB3026|MSB3027|MSB3073' -Quiet)) {
        $moved = 0
        foreach ($output in (@("Engine") + $names | ForEach-Object { Get-TargetOutputs $_ } | Select-Object -Unique)) {
            if (Move-LockedAside $output) { $moved++ }
        }
        if ($moved -gt 0) {
            Write-Host "[build] retrying $label with the locked outputs moved aside"
            $built = Invoke-Logged $label $msbuild ($common + @($proj)) $changed
        }
    }
    if (-not $built) {
        # Name the projects that reported errors; MSBuild appends the project path to each diagnostic.
        $log = [System.IO.File]::ReadAllText((Join-Path $logDir "$label.log"))
        foreach ($n in $names) {
            if ($log -match ("error [A-Z]+\d+:[^\r\n]*\[" + [regex]::Escape((Join-Path $repoRoot $nativeProjects[$n])) + "\]")) {
                Write-Host "[build]   $n has errors" -ForegroundColor Red
            }
        }
    }
    # Copies only what changed, so this is also right after a partial failure.
    if (-not $NoDeploy) { Sync-EngineDll; Sync-ScriptCompiler }
    return $built
}

foreach ($t in $targets) {
    if ($t -eq "<parallel>") {
        if (-not (Invoke-ParallelNative $nativeTargets)) { $ok = $false }
        continue
    }
    if ($managedProjects.Contains($t)) {
        $msArgs = @("build", (Join-Path $repoRoot $managedProjects[$t]), "-c", $Config, "-p:Platform=x64", "-nologo", "-v:q", "-clp:NoSummary")
        if ($Rebuild) { $msArgs += "--no-incremental" }
        if (Invoke-Logged $t "dotnet" $msArgs $changed) {
            if (-not $NoDeploy) {
                if ($t -eq "ScriptCore") { Sync-ScriptCore }
                elseif ($t -eq "ScriptCompiler") { Sync-ScriptCompiler }
            }
        }
        else {
            $ok = $false
        }
        continue
    }
    $msArgs = $common + @((Join-Path $repoRoot $nativeProjects[$t]))
    if ($Rebuild) { $msArgs += "-t:Rebuild" }
    $built = Invoke-Logged $t $msbuild $msArgs $changed
    if (-not $built -and (Select-String -LiteralPath (Join-Path $logDir "$t.log") -Pattern 'LNK1104|LNK1201|LNK1168|MSB3021|MSB3026|MSB3027|MSB3073' -Quiet)) {
        # Moved only after a lock failure: a missing output would make MSBuild relink an up-to-date target.
        # Engine outputs too: every native target relinks the engine first when its sources changed.
        $moved = 0
        foreach ($output in (@(Get-TargetOutputs "Engine") + @(Get-TargetOutputs $t) | Select-Object -Unique)) {
            if (Move-LockedAside $output) { $moved++ }
        }
        if ($moved -gt 0) {
            Write-Host "[build] retrying $t with the locked outputs moved aside"
            $built = Invoke-Logged $t $msbuild $msArgs $changed
        }
    }
    if ($built) {
        if (-not $NoDeploy) { Sync-EngineDll; Sync-ScriptCompiler }
    }
    else {
        $ok = $false
    }
}

# Every copy of the engine and ScriptCore follows bin\, whichever target was built: a session that built only
# the engine must not leave a ScriptCore copy that another session's build left behind.
if (-not $NoDeploy) { Sync-EngineDll; Sync-ScriptCore; Update-EnginePackages; Sync-LauncherHosts; Sync-EngineSdk }

Restore-UnreplacedOutputs

}
finally {
    Remove-Item -LiteralPath $lockInfo -ErrorAction SilentlyContinue
    if ($haveLock) { $buildLock.ReleaseMutex() }
    $buildLock.Dispose()
}

if ($script:DeployFailures.Count -gt 0) {
    Write-Host "[build] DEPLOY FAILED - these copies are stale, close the app using them and rerun:" -ForegroundColor Red
    foreach ($key in ($script:DeployFailures.Keys | Sort-Object)) { Write-Host "  bin\$Config-windows-x86_64\$key" -ForegroundColor Red }
    $ok = $false
}
if ($ok) { exit 0 } else { exit 1 }
