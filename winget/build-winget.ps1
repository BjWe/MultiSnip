<#
.SYNOPSIS
    Erzeugt die winget-Manifeste fuer MultiSnip.

.DESCRIPTION
    Nimmt die Version wie der Rest des Projekts aus src\resource.h, holt sich die
    SHA256-Summen der beiden MSI-Dateien aus dem passenden GitHub-Release und
    schreibt die drei YAML-Dateien nach winget\manifests\<version>\.

    Das Release muss also schon veroeffentlicht sein, wie beim Chocolatey-Paket.

    Die MSIs werden zusaetzlich geladen, weil installer\MultiSnip.wxs den
    Product Id auf "*" setzt: der ProductCode wird bei jedem Build neu gewuerfelt
    und ist fuer x64 und x86 verschieden. Er steht in keiner Quelldatei, nur in
    der fertigen Datei, und winget braucht ihn, um die Installation in
    "Programme und Features" wiederzufinden. Der UpgradeCode ist dagegen fest.

    Im Alltag braucht man dieses Skript nicht: .github\workflows\winget.yml
    legt den Pull Request bei jedem Release selbst an. Gebraucht wird es fuer
    die allererste Einreichung eines Pakets - die Action kann sie nicht, sie
    braucht eine schon vorhandene Version als Vorlage - und wenn der Pull
    Request Nacharbeit verlangt.

.EXAMPLE
    .\winget\build-winget.ps1
    .\winget\build-winget.ps1 -Version 1.1.3
#>
[CmdletBinding()]
param(
    # Ueberschreibt die Version aus src\resource.h (Format a.b.c).
    [string]$Version
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

$RepoRoot   = Split-Path -Parent $PSScriptRoot
$Repo       = 'BjWe/MultiSnip'
$Identifier = 'BjWe.MultiSnip'
# Schemaversion der Manifeste. Beim Anheben eine aktuelle Datei in
# microsoft/winget-pkgs nachsehen, nicht raten.
$Schema     = '1.12.0'

# --- Version ---------------------------------------------------------------

if (-not $Version) {
    $header = Get-Content (Join-Path $RepoRoot 'src\resource.h') -Raw
    if ($header -notmatch '#define\s+APP_VERSION_STR\s+"([0-9]+\.[0-9]+\.[0-9]+)"') {
        throw 'APP_VERSION_STR steht nicht in src\resource.h.'
    }
    $Version = $Matches[1]
}
if ($Version -notmatch '^[0-9]+\.[0-9]+\.[0-9]+$') {
    throw "Version '$Version' passt nicht auf a.b.c."
}
$tag = "v$Version"
Write-Host "Version $Version (Tag $tag)"

# --- Release abfragen ------------------------------------------------------

$headers = @{ 'User-Agent' = 'multisnip-build-winget' }
if ($env:GITHUB_TOKEN) { $headers['Authorization'] = "Bearer $env:GITHUB_TOKEN" }

try {
    $release = Invoke-RestMethod -Headers $headers -Uri "https://api.github.com/repos/$Repo/releases/tags/$tag"
}
catch {
    throw "Release $tag ist bei $Repo nicht abrufbar: $($_.Exception.Message)"
}
$releaseDate = ([datetime]$release.published_at).ToUniversalTime().ToString('yyyy-MM-dd')

$tmp = Join-Path ([System.IO.Path]::GetTempPath()) "multisnip-winget-$Version"
New-Item -ItemType Directory -Force -Path $tmp | Out-Null

function Get-MsiProperty {
    param([string]$Path, [string]$Name)

    # Ueber die Property-Tabelle der MSI-Datenbank. StringData ist eine
    # Eigenschaft mit Parameter, die PowerShell nur ueber InvokeMember hergibt.
    $msi  = New-Object -ComObject WindowsInstaller.Installer
    $db   = $msi.OpenDatabase($Path, 0)
    $view = $db.OpenView("SELECT Value FROM Property WHERE Property = '$Name'")
    # Execute gibt bei COM ein $null zurueck, das sonst als erstes Element in
    # der Ausgabe der Funktion landet und den Wert zu " {GUID}" verschiebt.
    [void]$view.Execute()
    $rec = $view.Fetch()
    if ($null -eq $rec) { throw "$Name steht nicht in $Path." }
    $value = $rec.GetType().InvokeMember('StringData', 'GetProperty', $null, $rec, @(1))
    if (-not $value) { throw "$Name ist in $Path leer." }
    ([string]$value).Trim()
}

function Get-Installer {
    param([string]$Arch)

    $name  = "MultiSnip-$Version-$Arch.msi"
    $asset = @($release.assets | Where-Object { $_.name -eq $name })
    if ($asset.Count -ne 1) { throw "Asset '$name' liegt nicht genau einmal im Release $tag." }
    $asset = $asset[0]

    $file = Join-Path $tmp $name
    Invoke-WebRequest -UseBasicParsing -Headers $headers -Uri $asset.browser_download_url -OutFile $file
    $hash = (Get-FileHash -LiteralPath $file -Algorithm SHA256).Hash.ToUpperInvariant()

    # GitHub nennt die Summe selbst mit. Weicht sie ab, ist unterwegs etwas
    # passiert - dann nicht weiterbauen.
    $digest = $null
    if ($asset.PSObject.Properties['digest']) { $digest = $asset.digest }
    if ($digest -match '^sha256:([0-9a-fA-F]{64})$' -and $Matches[1].ToUpperInvariant() -ne $hash) {
        throw "SHA256 von $name weicht vom digest des Release ab."
    }

    $product = Get-MsiProperty $file 'ProductCode'
    $upgrade = Get-MsiProperty $file 'UpgradeCode'
    Write-Host "  $name  $hash"
    Write-Host "    ProductCode $product, UpgradeCode $upgrade"

    [pscustomobject]@{
        Arch        = $Arch
        Url         = $asset.browser_download_url
        Sha256      = $hash
        ProductCode = $product
        UpgradeCode = $upgrade
    }
}

$installers = @()
$installers += Get-Installer 'x64'
$installers += Get-Installer 'x86'
Remove-Item -LiteralPath $tmp -Recurse -Force -ErrorAction SilentlyContinue

$upgradeCodes = @($installers | ForEach-Object { $_.UpgradeCode } | Select-Object -Unique)
if ($upgradeCodes.Count -ne 1) { throw 'x64 und x86 tragen verschiedene UpgradeCodes.' }

# --- Manifeste schreiben ---------------------------------------------------

$OutDir = Join-Path $PSScriptRoot "manifests\$Version"
New-Item -ItemType Directory -Force -Path $OutDir | Out-Null

# Ohne BOM und mit LF, so wie winget-pkgs es selbst haelt.
$Utf8 = New-Object System.Text.UTF8Encoding($false)
function Write-Manifest {
    param([string]$Name, [string[]]$Lines)
    $path = Join-Path $OutDir $Name
    [System.IO.File]::WriteAllText($path, ($Lines -join "`n") + "`n", $Utf8)
    Write-Host "geschrieben: $(Resolve-Path -Relative $path)"
}

$installerLines = foreach ($i in $installers) {
    "- Architecture: $($i.Arch)"
    "  InstallerUrl: $($i.Url)"
    "  InstallerSha256: $($i.Sha256)"
    "  ProductCode: '$($i.ProductCode)'"
    '  AppsAndFeaturesEntries:'
    '  - DisplayName: MultiSnip'
    '    Publisher: bjwe'
    "    DisplayVersion: $Version"
    "    ProductCode: '$($i.ProductCode)'"
    "    UpgradeCode: '$($i.UpgradeCode)'"
    '    InstallerType: msi'
}

Write-Manifest "$Identifier.installer.yaml" @(
    "# yaml-language-server: `$schema=https://aka.ms/winget-manifest.installer.$Schema.schema.json"
    ''
    "PackageIdentifier: $Identifier"
    "PackageVersion: $Version"
    'Platform:'
    '- Windows.Desktop'
    # Windows 10 1809, dieselbe Untergrenze wie im MSI und im README.
    'MinimumOSVersion: 10.0.17763.0'
    'InstallerType: msi'
    'Scope: machine'
    'InstallModes:'
    '- interactive'
    '- silent'
    '- silentWithProgress'
    # Keine InstallerSwitches: fuer InstallerType msi setzt winget selbst
    # /quiet /norestart und /passive /norestart ein, und das ist richtig.
    # Das MSI macht ein Major-Upgrade, die alte Version wird dabei selbst
    # entfernt - winget muss also nicht vorher deinstallieren.
    'UpgradeBehavior: install'
    "ReleaseDate: $releaseDate"
    'Installers:'
    $installerLines
    'ManifestType: installer'
    "ManifestVersion: $Schema"
)

Write-Manifest "$Identifier.locale.en-US.yaml" @(
    "# yaml-language-server: `$schema=https://aka.ms/winget-manifest.defaultLocale.$Schema.schema.json"
    ''
    "PackageIdentifier: $Identifier"
    "PackageVersion: $Version"
    'PackageLocale: en-US'
    'Publisher: bjwe'
    'PublisherUrl: https://github.com/BjWe'
    "PublisherSupportUrl: https://github.com/$Repo/issues"
    'PackageName: MultiSnip'
    "PackageUrl: https://github.com/$Repo"
    'License: MIT'
    "LicenseUrl: https://github.com/$Repo/blob/main/LICENSE"
    'Copyright: Copyright (c) 2026 bjwe'
    'ShortDescription: Lightweight snipping tool that stacks screenshots into a running list per tab.'
    'Description: |-'
    '  MultiSnip is a small screenshot tool for Windows, written in plain C++ against'
    '  the Win32 API. Instead of handing you one capture at a time, it stacks every'
    '  snip underneath the previous one into a running list, so a bug report, a how-to'
    '  or a comparison grows as you work. Each snip stays individually manageable, and'
    '  the whole stack can be copied, printed or exported as a single image or PDF.'
    '  Annotations live in a sidecar file as vector layers, so the PNG is never'
    '  touched. Text recognition uses the Windows OCR engine. The user interface is'
    '  available in German, English and Spanish.'
    'Moniker: multisnip'
    'Tags:'
    '- annotation'
    '- clipboard'
    '- ocr'
    '- screen-capture'
    '- screenshot'
    '- snipping-tool'
    "ReleaseNotesUrl: https://github.com/$Repo/releases/tag/$tag"
    'Documentations:'
    '- DocumentLabel: README'
    "  DocumentUrl: https://github.com/$Repo/blob/main/README.md"
    'ManifestType: defaultLocale'
    "ManifestVersion: $Schema"
)

Write-Manifest "$Identifier.yaml" @(
    "# yaml-language-server: `$schema=https://aka.ms/winget-manifest.version.$Schema.schema.json"
    ''
    "PackageIdentifier: $Identifier"
    "PackageVersion: $Version"
    'DefaultLocale: en-US'
    'ManifestType: version'
    "ManifestVersion: $Schema"
)

Write-Host ''
Write-Host "pruefen:    winget validate --manifest `"$OutDir`""
Write-Host "probieren:  winget install --manifest `"$OutDir`""
Write-Host "einreichen: nach manifests/b/BjWe/MultiSnip/$Version/ in einem Fork von"
Write-Host "            microsoft/winget-pkgs kopieren und einen Pull Request stellen."
