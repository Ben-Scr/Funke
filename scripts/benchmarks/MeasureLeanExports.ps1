# Windows Release export smoke test and local startup benchmark. Run with pwsh.
[CmdletBinding()]
param(
    [string]$Cli = "$PSScriptRoot/../../bin/Release-windows-x86_64/Funke-CLI/funke.exe",
    [ValidateRange(1, 50)][int]$Runs = 1,
    [ValidateSet('Direct3D11', 'Direct3D12')][string]$Backend = 'Direct3D12',
    [switch]$MeasureMinimized,
    [switch]$ProbeScript
)
$ErrorActionPreference = 'Stop'
$Cli = (Resolve-Path $Cli).Path
$work = (New-Item -ItemType Directory -Path "$PSScriptRoot/../../bin-int/lean-$([guid]::NewGuid().ToString('N').Substring(0,8))").FullName
Write-Host "Keeping exports and logs in $work"
if ($MeasureMinimized -and !('FunkeBenchmark.Window' -as [type])) {
    Add-Type -Namespace FunkeBenchmark -Name Window -MemberDefinition @'
[System.Runtime.InteropServices.DllImport("user32.dll")]
public static extern bool ShowWindowAsync(System.IntPtr hwnd, int command);
[System.Runtime.InteropServices.DllImport("user32.dll")]
public static extern bool IsIconic(System.IntPtr hwnd);
'@
}

function Measure-GameLaunch([string]$Binary, [string]$Name, [int]$Run, [bool]$Managed) {
    $log = "$work/$Name-$Run.log"
    $duration = if ($MeasureMinimized) { 5 } else { 2 }
    $process = Start-Process -FilePath $Binary -WorkingDirectory (Split-Path $Binary) -PassThru -WindowStyle Hidden -ArgumentList @(
        '--background', '--sound', "--quit-after=$duration", '--prefs-profile=lean-benchmark'
    ) -RedirectStandardOutput $log -RedirectStandardError "$log.err"
    try {
        $started = $process.StartTime.ToUniversalTime()
        $deadline = [DateTime]::UtcNow.AddSeconds(60)
        do {
            Start-Sleep -Milliseconds 50
            $output = Get-Content -Raw -LiteralPath $log
            if ($output -match 'First gameplay frame submitted \(Unix us\) (\d+)') { break }
            if ($process.HasExited -or [DateTime]::UtcNow -gt $deadline) { throw "No gameplay frame in $log" }
        } while ($true)
        $startup = ([DateTime]::UnixEpoch.AddTicks([long]$Matches[1] * 10) - $started).TotalMilliseconds
        Start-Sleep -Milliseconds 900
        $process.Refresh()
        $private = $process.PrivateMemorySize64
        if ($process.HasExited -or $private -le 0) { throw "Game exited early. See $log" }
        $cpu = $null
        if ($MeasureMinimized) {
            $window = $process.MainWindowHandle
            [void][FunkeBenchmark.Window]::ShowWindowAsync($window, 7)
            Start-Sleep -Milliseconds 400
            if (![FunkeBenchmark.Window]::IsIconic($window)) { throw "Could not minimize $Name" }
            $process.Refresh()
            $before = $process.TotalProcessorTime
            $timer = [Diagnostics.Stopwatch]::StartNew()
            Start-Sleep -Seconds 2
            $process.Refresh()
            $cpu = [math]::Round(100 * ($process.TotalProcessorTime - $before).TotalSeconds / $timer.Elapsed.TotalSeconds, 2)
        }
        if (!$process.WaitForExit(15000)) { throw "Game timed out. See $log" }
        $output = Get-Content -Raw -LiteralPath $log
        if ($process.ExitCode -ne 0 -or !$output.Contains('Loaded scene: SampleScene') -or
            !$output.Contains("backend=$Backend ") -or $output.Contains('Default texture missing:') -or
            $output.Contains('Default texture failed to load:') -or
            !$output.Contains('requesting graceful shutdown') -or $output.Contains('Using bundled .NET runtime:') -ne $Managed -or
            ($Managed -and !$output.Contains('User assembly loaded:')) -or
            ($Managed -and $ProbeScript -and !$output.Contains('LEAN_SCRIPT_OK'))) {
            throw "Gameplay smoke test failed. See $log"
        }
        [pscustomobject]@{ Game=$Name; Run=$Run; FrameMs=[math]::Round($startup,1)
            PrivateMiB=[math]::Round($private / 1MB,2); MinimizedCorePercent=$cpu }
    } finally {
        if (!$process.HasExited) { $process.Kill() }
        $process.Dispose()
    }
}

$results = foreach ($managed in $true, $false) {
    $name = if ($managed) { 'LeanCSharp' } else { 'LeanBare' }
    $project = "$work/$name"
    $export = "$work/$name-export"
    & $Cli create $name --path $work --no-register --no-git --no-compile *> "$work/$name-create.log"
    if ($LASTEXITCODE) { throw "Project creation failed. See $work/$name-create.log" }
    $config = Get-Content -Raw "$project/project.json" | ConvertFrom-Json
    $config.modules = @('Funke.2D')
    if ($managed) { $config.modules += 'Funke.Scripting.CSharp' }
    $config.buildFullscreen = $false
    $config.buildWidth = 1280
    $config.buildHeight = 720
    $config.splashScreen.enabled = $false
    $config | ConvertTo-Json -Depth 64 | Set-Content "$project/project.json"
    $profilePath = "$project/BuildProfiles/Windows.build"
    $profile = Get-Content -Raw $profilePath | ConvertFrom-Json
    $profile.renderBackend = $Backend
    $profile | ConvertTo-Json -Depth 64 | Set-Content $profilePath
    if ($managed -and $ProbeScript) {
        @'
using Funke;
using System.Text.Json;
public class LeanProbe : EntityScript {
    public class Model { public int Score { get; set; } }
    public override void OnStart() {
        var json = JsonSerializer.Serialize(new Model { Score = 42 });
        if (JsonSerializer.Deserialize<Model>(json)?.Score == 42) Log.Info("LEAN_SCRIPT_OK");
    }
}
'@ | Set-Content "$project/Assets/Scripts/LeanProbe.cs"
        $scenePath = "$project/Assets/Scenes/SampleScene.scene"
        $scene = Get-Content -Raw $scenePath | ConvertFrom-Json
        $scene.entities += @{name='Probe'; Scripts=@(@{className='LeanProbe'; enabled=$true})}
        $scene | ConvertTo-Json -Depth 64 | Set-Content $scenePath
    }
    $log = "$work/$name-build.log"
    & $Cli build --project $project --output $export --release --exact-modules --verbose --json *> $log
    if ($LASTEXITCODE) { Get-Content $log -Tail 20 | Out-Host; throw "Export failed. See $log" }
    $status = Get-Content $log | Where-Object { $_ -like '{"succeeded":*' } | ConvertFrom-Json
    $variant = if ($managed) { 'v2-2d-nobolt-notextshaping' } else { 'v2-2d-nocsharp-nobolt-notextshaping' }
    if ($status.runtimeVariant -ne $variant -or !$status.succeeded -or $status.fullRuntimeFallback -or
        (Select-String -Quiet -Path $log -SimpleMatch 'Unused-asset stripping disabled')) {
        throw "Expected $variant with asset pruning. See $log"
    }
    $files = Get-ChildItem -LiteralPath $export -Recurse -File -Force
    $bytes = ($files | Measure-Object Length -Sum).Sum
    $limit = if ($managed) { 30MB } else { 20MB }
    Write-Host "$variant $bytes bytes ($([math]::Round($bytes / 1MB, 2)) MiB)"
    if ($managed) {
        if (!(Select-String -Path $log -SimpleMatch 'Trimmed the .NET runtime for' -Quiet) -or
            !(Test-Path "$export/dotnet/host/fxr")) { throw "Expected a trimmed, bundled runtime. See $log" }
    } elseif ((Test-Path "$export/dotnet") -or (Test-Path "$export/Funke-ScriptCore.dll") -or (Test-Path "$export/nethost.dll")) {
        throw "Managed runtime leaked into $variant"
    }
    if ($bytes -ge $limit) { throw "$variant exceeds its budget of $limit bytes" }
    foreach ($i in 1..$Runs) {
        $row = Measure-GameLaunch $status.executable $name $i $managed
        $row | Add-Member -NotePropertyMembers @{ ExportBytes=$bytes; Backend=$Backend } -PassThru
    }
}
$results | ConvertTo-Json | Set-Content "$work/results.json"
$results | Format-Table
