[CmdletBinding()]
param(
    [Parameter(Mandatory = $true)]
    [string]$ArchivePath,

    [Parameter(Mandatory = $true)]
    [string]$ChecksumPath,

    [string]$SignaturePath,

    [string]$ExpectedSignerThumbprint,

    # Simple name (CN) of the release signer, checked in addition to the certificate chain.
    [string]$ExpectedPublisher,

    [switch]$RequireSignature
)

$ErrorActionPreference = "Stop"
# Any trusted signer is not enough: a test artifact signed by a locally trusted certificate must not pass.
if ($RequireSignature -and -not $ExpectedPublisher -and -not $ExpectedSignerThumbprint) {
    throw "Release signing is blocked: -RequireSignature needs -ExpectedPublisher or -ExpectedSignerThumbprint to pin the release signer."
}
$archive = (Resolve-Path -LiteralPath $ArchivePath).Path
$checksum = (Resolve-Path -LiteralPath $ChecksumPath).Path

$line = [System.IO.File]::ReadAllText($checksum).Trim()
$match = [regex]::Match($line, '^([0-9a-fA-F]{64})  ([^\\/]+)$')
if (-not $match.Success) {
    throw "Checksum file must contain one SHA-256 line using two-space filename syntax."
}
if ($match.Groups[2].Value -cne [System.IO.Path]::GetFileName($archive)) {
    throw "Checksum filename does not match the release archive."
}

$expectedHash = $match.Groups[1].Value.ToLowerInvariant()
$actualHash = (Get-FileHash -LiteralPath $archive -Algorithm SHA256).Hash.ToLowerInvariant()
if ($actualHash -cne $expectedHash) {
    throw "Release archive SHA-256 mismatch."
}

function Assert-ExpectedSigner {
    param([System.Security.Cryptography.X509Certificates.X509Certificate2]$Certificate, [string]$Kind)

    if ($ExpectedSignerThumbprint) {
        $expectedThumbprint = $ExpectedSignerThumbprint.Replace(" ", "").ToUpperInvariant()
        if ($Certificate.Thumbprint.ToUpperInvariant() -cne $expectedThumbprint) {
            throw "$Kind signer thumbprint does not match the expected release signer."
        }
    }
    if ($ExpectedPublisher) {
        $publisher = $Certificate.GetNameInfo([System.Security.Cryptography.X509Certificates.X509NameType]::SimpleName, $false)
        if ($publisher -cne $ExpectedPublisher) {
            throw "$Kind signer '$publisher' is not the expected publisher '$ExpectedPublisher'."
        }
    }
}

$signatureSummary = @()
$authenticodeSatisfiesRequirement = $false
# Windows installers carry Authenticode; a public release needs a trusted chain and a timestamp.
$extension = [System.IO.Path]::GetExtension($archive).ToLowerInvariant()
if ($extension -in @(".exe", ".msi", ".dll")) {
    $authenticode = Get-AuthenticodeSignature -LiteralPath $archive
    $status = [string]$authenticode.Status
    if ($status -eq "HashMismatch") {
        throw "Authenticode signature does not match the file: the release artifact was modified after signing."
    }
    if ($status -eq "NotSigned") {
        if ($RequireSignature) { throw "Authenticode signature is required but the release artifact is unsigned." }
    }
    else {
        if (-not $authenticode.SignerCertificate) { throw "Authenticode signature has no signer certificate ($status)." }
        Assert-ExpectedSigner $authenticode.SignerCertificate "Authenticode"
        if ($status -ne "Valid") {
            if ($RequireSignature) {
                throw "Authenticode signature is not trusted for a public release ($status): $($authenticode.StatusMessage)"
            }
            Write-Warning "[VerifyRelease] Authenticode signature is not trusted ($status); acceptable only for a test artifact."
            $signatureSummary += "untrusted Authenticode ($status)"
        }
        else {
            if (-not $authenticode.TimeStamperCertificate) {
                if ($RequireSignature) { throw "Authenticode signature has no trusted timestamp." }
                Write-Warning "[VerifyRelease] Authenticode signature has no timestamp."
            }
            $signatureSummary += "Authenticode by $($authenticode.SignerCertificate.Subject)" +
                $(if ($authenticode.TimeStamperCertificate) { ", timestamped" } else { "" })
        }
    }
    if ($RequireSignature -and $status -eq "Valid") {
        # A valid Authenticode signature satisfies the requirement without a detached checksum signature.
        $authenticodeSatisfiesRequirement = $true
    }
}

if (-not $SignaturePath) {
    $SignaturePath = "$checksum.p7s"
}
if (Test-Path -LiteralPath $SignaturePath -PathType Leaf) {
    # PowerShell 7 ships SignedCms in its own assembly; Windows PowerShell 5.1 in System.Security.
    try { Add-Type -AssemblyName System.Security.Cryptography.Pkcs -ErrorAction Stop }
    catch { Add-Type -AssemblyName System.Security }
    $content = [System.Security.Cryptography.Pkcs.ContentInfo]::new(
        [System.IO.File]::ReadAllBytes($checksum)
    )
    $signedCms = [System.Security.Cryptography.Pkcs.SignedCms]::new($content, $true)
    $signedCms.Decode([System.IO.File]::ReadAllBytes($SignaturePath))
    $verifySignatureOnly = -not $RequireSignature -or [bool]$ExpectedSignerThumbprint
    $signedCms.CheckSignature($verifySignatureOnly)
    if ($signedCms.SignerInfos.Count -ne 1 -or -not $signedCms.SignerInfos[0].Certificate) {
        throw "Checksum signature must contain exactly one signing certificate."
    }
    Assert-ExpectedSigner $signedCms.SignerInfos[0].Certificate "Checksum"
    $signatureSummary += "checksum signature by $($signedCms.SignerInfos[0].Certificate.Subject)"
}
elseif ($RequireSignature -and -not $authenticodeSatisfiesRequirement) {
    throw "Detached checksum signature is required but missing: $SignaturePath"
}

$signatureText = if ($signatureSummary.Count) { $signatureSummary -join "; " } else { "UNSIGNED test artifact (checksum only)" }
Write-Host "[VerifyRelease] OK: $([System.IO.Path]::GetFileName($archive)) ($actualHash); signature: $signatureText"
