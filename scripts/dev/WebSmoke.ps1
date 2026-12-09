<#
.SYNOPSIS
    QAL-018: exports Tests/WebSmoke for Web and runs it in a real browser, plus the negative cases.

.DESCRIPTION
    Builds three real Web exports with `funke build --platform Web --development`:
      ok           C# marker script, a magenta marker sprite and shaped bidi text
      exception    the same game plus a script that throws on frame 30
      no-runtime   a project whose C# project the builder can't find, so the player has no script runtime
      loading      the game plus a script that loads scenes and a texture through the asynchronous APIs
    and runs scripts/ci/platform_export_smoke.py on them in headless Chrome or Edge:
      pass, wrong-pixel, missing-marker, broken-artifact (game assembly deleted), no-webgpu,
      script-exception, no-script-runtime, async-loading (must pass: asynchronous loading without threads).
    Every case must end as expected (pass exits 0, every negative exits 1). The summary JSON records the artifact
    hash, browser version and the WebGPU adapter the engine reported; a hardware adapter there is a hardware run,
    "swiftshader" or a missing vendor is not.

    Needs the Web platform (Emscripten via vendor/emsdk), Node, Python with Pillow, and playwright-core:
        npm install --prefix bin-int\_agent\tools\playwright playwright-core

.EXAMPLE
    scripts\dev\WebSmoke.ps1
    scripts\dev\WebSmoke.ps1 -Browser msedge -WorkDir C:\Temp\websmoke
#>
param(
    [string] $WorkDir = "",
    [ValidateSet('chrome', 'msedge')] [string] $Browser = 'chrome',
    [string] $Playwright = "",
    [string] $Funke = "",
    [string] $PlatformCache = ""
)
$ErrorActionPreference = 'Stop'
$repo = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
if (-not $WorkDir) { $WorkDir = Join-Path $repo "bin-int\_agent\websmoke-$(Get-Date -Format 'yyyyMMdd-HHmmss')" }
if (-not $Playwright) { $Playwright = Join-Path $repo 'bin-int\_agent\tools\playwright' }
if (-not $Funke) { $Funke = Join-Path $repo 'bin\Release-windows-x86_64\Funke-CLI\funke.exe' }
if (Test-Path $WorkDir) { throw "WorkDir must not exist yet: $WorkDir" }
if (-not (Test-Path (Join-Path $Playwright 'node_modules\playwright-core'))) {
    throw "playwright-core not found in $Playwright. Install it: npm install --prefix `"$Playwright`" playwright-core"
}
if (-not (Test-Path $Funke)) { throw "funke.exe not found: $Funke (scripts\dev\Build.ps1 CLI)" }
if ($PlatformCache) { $env:FUNKE_PLATFORM_CACHE = $PlatformCache }
New-Item -ItemType Directory $WorkDir | Out-Null
$utf8 = New-Object System.Text.UTF8Encoding($false)

function Invoke-Funke([string[]] $Arguments) {
    $ErrorActionPreference = 'Continue'   # funke reports progress on stderr
    $output = & $Funke @Arguments 2>&1 | ForEach-Object { "$_" } | Where-Object { $_ -notmatch '^\[Memory\]' }
    if ($LASTEXITCODE -ne 0) { $output | Select-Object -Last 20 | Write-Host; throw "funke $($Arguments[0]) failed ($LASTEXITCODE)" }
}

function New-SmokeProject([string] $Variant) {
    $parent = Join-Path $WorkDir "projects\$Variant"
    New-Item -ItemType Directory $parent | Out-Null
    Invoke-Funke @('create', 'WebSmoke', '--path', $parent, '--no-git', '--no-register', '--no-compile')
    $project = Join-Path $parent 'WebSmoke'
    Copy-Item (Join-Path $repo 'Tests\WebSmoke\Assets\*') (Join-Path $project 'Assets') -Recurse -Force
    $fonts = New-Item -ItemType Directory -Force (Join-Path $project 'Assets\Fonts')
    Copy-Item (Join-Path $repo 'Funke-Runtime\FunkeAssets\Fonts\Rubik-Variable.ttf') (Join-Path $fonts 'Rubik.ttf')
    [System.IO.File]::WriteAllText((Join-Path $fonts 'Rubik.ttf.meta'),
        '{ "AssetGUID": "7500000000000000301", "uuid": "7500000000000000301", "kind": "Font" }', $utf8)
    [System.IO.File]::WriteAllText((Join-Path $project 'BuildProfiles\Web.build'), "{`n  `"name`": `"Web`",`n  `"platform`": `"Web`"`n}`n", $utf8)
    if ($Variant -eq 'exception') {
        Copy-Item (Join-Path $repo 'Tests\WebSmoke\Variants\ScriptException\Thrower.cs') (Join-Path $project 'Assets\Scripts')
        $scene = Join-Path $project 'Assets\Scenes\SampleScene.scene'
        $text = [System.IO.File]::ReadAllText($scene).Replace('{ "className": "WebProbe", "type": "Managed" } ]',
            '{ "className": "WebProbe", "type": "Managed" }, { "className": "Thrower", "type": "Managed" } ]')
        [System.IO.File]::WriteAllText($scene, $text, $utf8)
    }
    if ($Variant -eq 'loading') {
        # EDT-024: asynchronous loading without threads. A 300-entity scene, a second scene and a texture to load.
        Copy-Item (Join-Path $repo 'Tests\WebSmoke\Variants\AsyncLoading\LoadProbe.cs') (Join-Path $project 'Assets\Scripts')
        $scene = Join-Path $project 'Assets\Scenes\SampleScene.scene'
        $text = [System.IO.File]::ReadAllText($scene).Replace('{ "className": "WebProbe", "type": "Managed" } ]',
            '{ "className": "WebProbe", "type": "Managed" }, { "className": "LoadProbe", "type": "Managed" } ]')
        [System.IO.File]::WriteAllText($scene, $text, $utf8)
        $textures = New-Item -ItemType Directory -Force (Join-Path $project 'Assets\Textures')
        Copy-Item (Join-Path $repo 'Funke-Runtime\FunkeAssets\Textures\icon_256.png') (Join-Path $textures 'Probe.png')
        [System.IO.File]::WriteAllText((Join-Path $textures 'Probe.png.meta'), '{ "AssetGUID": "7500000000000000401", "uuid": "7500000000000000401", "kind": "Texture" }', $utf8)
        $guid = 7500000000000000410
        foreach ($extra in @(@('Big', 300), @('Other', 3))) {
            $entities = for ($i = 0; $i -lt $extra[1]; $i++) {
                "    { ""name"": ""$($extra[0])_$i"", ""Transform2D"": { ""posX"": $(($i % 20) - 10), ""posY"": 30, ""rotation"": 0, ""scaleX"": 0.2, ""scaleY"": 0.2 }, ""SpriteRenderer"": { ""textureAsset"": ""7500000000000000401"", ""sortOrder"": 0, ""sortLayer"": 0, ""r"": 1, ""g"": 1, ""b"": 1, ""a"": 1 } }"
            }
            $path = Join-Path $project "Assets\Scenes\$($extra[0]).scene"
            [System.IO.File]::WriteAllText($path, "{`n  ""version"": 1,`n  ""name"": ""$($extra[0])"",`n  ""systems"": [],`n  ""entities"": [`n" + ($entities -join ",`n") + "`n  ]`n}`n", $utf8)
            [System.IO.File]::WriteAllText($path + '.meta', "{ ""AssetGUID"": ""$guid"", ""uuid"": ""$guid"", ""kind"": ""Scene"" }", $utf8)
            $guid++
        }
        $file = Join-Path $project 'project.json'
        $json = Get-Content $file -Raw | ConvertFrom-Json
        $json.buildScenes = @('SampleScene', 'Big', 'Other')
        [System.IO.File]::WriteAllText($file, ($json | ConvertTo-Json -Depth 20), $utf8)
    }
    if ($Variant -eq 'no-runtime') {
        # The builder looks for <name>.csproj: renamed, it finds none and links no script runtime.
        $file = Join-Path $project 'project.json'
        [System.IO.File]::WriteAllText($file, [System.IO.File]::ReadAllText($file).Replace('"name": "WebSmoke"', '"name": "WebSmokeNoRuntime"'), $utf8)
    }
    $output = Join-Path $WorkDir "exports\$Variant"
    Write-Host "Exporting $Variant ..."
    Invoke-Funke @('build', '--project', $project, '--platform', 'Web', '--development', '--output', $output)
    (Get-ChildItem $output -Recurse -Filter index.html | Select-Object -First 1).FullName
}

$entries = @{}
foreach ($variant in 'ok', 'exception', 'no-runtime', 'loading') { $entries[$variant] = New-SmokeProject $variant }
$broken = Join-Path $WorkDir 'exports\broken-artifact'
Copy-Item (Split-Path $entries['ok']) $broken -Recurse
Get-ChildItem (Join-Path $broken '_framework') -Filter 'WebSmoke*.wasm' | Remove-Item
$entries['broken'] = Join-Path $broken 'index.html'

$env:NODE_PATH = Join-Path $Playwright 'node_modules'
$marker = @('--expect-log', 'WEBSMOKE ready frames=60 texts=3')
$pixels = @('--expect-pixel', '0.16,0.85,255,0,255', '--expect-pixel', '0.5,0.05,27,27,27')
$browserArgs = @('--browser-channel', $Browser)
$cases = [ordered]@{
    'pass'              = @(0, $marker + $pixels + @('web', '--entry', $entries['ok']) + $browserArgs)
    'wrong-pixel'       = @(1, $marker + @('--expect-pixel', '0.16,0.85,0,255,0', 'web', '--entry', $entries['ok']) + $browserArgs)
    'missing-marker'    = @(1, @('--timeout', '25', '--expect-log', 'WEBSMOKE never') + $pixels + @('web', '--entry', $entries['ok']) + $browserArgs)
    'broken-artifact'   = @(1, @('--timeout', '40') + $marker + $pixels + @('web', '--entry', $entries['broken']) + $browserArgs)
    'no-webgpu'         = @(1, @('--timeout', '25') + $marker + $pixels + @('web', '--entry', $entries['ok']) + $browserArgs +
                              @('--browser-arg=--disable-features=WebGPU,Vulkan', '--browser-arg=--disable-gpu'))
    'script-exception'  = @(1, @('--timeout', '40') + $marker + $pixels + @('web', '--entry', $entries['exception']) + $browserArgs)
    'no-script-runtime' = @(1, @('--timeout', '40') + $marker + $pixels + @('web', '--entry', $entries['no-runtime']) + $browserArgs)
    # EDT-024: scene, texture, missing scene, cancel and preload through the async APIs, without threads.
    'async-loading'     = @(0, @('--timeout', '90', '--expect-log', 'WEBLOAD ok', '--allow-error', "no scene file resolves for 'NoSuchScene'") + $marker + $pixels + @('web', '--entry', $entries['loading']) + $browserArgs)
}
$results = foreach ($name in $cases.Keys) {
    $expected, $arguments = $cases[$name]
    $out = Join-Path $WorkDir "runs\$name"
    $ErrorActionPreference = 'Continue'
    $text = (& python (Join-Path $repo 'scripts\ci\platform_export_smoke.py') --output $out @arguments 2>&1 | ForEach-Object { "$_" }) -join ' '
    $code = $LASTEXITCODE
    $ErrorActionPreference = 'Stop'
    $result = Get-Content (Join-Path $out 'result.json') -Raw | ConvertFrom-Json
    $adapter = Select-String -Path (Join-Path $out 'game.log') -Pattern 'WebGPU initialized .*' -ErrorAction SilentlyContinue | Select-Object -First 1
    [ordered]@{
        case = $name; expectedExit = $expected; exit = $code; asExpected = ($code -eq $expected)
        error = $result.error; artifactSha256 = $result.artifact.sha256
        browser = $result.runtime.browser; adapter = if ($adapter) { $adapter.Matches[0].Value } else { $null }
    }
    $mark = if ($code -eq $expected) { 'ok  ' } else { 'FAIL' }
    Write-Host ("{0} {1,-18} exit {2}  {3}" -f $mark, $name, $code, ($(if ($result.error) { $result.error } else { 'passed' }) -replace '\s+', ' ').Substring(0, [Math]::Min(140, ($(if ($result.error) { $result.error } else { 'passed' }) -replace '\s+', ' ').Length)))
}
$summary = [ordered]@{
    date = (Get-Date -Format 'yyyy-MM-dd'); task = 'QAL-018'; browserChannel = $Browser
    sourceCommit = (git -C $repo rev-parse HEAD); workingTreeDirty = [bool](git -C $repo status --porcelain)
    cases = $results; passed = -not ($results | Where-Object { -not $_.asExpected })
}
$json = $summary | ConvertTo-Json -Depth 5
[System.IO.File]::WriteAllText((Join-Path $WorkDir 'summary.json'), $json + "`n", $utf8)
Write-Host "Summary: $(Join-Path $WorkDir 'summary.json')"
if (-not $summary.passed) { exit 1 }
