# Render a Funke.UI C++ sample with the Release engine. See packages/Funke.UI/README.md.
[CmdletBinding(DefaultParameterSetName = "Capture")]
param(
    [Parameter(Position = 0, Mandatory, ParameterSetName = "Capture")]
    [ValidatePattern('^[a-zA-Z][a-zA-Z0-9]*$')]
    [string[]]$Name,
    [Parameter(Mandatory, ParameterSetName = "List")]
    [switch]$List,
    [ValidateSet("Dark", "Light", "EditorDark", "EditorLight", "Liquid")]
    [string]$Theme = "Dark",
    [ValidateRange(1, 3)]
    [int]$Scale = 2,
    [string]$OutputDirectory,
    [switch]$Rebuild
)

$ErrorActionPreference = "Stop"
$root = (Resolve-Path "$PSScriptRoot\..\..").Path
$work = "$root\bin-int\UI-Preview"
$bin = "$root\bin\Release-windows-x86_64"
$exe = "$work\Preview.exe"
$project = "$root\Funke-UIEditor\Funke-UIEditor.vcxproj"
$package = "$root\premake\generated\Pkg.Funke.UI.Native\Pkg.Funke.UI.Native.vcxproj"
$native = "$bin\Pkg.Funke.UI.Native\Pkg.Funke.UI.Native.dll"
New-Item -ItemType Directory -Force -Path $work | Out-Null

function Get-PreviewVS {
    $finder = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
    $vs = & $finder -latest -products '*' -version '[17.0,18.0)' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
    if (!$vs) { throw "Install the Visual Studio 2022 C++ tools." }
    return $vs
}

if (!(Test-Path $project) -or !(Test-Path $package)) {
    throw "Generate the Windows VS2022 workspace with the native Funke.UI package first."
}

# Check the actual package output, since the editor may still have an older deployed copy.
$headers = @(Get-ChildItem "$root\packages\Funke.UI\include" -File -Recurse)
$inputs = $headers + @(Get-ChildItem "$root\packages\Funke.UI\src" -File -Recurse) + @(Get-Item $package)
if (!(Test-Path $native) -or ($inputs.LastWriteTimeUtc -gt (Get-Item $native).LastWriteTimeUtc)) {
    $msbuild = "$(Get-PreviewVS)\MSBuild\Current\Bin\MSBuild.exe"
    & $msbuild $package /nologo /m:1 /nr:false /p:Configuration=Release /p:Platform=x64 *> "$work\package.log"
    if ($LASTEXITCODE) { throw "Funke.UI build failed. See $work\package.log" }
}

# Use the editor's generated defines and include paths to match the engine ABI without building the editor.
$sources = $headers + @(Get-ChildItem "$PSScriptRoot\ui-preview" -File) + @(Get-Item $project, $PSCommandPath,
    "$bin\Funke-Engine\Funke-Engine.lib", "$bin\Pkg.Funke.UI.Native\Pkg.Funke.UI.Native.lib")
if ($Rebuild -or !(Test-Path $exe) -or ($sources.LastWriteTimeUtc -gt (Get-Item $exe).LastWriteTimeUtc)) {
    $xml = [xml](Get-Content $project -Raw)
    $cpp = ($xml.Project.ItemDefinitionGroup | Where-Object { $_.Condition -match 'Release\|x64' } | Select-Object -First 1).ClCompile
    $flags = @('/nologo /std:c++20 /utf-8 /EHsc /MD /Zc:preprocessor /O1 /Fo../bin-int/UI-Preview/ /Fe../bin-int/UI-Preview/Preview.exe')
    $flags += $cpp.PreprocessorDefinitions.Split(';') | Where-Object { $_ -notmatch '^%|^FNK_WINDOWED_APP' } | ForEach-Object { "/D$_" }
    $flags += $cpp.AdditionalIncludeDirectories.Split(';') | Where-Object { $_ -notmatch '^%' } | ForEach-Object { '/I"' + $_ + '"' }
    $flags += '../scripts/dev/ui-preview/Preview.cpp /link shell32.lib user32.lib'
    $flags += '../bin/Release-windows-x86_64/Funke-Engine/Funke-Engine.lib'
    $flags += '../bin/Release-windows-x86_64/Pkg.Funke.UI.Native/Pkg.Funke.UI.Native.lib'
    if ($flags -contains '/DTRACY_IMPORTS') { $flags += '../bin/Release-windows-x86_64/Tracy/Tracy.lib' }
    $flags | Set-Content -Encoding ascii "$work\cl.rsp"
    $setup = "$(Get-PreviewVS)\VC\Auxiliary\Build\vcvars64.bat"
    Push-Location "$root\Funke-UIEditor"
    try {
        & cmd.exe /d /c "call ""$setup"" >nul && cl.exe @../bin-int/UI-Preview/cl.rsp" *> "$work\compile.log"
        if ($LASTEXITCODE) { throw "Preview build failed. See $work\compile.log" }
    } finally { Pop-Location }
}

$previousPath = $env:PATH
try {
    $env:PATH = "$bin\Pkg.Funke.UI.Native;$bin\Funke-Engine;$bin\Tracy;$root\External\SDL-build\windows-x64\install\bin;$previousPath"
    $samples = & $exe --list
    if ($LASTEXITCODE) { throw "Could not load preview executable ($LASTEXITCODE)." }
    if ($List) { return $samples }
    foreach ($item in $Name) {
        if ($item -notin $samples) { throw "Unknown preview '$item'. Use -List to see available names." }
    }
    if (!$OutputDirectory) { $OutputDirectory = "$work\captures" }
    $folder = New-Item -ItemType Directory -Force -Path $OutputDirectory
    & robocopy "$root\Funke-Runtime\FunkeAssets" "$work\FunkeAssets" /E /R:1 /W:1 /NFL /NDL /NJH /NJS | Out-Null
    if ($LASTEXITCODE -ge 8) { throw "Failed to stage FunkeAssets for preview." }
    foreach ($item in $Name) {
        $file = "$item-$Theme-$($Scale)x.png"
        $temp = [guid]::NewGuid().ToString('N') + '.png'
        $argsForPreview = @($item, $Theme, $Scale, $temp, '--background', '--prefs-profile=UIPreview', '--fixed-step=60', '--quit-at=5s')
        $launch = @{
            FilePath = $exe
            WorkingDirectory = $work
            ArgumentList = $argsForPreview
            RedirectStandardOutput = "$work\$item.log"
            RedirectStandardError = "$work\$item.err"
        }
        $process = Start-Process @launch -WindowStyle Hidden -PassThru
        if (!$process.WaitForExit(30000)) {
            $process.Kill()
            throw "Timed out. See $work\$item.log"
        }
        if ($process.ExitCode -or !(Test-Path -LiteralPath "$work\$temp")) {
            throw "Preview failed ($($process.ExitCode)). $(Get-Content "$work\$item.err" -Raw) See $work\$item.log"
        }
        $target = Join-Path $folder.FullName $file
        Move-Item -LiteralPath "$work\$temp" -Destination $target -Force
        Write-Output $target
    }
} finally { $env:PATH = $previousPath }
