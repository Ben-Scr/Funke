# Puts Microsoft's current software renderer (WARP) next to a program under test. The one in Windows Server 2022
# (10.0.20348) loses the D3D12 device while the editor draws the thumbnail of a 3D model. Test machines only.
param([Parameter(Mandatory)][string]$Destination)
$ErrorActionPreference = 'Stop'

$version = '1.0.23'
$sha256 = '700769C2BEEEA43561F0A0E4337532FBD712BE37DB8A005AB72F17823F34F3F5'
$temp = Join-Path ([IO.Path]::GetTempPath()) "funke-warp-$([guid]::NewGuid().ToString('N'))"
New-Item -ItemType Directory $temp | Out-Null
try {
    $package = Join-Path $temp 'warp.zip'
    Invoke-WebRequest "https://api.nuget.org/v3-flatcontainer/microsoft.direct3d.warp/$version/microsoft.direct3d.warp.$version.nupkg" -OutFile $package -UseBasicParsing -MaximumRetryCount 3 -RetryIntervalSec 5
    $actual = (Get-FileHash -LiteralPath $package -Algorithm SHA256).Hash
    if ($actual -ne $sha256) { throw "Unexpected hash of Microsoft.Direct3D.WARP ${version}: $actual" }
    Expand-Archive -LiteralPath $package -DestinationPath "$temp/package"
    $library = @(Get-ChildItem -LiteralPath "$temp/package" -Recurse -Filter d3d10warp.dll | Where-Object { $_.Directory.Name -eq 'x64' })
    if ($library.Count -ne 1) { throw "Expected one x64 d3d10warp.dll, found $($library.Count)" }
    Copy-Item -LiteralPath $library[0].FullName -Destination $Destination
    Write-Host "Installed WARP $($library[0].VersionInfo.FileVersion) into $Destination"
}
finally { Remove-Item -LiteralPath $temp -Recurse -Force }
