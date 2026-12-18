<#
.SYNOPSIS
Signs FloatingBall.exe with an Authenticode code-signing certificate.

.DESCRIPTION
Locates signtool.exe from the Windows SDK, finds a code-signing certificate in
Cert:\CurrentUser\My, signs the executable with a SHA-256 timestamp, and checks
the resulting signature with Get-AuthenticodeSignature.

Use -CreateTestCert to create/reuse a local self-signed certificate for testing.
A self-signed signature works on this machine but is not trusted by Windows or
SmartScreen until the certificate is trusted on the target machine.

.PARAMETER ExePath
Path to FloatingBall.exe. Defaults to build\Release\FloatingBall.exe, then
falls back to build\Debug\FloatingBall.exe.

.PARAMETER Thumbprint
Thumbprint of the certificate to use. If omitted, the script uses the single
code-signing certificate in Cert:\CurrentUser\My, or the test certificate
selected by -CreateTestCert.

.PARAMETER CreateTestCert
Create a self-signed code-signing test certificate in Cert:\CurrentUser\My if
one for -CertSubject does not already exist, and use it for signing.

.PARAMETER CertSubject
Subject used to find or create the test certificate.

.PARAMETER TimestampUrl
RFC 3161 timestamp server URL.

.PARAMETER SkipTimestamp
Sign without a timestamp. Not recommended for release builds.

.EXAMPLE
.\sign.ps1 -CreateTestCert -ExePath .\build\Debug\FloatingBall.exe

.EXAMPLE
.\sign.ps1 -Thumbprint 0123456789ABCDEF... -ExePath .\build\Release\FloatingBall.exe
#>
[CmdletBinding()]
param(
    [Parameter(Position = 0)]
    [string]$ExePath,

    [string]$Thumbprint,

    [switch]$CreateTestCert,

    [string]$CertSubject = "CN=DesktopFloatingBall Dev",

    [string]$TimestampUrl = "http://timestamp.digicert.com",

    [switch]$SkipTimestamp
)

Set-StrictMode -Version Latest
$ErrorActionPreference = "Stop"

$repoRoot = $PSScriptRoot
if (-not $repoRoot) {
    $repoRoot = Split-Path -Parent $MyInvocation.MyCommand.Path
}

function Find-SignTool {
    $command = Get-Command signtool.exe -ErrorAction SilentlyContinue
    if ($command) {
        return $command.Source
    }

    $roots = @()
    if (${env:ProgramFiles(x86)}) {
        $roots += Join-Path ${env:ProgramFiles(x86)} "Windows Kits\10\bin"
    }
    if ($env:ProgramFiles) {
        $roots += Join-Path $env:ProgramFiles "Windows Kits\10\bin"
    }

    $candidates = @()
    foreach ($root in $roots) {
        if (-not (Test-Path -LiteralPath $root)) {
            continue
        }
        $candidates += Get-ChildItem -LiteralPath $root -Filter signtool.exe -Recurse -ErrorAction SilentlyContinue |
            Where-Object { $_.FullName -match '\\x64\\signtool\.exe$' }
    }

    if (-not $candidates) {
        throw "signtool.exe was not found. Install the Windows SDK or add signtool.exe to PATH."
    }

    $best = $candidates |
        Sort-Object -Property @{ Expression = {
            try { [version]$_.Directory.Parent.Name } catch { [version]"0.0" }
        } } -Descending |
        Select-Object -First 1

    return $best.FullName
}

function Get-CodeSigningCertificate {
    param([string]$SelectedThumbprint)

    if ($SelectedThumbprint) {
        $normalized = $SelectedThumbprint.Replace(" ", "").ToUpperInvariant()
        $item = Get-Item -LiteralPath "Cert:\CurrentUser\My\$normalized" -ErrorAction SilentlyContinue
        if (-not $item) {
            throw "Certificate $normalized was not found in Cert:\CurrentUser\My."
        }
        if (-not $item.HasPrivateKey) {
            throw "Certificate $normalized has no private key in Cert:\CurrentUser\My."
        }
        return $item
    }

    $certs = @(Get-ChildItem Cert:\CurrentUser\My -ErrorAction SilentlyContinue |
        Where-Object {
            $_.HasPrivateKey -and
            ($_.EnhancedKeyUsageList.ObjectId -contains '1.3.6.1.5.5.7.3.3')
        })

    if ($certs.Count -eq 1) {
        return $certs[0]
    }
    if ($certs.Count -gt 1) {
        $list = ($certs | ForEach-Object { "  $($_.Thumbprint)  $($_.Subject)" }) -join "`n"
        throw "Multiple code-signing certificates found. Pass -Thumbprint:`n$list"
    }
    return $null
}

function Ensure-TestCertificate {
    param([string]$Subject)

    $existing = @(Get-ChildItem Cert:\CurrentUser\My -ErrorAction SilentlyContinue |
        Where-Object {
            $_.Subject -eq $Subject -and
            $_.HasPrivateKey -and
            $_.NotAfter -gt (Get-Date) -and
            ($_.EnhancedKeyUsageList.ObjectId -contains '1.3.6.1.5.5.7.3.3')
        } |
        Sort-Object NotAfter -Descending)

    if ($existing.Count -gt 0) {
        Write-Host "Reusing test certificate: $($existing[0].Thumbprint)" -ForegroundColor Cyan
        return $existing[0]
    }

    Write-Host "Creating self-signed test certificate '$Subject'..." -ForegroundColor Cyan

    # Build the certificate with .NET instead of New-SelfSignedCertificate:
    # the cmdlet's default CSP can fail on some PowerShell 7 installs with
    # NTE_PROV_TYPE_NOT_DEF.
    $rsa = [System.Security.Cryptography.RSA]::Create(3072)
    try {
        $dn = [System.Security.Cryptography.X509Certificates.X500DistinguishedName]::new($Subject)
        $request = [System.Security.Cryptography.X509Certificates.CertificateRequest]::new(
            $dn, $rsa,
            [System.Security.Cryptography.HashAlgorithmName]::SHA256,
            [System.Security.Cryptography.RSASignaturePadding]::Pkcs1)

        $oids = [System.Security.Cryptography.OidCollection]::new()
        [void]$oids.Add([System.Security.Cryptography.Oid]::new("1.3.6.1.5.5.7.3.3", "Code Signing"))
        $request.CertificateExtensions.Add(
            [System.Security.Cryptography.X509Certificates.X509EnhancedKeyUsageExtension]::new($oids, $false))
        $request.CertificateExtensions.Add(
            [System.Security.Cryptography.X509Certificates.X509KeyUsageExtension]::new(
                [System.Security.Cryptography.X509Certificates.X509KeyUsageFlags]::DigitalSignature, $true))
        $request.CertificateExtensions.Add(
            [System.Security.Cryptography.X509Certificates.X509BasicConstraintsExtension]::new(
                $false, $false, 0, $true))

        $cert = $request.CreateSelfSigned(
            [DateTimeOffset]::UtcNow.AddDays(-1),
            [DateTimeOffset]::UtcNow.AddYears(2))
        $pfx = $cert.Export([System.Security.Cryptography.X509Certificates.X509ContentType]::Pfx, "temp")
    } finally {
        $rsa.Dispose()
    }

    $flags = [System.Security.Cryptography.X509Certificates.X509KeyStorageFlags]::UserKeySet -bor
             [System.Security.Cryptography.X509Certificates.X509KeyStorageFlags]::PersistKeySet -bor
             [System.Security.Cryptography.X509Certificates.X509KeyStorageFlags]::Exportable
    $persisted = [System.Security.Cryptography.X509Certificates.X509Certificate2]::new($pfx, "temp", $flags)

    $store = [System.Security.Cryptography.X509Certificates.X509Store]::new("My", "CurrentUser")
    try {
        $store.Open([System.Security.Cryptography.X509Certificates.OpenFlags]::ReadWrite)
        $store.Add($persisted)
    } finally {
        $store.Close()
    }

    return Get-Item -LiteralPath "Cert:\CurrentUser\My\$($persisted.Thumbprint)"
}

# Resolve the executable path.
if (-not $ExePath) {
    $releaseCandidate = Join-Path $repoRoot "build\Release\FloatingBall.exe"
    $debugCandidate = Join-Path $repoRoot "build\Debug\FloatingBall.exe"
    if (Test-Path -LiteralPath $releaseCandidate) {
        $ExePath = $releaseCandidate
    } elseif (Test-Path -LiteralPath $debugCandidate) {
        $ExePath = $debugCandidate
    } else {
        throw "FloatingBall.exe was not found under build\Release or build\Debug. Build first or pass -ExePath."
    }
}

if (-not (Test-Path -LiteralPath $ExePath)) {
    throw "Executable not found: $ExePath"
}
$ExePath = (Resolve-Path -LiteralPath $ExePath).ProviderPath

# Find the certificate.
$cert = $null
if ($Thumbprint) {
    $cert = Get-CodeSigningCertificate -SelectedThumbprint $Thumbprint
} elseif ($CreateTestCert) {
    $cert = Ensure-TestCertificate -Subject $CertSubject
} else {
    $cert = Get-CodeSigningCertificate -SelectedThumbprint ""
    if (-not $cert) {
        throw "No code-signing certificate found in Cert:\CurrentUser\My. Pass -CreateTestCert for local testing, or -Thumbprint for an existing certificate."
    }
}

if ($cert.NotAfter -le (Get-Date)) {
    throw "Certificate $($cert.Thumbprint) expired at $($cert.NotAfter)."
}

$isSelfSigned = ($cert.Subject -eq $cert.Issuer)
$signtool = Find-SignTool

Write-Host "Executable : $ExePath"
Write-Host "Certificate: $($cert.Subject) ($($cert.Thumbprint))"
Write-Host "Self-signed: $isSelfSigned"
Write-Host "signtool   : $signtool"

function Invoke-SignToolSign {
    param([bool]$UseTimestamp)

    $arguments = @("sign", "/fd", "SHA256", "/sha1", $cert.Thumbprint, "/v")
    if ($UseTimestamp) {
        $arguments += @("/td", "SHA256", "/tr", $TimestampUrl)
    }
    $arguments += $ExePath

    & $signtool @arguments | Out-Host
    $exitCode = $LASTEXITCODE
    return ($exitCode -eq 0)
}

$signed = $false
if ($SkipTimestamp) {
    $signed = Invoke-SignToolSign -UseTimestamp $false
    if (-not $signed) {
        throw "signtool sign failed with exit code $LASTEXITCODE."
    }
} else {
    $signed = Invoke-SignToolSign -UseTimestamp $true
    if (-not $signed -and $isSelfSigned) {
        Write-Warning "Timestamped signing failed (expected for an untrusted self-signed test certificate on some setups). Retrying without a timestamp."
        $signed = Invoke-SignToolSign -UseTimestamp $false
    }
    if (-not $signed) {
        throw "signtool sign failed with exit code $LASTEXITCODE."
    }
}

$signature = Get-AuthenticodeSignature -LiteralPath $ExePath
$signerSubject = if ($signature.SignerCertificate) { $signature.SignerCertificate.Subject } else { "(none)" }
$signerThumbprint = if ($signature.SignerCertificate) { $signature.SignerCertificate.Thumbprint } else { "(none)" }
$timestampSubject = if ($signature.TimeStamperCertificate) { $signature.TimeStamperCertificate.Subject } else { "(none)" }
Write-Host ""
Write-Host "Signature status : $($signature.Status)"
Write-Host "Status message   : $($signature.StatusMessage)"
Write-Host "Signer           : $signerSubject"
Write-Host "Signer thumbprint: $signerThumbprint"
Write-Host "Timestamp signer : $timestampSubject"

if (-not $signature.SignerCertificate -or
    $signature.SignerCertificate.Thumbprint -ne $cert.Thumbprint) {
    throw "Signature verification failed: the executable is not signed by the expected certificate."
}

if ($signature.Status -eq "Valid") {
    Write-Host "Code signing succeeded and the signature is trusted on this machine." -ForegroundColor Green
} elseif ($isSelfSigned -and $signature.Status -in @("UnknownError", "NotTrusted")) {
    Write-Host "Signature was applied, but the self-signed test certificate is not trusted on this machine yet." -ForegroundColor Yellow
    Write-Host "To make Windows report Valid locally, import the certificate into CurrentUser\Root and CurrentUser\TrustedPublisher." -ForegroundColor Yellow
} else {
    throw "Signature verification failed with status $($signature.Status): $($signature.StatusMessage)"
}