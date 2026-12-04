[CmdletBinding()]
param(
    [Parameter(Mandatory)]
    [ValidatePattern('^[A-Za-z0-9][A-Za-z0-9._-]*$')]
    [string]$Version,
    [string]$ExecutablePath,
    [string]$OutputDirectory,
    # Optional Direct3D 8 wrapper (d3d8to9) to ship beside the executable, with its licence text.
    [string]$Direct3DWrapperPath,
    [string]$Direct3DWrapperLicensePath
)

$ErrorActionPreference = 'Stop'

$repositoryRoot = Split-Path -Parent $PSScriptRoot
if ([string]::IsNullOrWhiteSpace($ExecutablePath)) {
    $ExecutablePath = Join-Path $repositoryRoot 'build\win32-vs2019\GeneralsMD\Release\generalszh.exe'
}
if ([string]::IsNullOrWhiteSpace($OutputDirectory)) {
    $OutputDirectory = Join-Path $repositoryRoot 'artifacts'
}

$requiredFiles = @(
    $ExecutablePath,
    (Join-Path $PSScriptRoot 'run-zero-hour-lan-client.ps1'),
    (Join-Path $PSScriptRoot 'launch-shared-control.cmd'),
    (Join-Path $PSScriptRoot 'launch-shockwave-shared-control.cmd'),
    (Join-Path $PSScriptRoot 'verify-shockwave-setup.ps1'),
    (Join-Path $PSScriptRoot 'launch-escalated-shared-control.cmd'),
    (Join-Path $PSScriptRoot 'setup-escalated.ps1'),
    (Join-Path $PSScriptRoot 'escalated-ai-fixes.json'),
    (Join-Path $repositoryRoot 'SHARED_CONTROL.md'),
    (Join-Path $repositoryRoot 'SHOCKWAVE.md'),
    (Join-Path $repositoryRoot 'ESCALATED.md'),
    (Join-Path $repositoryRoot 'resources\shared-control\Cursors\SCCReverseMove.ani'),
    (Join-Path $repositoryRoot 'resources\shared-control\Cursors\SCCArtillerySlayer.ani'),
    (Join-Path $repositoryRoot 'resources\shared-control\Cursors\SCCRunOver.ani'),
    (Join-Path $repositoryRoot 'resources\shared-control\Art\Textures\SCRunOver.tga'),
    (Join-Path $repositoryRoot 'resources\shared-control\Art\Textures\SCRepairReturn.tga'),
    (Join-Path $repositoryRoot 'resources\shared-control\Art\Textures\SCHoldGround.tga'),
    (Join-Path $repositoryRoot 'resources\shared-control\Art\Textures\SCHoldGroundMarker.tga'),
    (Join-Path $repositoryRoot 'resources\shared-control\Art\Textures\SCHoldGroundRadius.tga'),
    (Join-Path $repositoryRoot 'resources\shared-control\Art\Textures\SCReverseMove.tga'),
    (Join-Path $repositoryRoot 'resources\shared-control\Art\Textures\SCArtillerySlayer.tga'),
    (Join-Path $repositoryRoot 'resources\shared-control\Art\Textures\SCPageMore.tga'),
    (Join-Path $repositoryRoot 'resources\shared-control\Art\Textures\SCPageBack.tga'),
    (Join-Path $repositoryRoot 'MODIFICATION_NOTICE.md'),
    (Join-Path $repositoryRoot 'LICENSE.md')
)
if (-not [string]::IsNullOrWhiteSpace($Direct3DWrapperPath)) {
    if ([string]::IsNullOrWhiteSpace($Direct3DWrapperLicensePath)) {
        throw 'A Direct3D wrapper must be shipped with its licence text: pass -Direct3DWrapperLicensePath.'
    }
    $requiredFiles += $Direct3DWrapperPath, $Direct3DWrapperLicensePath
}
foreach ($requiredFile in $requiredFiles) {
    if (-not (Test-Path -LiteralPath $requiredFile -PathType Leaf)) {
        throw "Required release file was not found: $requiredFile"
    }
}

$outputRoot = [System.IO.Path]::GetFullPath($OutputDirectory).TrimEnd('\')
$stagingDirectory = Join-Path $outputRoot "shared-control-rts-$Version"
$archivePath = "$stagingDirectory.zip"

if (-not (Test-Path -LiteralPath $outputRoot)) {
    New-Item -ItemType Directory -Path $outputRoot -Force | Out-Null
}
if (Test-Path -LiteralPath $stagingDirectory) {
    Remove-Item -LiteralPath $stagingDirectory -Recurse -Force
}
if (Test-Path -LiteralPath $archivePath) {
    Remove-Item -LiteralPath $archivePath -Force
}
New-Item -ItemType Directory -Path $stagingDirectory | Out-Null

Copy-Item -LiteralPath $ExecutablePath -Destination (Join-Path $stagingDirectory 'generalszh.exe')
Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'run-zero-hour-lan-client.ps1') -Destination $stagingDirectory
Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'launch-shared-control.cmd') -Destination (Join-Path $stagingDirectory 'Launch Shared Control.cmd')
Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'launch-shockwave-shared-control.cmd') -Destination (Join-Path $stagingDirectory 'Launch ShockWave Shared Control.cmd')
Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'verify-shockwave-setup.ps1') -Destination $stagingDirectory
Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'launch-escalated-shared-control.cmd') -Destination (Join-Path $stagingDirectory 'Launch Escalated Shared Control.cmd')
Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'setup-escalated.ps1') -Destination $stagingDirectory
Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'escalated-ai-fixes.json') -Destination $stagingDirectory
Copy-Item -LiteralPath (Join-Path $repositoryRoot 'SHARED_CONTROL.md') -Destination (Join-Path $stagingDirectory 'README.md')
Copy-Item -LiteralPath (Join-Path $repositoryRoot 'SHOCKWAVE.md') -Destination $stagingDirectory
Copy-Item -LiteralPath (Join-Path $repositoryRoot 'ESCALATED.md') -Destination $stagingDirectory
Copy-Item -LiteralPath (Join-Path $repositoryRoot 'MODIFICATION_NOTICE.md') -Destination $stagingDirectory
Copy-Item -LiteralPath (Join-Path $repositoryRoot 'LICENSE.md') -Destination $stagingDirectory
# Cursors that are part of this build, not of the game data. The game looks for them beside the executable.
New-Item -ItemType Directory -Path (Join-Path $stagingDirectory 'Cursors') | Out-Null
Copy-Item -LiteralPath (Join-Path $repositoryRoot 'resources\shared-control\Cursors\SCCReverseMove.ani') -Destination (Join-Path $stagingDirectory 'Cursors')
Copy-Item -LiteralPath (Join-Path $repositoryRoot 'resources\shared-control\Cursors\SCCArtillerySlayer.ani') -Destination (Join-Path $stagingDirectory 'Cursors')
Copy-Item -LiteralPath (Join-Path $repositoryRoot 'resources\shared-control\Cursors\SCCRunOver.ani') -Destination (Join-Path $stagingDirectory 'Cursors')
# Command-bar button images built by scripts/make-*-button.py; the game finds loose textures in Art\Textures.
New-Item -ItemType Directory -Path (Join-Path $stagingDirectory 'Art\Textures') | Out-Null
Copy-Item -LiteralPath (Join-Path $repositoryRoot 'resources\shared-control\Art\Textures\SCReverseMove.tga') -Destination (Join-Path $stagingDirectory 'Art\Textures')
Copy-Item -LiteralPath (Join-Path $repositoryRoot 'resources\shared-control\Art\Textures\SCArtillerySlayer.tga') -Destination (Join-Path $stagingDirectory 'Art\Textures')
Copy-Item -LiteralPath (Join-Path $repositoryRoot 'resources\shared-control\Art\Textures\SCPageMore.tga') -Destination (Join-Path $stagingDirectory 'Art\Textures')
Copy-Item -LiteralPath (Join-Path $repositoryRoot 'resources\shared-control\Art\Textures\SCPageBack.tga') -Destination (Join-Path $stagingDirectory 'Art\Textures')
Copy-Item -LiteralPath (Join-Path $repositoryRoot 'resources\shared-control\Art\Textures\SCRunOver.tga') -Destination (Join-Path $stagingDirectory 'Art\Textures')
Copy-Item -LiteralPath (Join-Path $repositoryRoot 'resources\shared-control\Art\Textures\SCRepairReturn.tga') -Destination (Join-Path $stagingDirectory 'Art\Textures')
Copy-Item -LiteralPath (Join-Path $repositoryRoot 'resources\shared-control\Art\Textures\SCHoldGround.tga') -Destination (Join-Path $stagingDirectory 'Art\Textures')
Copy-Item -LiteralPath (Join-Path $repositoryRoot 'resources\shared-control\Art\Textures\SCHoldGroundMarker.tga') -Destination (Join-Path $stagingDirectory 'Art\Textures')
Copy-Item -LiteralPath (Join-Path $repositoryRoot 'resources\shared-control\Art\Textures\SCHoldGroundRadius.tga') -Destination (Join-Path $stagingDirectory 'Art\Textures')
if (-not [string]::IsNullOrWhiteSpace($Direct3DWrapperPath)) {
    Copy-Item -LiteralPath $Direct3DWrapperPath -Destination (Join-Path $stagingDirectory 'd3d8.dll')
    Copy-Item -LiteralPath $Direct3DWrapperLicensePath -Destination (Join-Path $stagingDirectory 'd3d8to9-LICENSE.md')
}

$executableHash = (Get-FileHash -LiteralPath (Join-Path $stagingDirectory 'generalszh.exe') -Algorithm SHA256).Hash
Set-Content `
    -LiteralPath (Join-Path $stagingDirectory 'SHA256SUMS.txt') `
    -Value "$executableHash  generalszh.exe" `
    -Encoding ASCII

Compress-Archive -LiteralPath $stagingDirectory -DestinationPath $archivePath -CompressionLevel Optimal
$archiveHash = (Get-FileHash -LiteralPath $archivePath -Algorithm SHA256).Hash

[pscustomobject]@{
    Version = $Version
    Archive = $archivePath
    ArchiveSHA256 = $archiveHash
    ExecutableSHA256 = $executableHash
}
