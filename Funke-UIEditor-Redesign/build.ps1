# Builds only the redesign copy: bin\Release-windows-x86_64\Funke-Editor-Redesign\Funke-Editor.exe.
# Never builds or writes the real editor, the engine or packages\Funke.UI (BuildProjectReferences=false).
param([switch]$Regen)
$ErrorActionPreference = "Stop"
$here = $PSScriptRoot
$logs = Join-Path $here "..\bin-int\_agent\EditorRedesign\build"
New-Item -ItemType Directory -Force $logs | Out-Null
if ($Regen -or -not (Select-String -Path "$here\Funke-Editor.vcxproj" -Pattern "Funke-Editor-Redesign" -Quiet)) {
    python "$here\setup_projects.py"; if ($LASTEXITCODE) { throw "setup_projects.py failed" }
}
$msbuild = "C:\Program Files\Microsoft Visual Studio\2022\Community\MSBuild\Current\Bin\MSBuild.exe"
$env:CL_MPCount = "7"   # two compiles share the machine with other sessions
function Start-Build([string]$project, [string]$target, [string]$log) {
    $arguments = "`"$project`" /t:$target /p:Configuration=Release /p:Platform=x64 /p:BuildProjectReferences=false /nologo /v:m /nr:false /m:1"
    $p = Start-Process $msbuild -ArgumentList $arguments -PassThru -WindowStyle Hidden -RedirectStandardOutput $log
    $null = $p.Handle   # keeps ExitCode readable after exit
    return $p
}
function Assert-Build($p, [string]$log) {
    $p.WaitForExit()
    if ($p.ExitCode) {
        Get-Content $log | Select-String 'error' | Select-Object -Unique -First 15 | ForEach-Object { $_.Line.Trim() }
        throw "build failed, see $log"
    }
}
$clock = [Diagnostics.Stopwatch]::StartNew()
$package = Start-Build "$here\Funke.UI\Pkg.Funke.UI.Native.vcxproj" "Build" "$logs\package.log"
$compile = Start-Build "$here\Funke-Editor.vcxproj" "ClCompile" "$logs\compile.log"
Assert-Build $package "$logs\package.log"
Assert-Build $compile "$logs\compile.log"
$link = Start-Build "$here\Funke-Editor.vcxproj" "Build" "$logs\link.log"
Assert-Build $link "$logs\link.log"
"built in {0:n0} s" -f $clock.Elapsed.TotalSeconds
