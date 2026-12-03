# Laedt das MSI aus dem offiziellen GitHub-Release und installiert es still.
# Die drei markierten Zeilen schreibt choco\build-choco.ps1 bei jedem Release neu.
$ErrorActionPreference = 'Stop'

$version    = '1.1.3'                                                           # VERSION
$checksum32 = '9c5f8dd3d9fd42643751b8baa6df86255e8264c26f56c3c2af908825210f05a4'  # CHECKSUM32
$checksum64 = '50594a6c49aeab7d82674c240499e96f6cd404397098eb0004ea5951f05a1bce'  # CHECKSUM64

$base = "https://github.com/BjWe/MultiSnip/releases/download/v$version"

# Chocolatey biegt $env:TEMP auf seinen eigenen Cache um, das Log landet also
# unter %LocalAppData%\Temp\chocolatey\ und nicht im normalen Temp-Ordner.
$log = Join-Path $env:TEMP "multisnip.$version.MsiInstall.log"

$packageArgs = @{
  packageName    = $env:ChocolateyPackageName
  fileType       = 'msi'
  url            = "$base/MultiSnip-$version-x86.msi"
  url64bit       = "$base/MultiSnip-$version-x64.msi"
  checksum       = $checksum32
  checksum64     = $checksum64
  checksumType   = 'sha256'
  checksumType64 = 'sha256'
  softwareName   = 'MultiSnip*'
  # Das MSI beendet eine laufende Instanz selbst (util:CloseApplication), es
  # braucht also kein eigenes Zutun hier. 3010/1641 heisst "Neustart faellig".
  silentArgs     = "/qn /norestart /l*v `"$log`""
  validExitCodes = @(0, 3010, 1641)
}

Install-ChocolateyPackage @packageArgs
