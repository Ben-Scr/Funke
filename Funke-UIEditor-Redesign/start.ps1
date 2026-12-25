# Opens the redesigned editor copy with its own preferences and window layout, so the real editor's stay untouched.
# start.ps1 [-Project <dir>] [-Theme dark|light|liquid]   (default project: a throwaway copy of Nightfall)
param([string]$Project = "$PSScriptRoot\..\bin-int\_agent\EditorRedesign\Project", [string]$Theme = "", [string[]]$More = @())
$ErrorActionPreference = "Stop"
$exe = (Resolve-Path "$PSScriptRoot\..\bin\Release-windows-x86_64\Funke-Editor-Redesign\Funke-Editor.exe").Path
$prefs = "$PSScriptRoot\..\bin-int\_agent\EditorRedesign\preferences"
New-Item -ItemType Directory -Force $prefs | Out-Null
$old = $env:FUNKE_UIEDITOR_PREFERENCES, $env:FUNKE_EDITOR_THEME
$env:FUNKE_UIEDITOR_PREFERENCES = Join-Path (Resolve-Path $prefs).Path "EditorPreferences.json"
$env:FUNKE_EDITOR_THEME = $Theme
try { Start-Process $exe -WorkingDirectory (Split-Path $exe) -ArgumentList (@("--project=`"$((Resolve-Path $Project).Path)`"") + $More) -PassThru | ForEach-Object { "Started the redesigned editor (pid $($_.Id))" } }
finally { $env:FUNKE_UIEDITOR_PREFERENCES, $env:FUNKE_EDITOR_THEME = $old }
