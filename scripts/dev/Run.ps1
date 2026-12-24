<#
.SYNOPSIS
    Launch a Funke app, screenshot its window, close it, and report log
    warnings/errors and crash dumps. Lets an agent verify runtime behaviour.

.DESCRIPTION
    Without -Project a throwaway sandbox project (bin-int/_agent/SandboxProject)
    is staged, so the user's own projects are never touched. -Recent opens the
    project the Launcher used last instead.

    Every run is kept apart from parallel runs: screenshots go to
    bin-int/_agent/run/shots-<run id>/, the engine writes the run's own log to
    bin-int/_agent/run/logs/<app>-<run id>.log (FUNKE_LOG_FILE), copied to
    run/<app>.log. Runtime runs start a private snapshot of the player folder,
    rebuild the project's stale native packages against its Funke-Engine.dll
    (funke package build) and build the game against its Funke-ScriptCore.

.EXAMPLE
    scripts\dev\Run.ps1                                  # Editor on the sandbox project
    scripts\dev\Run.ps1 -App Runtime -Project C:\Games\Foo -Seconds 5 -Shots 3
    scripts\dev\Run.ps1 -Recent -KeepOpen
    scripts\dev\Run.ps1 -Project bin-int\_agent\My3D -EditorView   # screenshot the Editor View tab instead of the Game View
    scripts\dev\Run.ps1 -Project bin-int\_agent\My3D -EditorView -DrawMode triangle   # Editor View in the Triangle draw mode
    scripts\dev\Run.ps1 -App Runtime -Variant 2d -Project <dir>     # module-reduced runtime from premake --without-3d
    scripts\dev\Run.ps1 -App Launcher -LauncherPage templates       # screenshot the Launcher's Templates page
    scripts\dev\Run.ps1 -App Launcher -LauncherDialog info          # ... with the Project Info dialog open on the first project
    scripts\dev\Run.ps1 -OpenWindow build,buildprofiles             # editor with those windows open
    scripts\dev\Run.ps1 -App Runtime -Project <dir> -ScreenshotAt 2s,5s -FixedStep 60   # engine screenshots at game time
    scripts\dev\Run.ps1 -App Runtime -Project <dir> -InputScript Tests\level5.json      # scripted input, quits itself
    scripts\dev\Run.ps1 -App Runtime -Project <dir> -Exec "physics.debug on" -ScreenshotAt 3s
    scripts\dev\Run.ps1 -App Runtime -Project <dir> -InputScript Tests\level5.json -FixedStep 60 -Headless   # no window, no GPU

    Windows start with --background: they never take focus, open behind the user's windows and keep
    running unfocused (fullscreen/maximized become a plain window filling the screen). -Foreground opts out.

    Runtime runs use the isolated player-data profile "agent" (PlayerPrefs/SaveData under
    Profiles\agent), so a test never changes the player's saves; -RealPrefs turns that off.
    With -ScreenshotAt / -InputScript / -QuitAt the game takes its own screenshots
    (bin-int/_agent/run/shots-<time>-<pid>/at-<time>.png) and quits itself; -Seconds is then only the timeout.
#>
[CmdletBinding()]
param(
    [ValidateSet("Editor", "Runtime", "Launcher")]
    [string]$App = "Editor",

    [ValidateSet("Debug", "Release", "Dist")]
    [string]$Config = "Release",

    # Engine-module runtime variant (bin\<Config>-windows-x86_64-<Variant>), e.g. 2d, 3d, nomodules.
    [string]$Variant = "",

    [string]$Project = "",
    [switch]$Recent,

    # Seconds to wait before the first screenshot. Editor runs without -Seconds take the shot once the editor
    # reports it finished loading (plus a short settle), at most 8 s.
    [double]$Seconds = 8,
    [int]$Shots = 1,
    [double]$Interval = 2,

    [string[]]$ExtraArgs = @(),
    [switch]$KeepOpen,
    # Let the window take focus and come to the front (default: --background, it opens behind the user's windows).
    [switch]$Foreground,
    # Editor only: bring the Editor View tab to the front (FUNKE_EDITOR_FOCUS_VIEW).
    [switch]$EditorView,
    # Editor only: bring the Game View tab to the front (FUNKE_EDITOR_FOCUS_VIEW=game).
    [switch]$GameView,
    # Editor only: enter play mode once the startup scene has loaded (FUNKE_EDITOR_AUTOPLAY).
    [switch]$Play,
    # Editor only: leave play mode again after this many seconds (FUNKE_EDITOR_AUTOSTOP); implies -Play.
    [double]$StopAfter = 0,
    # Editor only: reload the editor in-process once after this many seconds (FUNKE_EDITOR_AUTORELOAD).
    [double]$ReloadAfter = 0,
    # Editor only, with -ReloadAfter: remove this engine module (e.g. Funke.2D) right before the reload.
    [string]$RemoveModule = "",
    # Editor only: open these windows once loaded (FUNKE_EDITOR_OPEN): build, buildprofiles, projectsettings,
    # preferences, packages, profiler, gamestats (the Game View's Stats overlay), animation, animator.
    # projectsettings:Graphics (Display, Branding, Build, ...) also picks the page; settingssearch:<text> opens Project
    # Settings with that search (the window is its own OS window: capture it with PrintWindow, the screenshot shows the main one).
    # script:<full type name> opens a C#/Bolt editor window, e.g. script:Funke.InputActions.Editor.InputActionEditorWindow.
    [string[]]$OpenWindow = @(),
    # Editor only: select the first entity with this name once loaded and frame it in the 3D Editor View (FUNKE_EDITOR_SELECT).
    [string]$Select = "",
    # Editor only: start the Editor View in this draw mode (FUNKE_EDITOR_DRAW_MODE).
    [ValidateSet("", "triangle", "mixed")]
    [string]$DrawMode = "",
    # Editor and Launcher (dark/light only there): show this theme for the run without saving it to the user's
    # preferences (FUNKE_EDITOR_THEME, FUNKE_LAUNCHER_THEME).
    [ValidateSet("", "auto", "dark", "light", "liquid")]
    [string]$Theme = "",
    # Launcher only: start on this page (FUNKE_LAUNCHER_PAGE).
    [ValidateSet("", "templates", "assets", "settings", "new-project")]
    [string]$LauncherPage = "",
    # Launcher only: open one dialog once loaded, on the first project or the last template (FUNKE_LAUNCHER_DIALOG).
    [ValidateSet("", "project-menu", "info", "rename", "duplicate", "delete", "delete-final", "save-template", "edit-template", "delete-template", "refresh-template", "error", "restart")]
    [string]$LauncherDialog = "",
    # Runtime only: engine screenshots at game time ("2s", "2.5") or frame ("120f").
    [string[]]$ScreenshotAt = @(),
    # Runtime only: JSON input script (keys, mouse, touch, commands, screenshots, quit); see Editor/Testing.md.
    [string]$InputScript = "",
    # Runtime only: every frame advances exactly 1/FixedStep seconds.
    [double]$FixedStep = 0,
    # Runtime only: quit at this game time or frame.
    [string]$QuitAt = "",
    # Runtime only: dev console commands on the first game frame ("physics.debug on; timescale 2").
    [string]$Exec = "",
    # Runtime only: no window and no GPU work; the log and exit code are the result, screenshots are skipped. Without
    # -InputScript or -QuitAt the game quits after -Seconds.
    [switch]$Headless,
    # Runtime only: player-data profile; -RealPrefs uses the player's real PlayerPrefs/SaveData.
    [string]$PrefsProfile = "agent",
    [switch]$RealPrefs,
    # Runtime only: skip rebuilding stale project packages (funke package build), refreshing Packages/Funke-ScriptCore
    # and compiling the game's scripts before the run.
    [switch]$NoCompile,

    # Runtime only: run the shared bin\...\Funke-Runtime folder instead of a private snapshot of it.
    [switch]$NoSnapshot,
    [int]$MaxLogLines = 40
)

$ErrorActionPreference = "Stop"
$repoRoot = (Resolve-Path (Join-Path $PSScriptRoot "..\..")).Path
. (Join-Path $PSScriptRoot "LoaderExitCodes.ps1")
$exeName = if ($App -eq "Editor") { "Funke-Editor" } else { "Funke-$App" }
$outputFolder = if ($Variant) { "$Config-windows-x86_64-$Variant" } else { "$Config-windows-x86_64" }
$exe = Join-Path $repoRoot "bin\$outputFolder\$exeName\$exeName.exe"
if (-not (Test-Path -LiteralPath $exe)) { throw "Not built: $exe (run scripts\dev\Build.ps1 $App -Config $Config)" }
$outDir = Join-Path $repoRoot "bin-int\_agent\run"
New-Item -ItemType Directory -Force -Path $outDir | Out-Null
# Parallel sessions share bin-int\_agent\run: everything of one run (screenshots, log, player copy) is keyed by run id.
$runId = "{0:yyyyMMdd-HHmmss}-{1}" -f (Get-Date), $PID
$shotDir = Join-Path $outDir "shots-$runId"
$ownLog = Join-Path $outDir "logs\$App-$runId.log"

# Another session's build can replace DLLs in bin\ while this run starts or runs, and its ScriptCore copy can lag
# behind the freshly built one: the runtime then refuses the game ("C# reload refused"). A private snapshot of the
# player keeps exe, engine and ScriptCore consistent for the whole run.
$playerSnapshot = $null
if ($App -eq "Runtime" -and -not $NoSnapshot) {
    $playersDir = Join-Path $outDir "players"
    # Snapshots of earlier runs: a running player keeps its files locked, so only finished ones go.
    Get-ChildItem -LiteralPath $playersDir -Directory -ErrorAction SilentlyContinue |
        Where-Object { $_.LastWriteTime -lt (Get-Date).AddMinutes(-2) } |
        ForEach-Object { Remove-Item -LiteralPath $_.FullName -Recurse -Force -ErrorAction SilentlyContinue }
    $playerSnapshot = Join-Path $playersDir $runId
    & robocopy (Split-Path $exe -Parent) $playerSnapshot /E /XF *.pdb *.locked-* imgui.ini /R:3 /W:1 /NFL /NDL /NJH /NJS /NP | Out-Null
    if ($LASTEXITCODE -ge 8) { throw "Could not snapshot the player to $playerSnapshot (robocopy $LASTEXITCODE)" }
    # robocopy copies the source folder's date; a run starting now would take this snapshot for a leftover.
    (Get-Item -LiteralPath $playerSnapshot).LastWriteTime = Get-Date
    $exe = Join-Path $playerSnapshot "$exeName.exe"
}

$ScreenshotAt = @($ScreenshotAt | ForEach-Object { $_ -split ',' } | ForEach-Object { $_.Trim() } | Where-Object { $_ })
$engineDriven = $App -eq "Runtime" -and ($ScreenshotAt.Count -gt 0 -or $InputScript -or $QuitAt)
if ($App -ne "Runtime" -and ($ScreenshotAt.Count -gt 0 -or $InputScript -or $QuitAt -or $FixedStep -gt 0 -or $Exec -or $Headless)) {
    throw "-ScreenshotAt, -InputScript, -QuitAt, -FixedStep, -Exec and -Headless need -App Runtime"
}
# Without an explicit end the game quits shortly after its last screenshot.
if ($engineDriven -and -not $QuitAt -and -not $InputScript) {
    $frames = @($ScreenshotAt | Where-Object { $_ -match '^\d+f$' } | ForEach-Object { [int]($_.TrimEnd('f')) })
    $times = @($ScreenshotAt | Where-Object { $_ -notmatch 'f$' } | ForEach-Object {
        if ($_ -match '^([\d.]+)ms$') { [double]$Matches[1] / 1000 } else { [double]($_.TrimEnd('s')) } })
    $invariant = [Globalization.CultureInfo]::InvariantCulture
    if ($frames.Count -eq 0) { $QuitAt = [string]::Format($invariant, "{0}s", ($times | Measure-Object -Maximum).Maximum + 0.5) }
    elseif ($times.Count -eq 0) { $QuitAt = [string]::Format($invariant, "{0}f", ($frames | Measure-Object -Maximum).Maximum + 30) }
}

Add-Type -AssemblyName System.Drawing
if (-not ("FunkeAgent.WindowShot" -as [type])) {
    $drawingAssembly = [System.Drawing.Bitmap].Assembly
    $drawingReferences = @($drawingAssembly.Location, [System.Drawing.Rectangle].Assembly.Location)
    foreach ($reference in $drawingAssembly.GetReferencedAssemblies()) {
        if ($reference.Name -like 'System.Private.Windows.*') {
            $drawingReferences += [System.Reflection.Assembly]::Load($reference).Location
        }
    }
    Add-Type -ReferencedAssemblies ($drawingReferences | Select-Object -Unique) -TypeDefinition @"
using System;
using System.Drawing;
using System.Drawing.Imaging;
using System.Runtime.InteropServices;
namespace FunkeAgent {
public static class WindowShot {
    [StructLayout(LayoutKind.Sequential)] struct RECT { public int L, T, R, B; }
    [DllImport("user32.dll")] static extern bool GetWindowRect(IntPtr h, out RECT r);
    [DllImport("user32.dll")] static extern bool PrintWindow(IntPtr h, IntPtr hdc, uint flags);
    [DllImport("user32.dll")] public static extern bool SetProcessDPIAware();
    [DllImport("user32.dll")] public static extern bool IsWindowVisible(IntPtr h);
    // PW_RENDERFULLCONTENT captures DirectX/Vulkan swapchains even when the window is covered.
    public static bool Capture(IntPtr hwnd, string path) {
        RECT r;
        if (!GetWindowRect(hwnd, out r)) return false;
        int w = r.R - r.L, h = r.B - r.T;
        if (w <= 0 || h <= 0) return false;
        using (var bmp = new Bitmap(w, h, PixelFormat.Format32bppArgb))
        using (var g = Graphics.FromImage(bmp)) {
            IntPtr hdc = g.GetHdc();
            bool ok = PrintWindow(hwnd, hdc, 2);
            g.ReleaseHdc(hdc);
            if (!ok) return false;
            bmp.Save(path, ImageFormat.Png);
        }
        return true;
    }
}
}
"@
}
[void][FunkeAgent.WindowShot]::SetProcessDPIAware()

function Read-LogLines([string]$path, [long]$offset) {
    $stream = [System.IO.File]::Open($path, "Open", "Read", "ReadWrite")
    try {
        if ($offset -gt 0 -and $stream.Length -ge $offset) { [void]$stream.Seek($offset, "Begin") }
        $reader = New-Object System.IO.StreamReader($stream, [System.Text.Encoding]::UTF8)
        return @($reader.ReadToEnd() -split "`r?`n" | Where-Object { $_ })
    }
    finally { $stream.Dispose() }
}

function New-SandboxProject {
    $root = Join-Path $repoRoot "bin-int\_agent\SandboxProject"
    $scenes = Join-Path $root "Assets\Scenes"
    New-Item -ItemType Directory -Force -Path $scenes | Out-Null
    $projectJson = Join-Path $root "project.json"
    if (-not (Test-Path -LiteralPath $projectJson)) {
        $version = "0.0.0-dev"
        $meta = Join-Path (Split-Path $exe -Parent) "BuildMetadata.json"
        if (Test-Path -LiteralPath $meta) { $version = (Get-Content -LiteralPath $meta -Raw | ConvertFrom-Json).version }
        $json = @{
            projectFormatVersion     = 1
            name                     = "AgentSandbox"
            engineVersion            = $version
            startupScene             = "SampleScene"
            lastOpenedScene          = "SampleScene"
            buildScenes              = @("SampleScene")
            assetSerializationFormat = "Json"
        } | ConvertTo-Json
        [System.IO.File]::WriteAllText($projectJson, $json)
        [System.IO.File]::WriteAllText((Join-Path $scenes "SampleScene.scene"), '{ "version": 1, "name": "SampleScene", "entities": [] }')
    }
    return $root
}

if ($App -ne "Launcher") {
    if ($Recent) {
        $launcherJson = Join-Path $env:LOCALAPPDATA "Funke\Launcher\launcher.json"
        $entries = Get-Content -LiteralPath $launcherJson -Raw | ConvertFrom-Json
        $Project = ($entries | Sort-Object { $_.lastOpened } -Descending | Select-Object -First 1).path
    }
    if (-not $Project) { $Project = New-SandboxProject }
    $Project = (Resolve-Path -LiteralPath $Project).Path
}

# Every engine rebuild makes the project's native packages unloadable ("built against a different Funke-Engine
# binary"); rebuild them against the engine the player runs. A no-op check costs about 0.2 s.
if ($App -eq "Runtime" -and -not $NoCompile) {
    $projectJson = Join-Path $Project "project.json"
    $listsPackages = (Test-Path -LiteralPath $projectJson) -and
        @((Get-Content -LiteralPath $projectJson -Raw | ConvertFrom-Json).packages | Where-Object { $_ }).Count -gt 0
    $cli = Join-Path $repoRoot "bin\$outputFolder\Funke-CLI\funke.exe"
    # Package workspaces always link the default bin\<Config>-windows-x86_64\Funke-Engine, never a module variant's.
    if ($listsPackages -and $Variant) { Write-Host "[run] -Variant: project packages not checked (they build against the default engine)" }
    elseif ($listsPackages -and (Test-Path -LiteralPath $cli)) {
        $ErrorActionPreference = "Continue"
        $packageOutput = & $cli package build --project $Project --config $Config --engine (Join-Path (Split-Path $exe -Parent) "Funke-Engine.dll") 2>&1
        $packageExit = $LASTEXITCODE
        $ErrorActionPreference = "Stop"
        $packageLines = @($packageOutput | ForEach-Object { "$_" } | Where-Object { $_ -and $_ -notmatch '^(Building project packages|\[memory\])' })
        if ($packageExit -ne 0) {
            $packageLines | Select-Object -First 20 | ForEach-Object { Write-Host "[run] packages: $_" }
            throw "Project packages failed to build (funke package build --project $Project; -NoCompile skips this step)"
        }
        $rebuilt = @($packageLines | Where-Object { $_ -match '\brebuilt\b' })
        if ($rebuilt.Count -gt 0) { $rebuilt | ForEach-Object { Write-Host "[run] packages: $_" } }
        else { Write-Host "[run] packages: $(@($packageLines | Where-Object { $_ -match 'up to date$' }).Count) native package(s) up to date" }
    }
    elseif ($listsPackages) { Write-Host "[run] no $cli; project packages not checked" }
}

# The runtime refuses a game whose scripts were built against an older Funke-ScriptCore, and an uncompiled edit
# silently runs the previous DLL: refresh the project's ScriptCore copy and compile before every runtime run.
if ($App -eq "Runtime" -and -not $NoCompile) {
    $csproj = Get-ChildItem -LiteralPath $Project -Filter *.csproj -File -ErrorAction SilentlyContinue | Select-Object -First 1
    # A project that switched C# off (project.json modules, format 3) has nothing to compile.
    $projectJson = Join-Path $Project "project.json"
    if ($csproj -and (Test-Path -LiteralPath $projectJson)) {
        $settings = Get-Content -LiteralPath $projectJson -Raw | ConvertFrom-Json
        if ($settings.projectFormatVersion -ge 3 -and @($settings.modules) -notcontains "Funke.Scripting.CSharp") { $csproj = $null }
    }
    if ($csproj -and (Get-Content -LiteralPath $csproj.FullName -Raw).Contains("Funke-ScriptCore")) {
        $cli = Join-Path $repoRoot "bin\$outputFolder\Funke-CLI\funke.exe"
        # Native stderr lines (funke's memory report) must not turn into terminating errors under "Stop".
        $ErrorActionPreference = "Continue"
        if (Test-Path -LiteralPath $cli) { & $cli package refresh --project $Project 2>&1 | Out-Null }
        else { Write-Host "[run] no $cli; Packages\Funke-ScriptCore not refreshed" }
        # The game must build against the ScriptCore the player loads, not a newer one another build just produced.
        $playerCore = Join-Path (Split-Path $exe -Parent) "Funke-ScriptCore.dll"
        $projectCore = Join-Path $Project "Packages\Funke-ScriptCore\Funke-ScriptCore.dll"
        if ((Test-Path -LiteralPath $playerCore) -and (Test-Path -LiteralPath $projectCore) -and
            (Get-FileHash -LiteralPath $playerCore).Hash -ne (Get-FileHash -LiteralPath $projectCore).Hash) {
            foreach ($file in "Funke-ScriptCore.dll", "Funke-ScriptCore.xml") {
                $source = Join-Path (Split-Path $exe -Parent) $file
                if (Test-Path -LiteralPath $source) { Copy-Item -LiteralPath $source -Destination (Join-Path $Project "Packages\Funke-ScriptCore\$file") -Force }
            }
            Write-Host "[run] Packages\Funke-ScriptCore matched to the player's copy"
        }
        # A no-op `dotnet build` still costs 2-4 s; skip it when the game DLL is newer than every script input.
        $projectText = Get-Content -LiteralPath $csproj.FullName -Raw
        $assemblyName = if ($projectText -match '<AssemblyName>([^<]+)</AssemblyName>') { $Matches[1] } else { $csproj.BaseName }
        $outputDll = Join-Path $Project "bin\$Config\$assemblyName.dll"
        $upToDate = $false
        if (Test-Path -LiteralPath $outputDll) {
            $builtAt = (Get-Item -LiteralPath $outputDll).LastWriteTimeUtc
            # Inputs: sources and project files outside build output, plus every file the package refresh manages.
            $newer = Get-ChildItem -LiteralPath $Project -Recurse -File -Include *.cs, *.csproj, *.props, *.targets, global.json, *.dll -ErrorAction SilentlyContinue |
                Where-Object {
                    $relative = $_.FullName.Substring($Project.Length)
                    $relative -notmatch '\\(bin|obj|Builds|\.git|\.vs|\.funke|node_modules)\\' -and
                        ($_.Extension -ne '.dll' -or $relative -like '\Packages\*')
                } |
                Where-Object { $_.LastWriteTimeUtc -gt $builtAt } |
                Select-Object -First 1
            $upToDate = -not $newer
        }
        if ($upToDate) {
            $ErrorActionPreference = "Stop"
            Write-Host "[run] scripts: ScriptCore refreshed, $assemblyName.dll up to date"
        }
        else {
            $buildOutput = & dotnet build $csproj.FullName -c $Config -nologo -v q 2>&1
            $buildExit = $LASTEXITCODE
            $ErrorActionPreference = "Stop"
            if ($buildExit -ne 0) {
                $buildOutput | Select-String ' error ' | Select-Object -First 10 | ForEach-Object { Write-Host $_.Line }
                throw "Game scripts failed to compile ($($csproj.Name), -NoCompile skips this step)"
            }
            Write-Host "[run] scripts: ScriptCore refreshed, $($csproj.Name) compiled ($Config)"
        }
    }
}

# The engine writes this run's log to its own file (FUNKE_LOG_FILE), so parallel runs never mix.
New-Item -ItemType Directory -Force -Path (Split-Path $ownLog -Parent) | Out-Null
$dumpDir = Join-Path $env:LOCALAPPDATA "Funke\CrashDumps"
$started = Get-Date

$argList = @()
if ($Project) { $argList += "--project=`"$Project`"" }
if (-not $Foreground) { $argList += "--background" }
if ($App -eq "Runtime") {
    if (-not $RealPrefs -and $PrefsProfile) { $argList += "--prefs-profile=$PrefsProfile" }
    if ($ScreenshotAt.Count -gt 0) { $argList += "--screenshot-at=$($ScreenshotAt -join ',')" }
    if ($ScreenshotAt.Count -gt 0 -or $InputScript) { $argList += "--screenshot-dir=`"$shotDir`"" }
    if ($InputScript) { $argList += "--input-script=`"$((Resolve-Path -LiteralPath $InputScript).Path)`"" }
    if ($FixedStep -gt 0) { $argList += "--fixed-step=$([string]::Format([Globalization.CultureInfo]::InvariantCulture, '{0}', $FixedStep))" }
    if ($QuitAt) { $argList += "--quit-at=$QuitAt" }
    if ($Exec) { $argList += "--exec=`"$Exec`"" }
    if ($Headless) {
        $argList += "--headless"
        # There is no window to close from outside.
        if (-not $engineDriven) { $argList += "--quit-after=$([string]::Format([Globalization.CultureInfo]::InvariantCulture, '{0}', $Seconds))" }
    }
}
$argList += @($ExtraArgs | Where-Object { $_ })
Write-Host "[run] $exeName $($argList -join ' ')"
# Start-Process rejects an empty -ArgumentList (the Launcher runs without a project).
$startArgs = @{ FilePath = $exe; WorkingDirectory = (Split-Path $exe -Parent); PassThru = $true }
if ($argList.Count -gt 0) { $startArgs.ArgumentList = $argList }
$previousLogFile = $env:FUNKE_LOG_FILE
$env:FUNKE_LOG_FILE = $ownLog
$previousFocusView = $env:FUNKE_EDITOR_FOCUS_VIEW
$previousLauncherPage = $env:FUNKE_LAUNCHER_PAGE
$previousLauncherDialog = $env:FUNKE_LAUNCHER_DIALOG
$previousLauncherTheme = $env:FUNKE_LAUNCHER_THEME
$previousOpenWindow = $env:FUNKE_EDITOR_OPEN
$previousAutoplay = $env:FUNKE_EDITOR_AUTOPLAY
$previousAutostop = $env:FUNKE_EDITOR_AUTOSTOP
$previousAutoreload = $env:FUNKE_EDITOR_AUTORELOAD
$previousSelect = $env:FUNKE_EDITOR_SELECT
$previousDrawMode = $env:FUNKE_EDITOR_DRAW_MODE
$previousTheme = $env:FUNKE_EDITOR_THEME
if ($Select) { $env:FUNKE_EDITOR_SELECT = $Select }
if ($DrawMode) { $env:FUNKE_EDITOR_DRAW_MODE = $DrawMode }
if ($Theme) { $env:FUNKE_EDITOR_THEME = $Theme; $env:FUNKE_LAUNCHER_THEME = $Theme }
if ($Play -or $StopAfter -gt 0) { $env:FUNKE_EDITOR_AUTOPLAY = "1" }
if ($StopAfter -gt 0) { $env:FUNKE_EDITOR_AUTOSTOP = [string]$StopAfter }
if ($ReloadAfter -gt 0) { $env:FUNKE_EDITOR_AUTORELOAD = if ($RemoveModule) { "${ReloadAfter}:$RemoveModule" } else { [string]$ReloadAfter } }
if ($EditorView) { $env:FUNKE_EDITOR_FOCUS_VIEW = "editor" }
elseif ($GameView) { $env:FUNKE_EDITOR_FOCUS_VIEW = "game" }
if ($LauncherPage) { $env:FUNKE_LAUNCHER_PAGE = $LauncherPage }
if ($LauncherDialog) { $env:FUNKE_LAUNCHER_DIALOG = $LauncherDialog }
if ($OpenWindow.Count -gt 0) { $env:FUNKE_EDITOR_OPEN = (@($OpenWindow | ForEach-Object { $_ -split ',' }) -join ',') }
try { $proc = Start-Process @startArgs }
finally {
    $env:FUNKE_LOG_FILE = $previousLogFile
    $env:FUNKE_EDITOR_FOCUS_VIEW = $previousFocusView
    $env:FUNKE_LAUNCHER_PAGE = $previousLauncherPage
    $env:FUNKE_LAUNCHER_DIALOG = $previousLauncherDialog
    $env:FUNKE_LAUNCHER_THEME = $previousLauncherTheme
    $env:FUNKE_EDITOR_OPEN = $previousOpenWindow
    $env:FUNKE_EDITOR_AUTOPLAY = $previousAutoplay
    $env:FUNKE_EDITOR_AUTOSTOP = $previousAutostop
    $env:FUNKE_EDITOR_AUTORELOAD = $previousAutoreload
    $env:FUNKE_EDITOR_SELECT = $previousSelect
    $env:FUNKE_EDITOR_DRAW_MODE = $previousDrawMode
    $env:FUNKE_EDITOR_THEME = $previousTheme
}

$shotsTaken = New-Object System.Collections.Generic.List[string]
$deadline = $started.AddSeconds($Seconds)
# The editor now opens in 1-3 s; waiting the full default 8 s on every run was most of a Run.ps1 call.
$editorCli = Join-Path $repoRoot "bin\$outputFolder\Funke-CLI\funke.exe"
if ($App -eq "Editor" -and -not $PSBoundParameters.ContainsKey('Seconds') -and (Test-Path -LiteralPath $editorCli)) {
    $previousPreference = $ErrorActionPreference
    $ErrorActionPreference = "Continue"
    while ((Get-Date) -lt $deadline -and -not $proc.HasExited) {
        $status = (& $editorCli editor status --pid $proc.Id 2>$null) -join "`n"
        if ($LASTEXITCODE -eq 0 -and $status -match 'State:' -and $status -notmatch 'Busy:' -and $status -notmatch 'Scripts:\s+(building|compiling)') {
            $readyDeadline = (Get-Date).AddSeconds(1)  # let the first full frames reach the window
            if ($readyDeadline -lt $deadline) { $deadline = $readyDeadline }
            Write-Host ("[run] editor ready after {0:N1}s" -f ((Get-Date) - $started).TotalSeconds)
            break
        }
        Start-Sleep -Milliseconds 250
    }
    $ErrorActionPreference = $previousPreference
}
# Engine-driven runs end themselves; wall-clock shots only when asked for explicitly.
$wallClockShots = if ($Headless -or ($engineDriven -and -not $PSBoundParameters.ContainsKey('Shots'))) { 0 } else { $Shots }
if ($engineDriven -or $Headless) {
    $timeout = [Math]::Max($Seconds, 60)
    if (-not $proc.WaitForExit([int]($timeout * 1000)) -and $wallClockShots -eq 0) {
        Write-Host "[run] the game did not quit within ${timeout}s (missing quit step?)" -ForegroundColor Yellow
    }
}
for ($i = 1; $i -le $wallClockShots; $i++) {
    while ((Get-Date) -lt $deadline -and -not $proc.HasExited) { Start-Sleep -Milliseconds 200 }
    if ($proc.HasExited) { break }
    $proc.Refresh()
    $hwnd = $proc.MainWindowHandle
    New-Item -ItemType Directory -Force -Path $shotDir | Out-Null
    $shot = Join-Path $shotDir "$App-$i.png"
    if ($hwnd -ne [IntPtr]::Zero -and [FunkeAgent.WindowShot]::Capture($hwnd, $shot)) {
        $shotsTaken.Add($shot)
    }
    else {
        Write-Host "[run] screenshot $i failed (no main window yet?)" -ForegroundColor Yellow
    }
    $deadline = (Get-Date).AddSeconds($Interval)
}

$exitInfo = ""
if ($KeepOpen) {
    $exitInfo = "left running (pid $($proc.Id))"
}
elseif ($proc.HasExited) {
    $exitInfo = "exited on its own with code $($proc.ExitCode)"
    $loaderFailure = Get-LoaderFailure $proc.ExitCode
    if ($loaderFailure) { $exitInfo += " before main(): $loaderFailure" }
}
else {
    [void]$proc.CloseMainWindow()
    if ($proc.WaitForExit(20000)) {
        $exitInfo = "closed gracefully, exit code $($proc.ExitCode)"
    }
    else {
        $proc.Kill()
        $exitInfo = "did not close within 20s (modal dialog?) - killed"
    }
}

# This run's own log plus its rotations (<log>.1.log ...), oldest first, so a flood can't hide the first error.
$runLog = @()
$logBase = [IO.Path]::Combine((Split-Path $ownLog -Parent), [IO.Path]::GetFileNameWithoutExtension($ownLog))
foreach ($file in @(3..1 | ForEach-Object { "$logBase.$_.log" }) + @($ownLog)) {
    if (Test-Path -LiteralPath $file) { $runLog += Read-LogLines $file 0 }
}
# <App>.log is the latest run's copy for convenience; the run's own file stays in run\logs.
$runLogPath = Join-Path $outDir "$App.log"
[System.IO.File]::WriteAllLines($runLogPath, [string[]]$runLog)
if ($playerSnapshot -and -not $KeepOpen -and $proc.HasExited) {
    Remove-Item -LiteralPath $playerSnapshot -Recurse -Force -ErrorAction SilentlyContinue
}

$problems = @($runLog | Where-Object { $_ -match '\] \[(warning|error|critical)\] ' })
$dumps = @()
if (Test-Path -LiteralPath $dumpDir) {
    $dumps = @(Get-ChildItem -LiteralPath $dumpDir -File | Where-Object { $_.LastWriteTime -ge $started })
}

Write-Host "[run] $exitInfo"
Write-Host "[run] log: $($runLog.Count) lines -> $($ownLog.Substring($repoRoot.Length + 1)) (copy: bin-int\_agent\run\$App.log)"
if ($problems.Count -gt 0) {
    Write-Host "[run] $($problems.Count) warning/error lines:" -ForegroundColor Yellow
    $problems | Select-Object -First $MaxLogLines | ForEach-Object { Write-Host "  $_" }
    if ($problems.Count -gt $MaxLogLines) { Write-Host "  ... $($problems.Count - $MaxLogLines) more" }
}
foreach ($d in $dumps) { Write-Host "[run] CRASH DUMP: $($d.FullName)" -ForegroundColor Red }
foreach ($s in $shotsTaken) { Write-Host "[run] screenshot: $s" }
if ($App -eq "Runtime") {
    Get-ChildItem -LiteralPath $shotDir -Filter "*.png" -File -ErrorAction SilentlyContinue |
        Sort-Object LastWriteTime | ForEach-Object { Write-Host "[run] game screenshot: $($_.FullName)" }
}

$crashed = $dumps.Count -gt 0 -or ($proc.HasExited -and -not $KeepOpen -and $exitInfo -like "exited on its own*" -and $proc.ExitCode -ne 0)
if ($crashed) { exit 1 } else { exit 0 }
