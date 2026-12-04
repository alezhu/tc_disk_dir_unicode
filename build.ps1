#requires -Version 5.1
[CmdletBinding()]
param(
    [ValidateSet('Debug', 'Release')]
    [string]$Configuration = 'Release',

    [switch]$NoTests,

    [switch]$Clean
)

$ErrorActionPreference = 'Stop'
$root = $PSScriptRoot

function Invoke-Checked {
    param(
        [Parameter(Mandatory = $true)][string]$Executable,
        [Parameter(Mandatory = $true)][string[]]$Arguments
    )

    Write-Host "> $Executable $($Arguments -join ' ')" -ForegroundColor DarkGray
    & $Executable @Arguments
    if ($LASTEXITCODE -ne 0) {
        throw "Command failed with exit code ${LASTEXITCODE}: $Executable $($Arguments -join ' ')"
    }
}

if ($Clean) {
    foreach ($directory in @((Join-Path $root 'build'), (Join-Path $root 'dist'))) {
        if (Test-Path -LiteralPath $directory) {
            Remove-Item -LiteralPath $directory -Recurse -Force
        }
    }
}

$sdkHeader = Join-Path $root 'third_party\WCX-SDK\src\wcxhead.h'
if (-not (Test-Path -LiteralPath $sdkHeader)) {
    Write-Host 'WCX-SDK submodule is missing, initializing...' -ForegroundColor Yellow
    Invoke-Checked -Executable 'git' -Arguments @('-C', $root, 'submodule', 'update', '--init', '--recursive')
}
if (-not (Test-Path -LiteralPath $sdkHeader)) {
    throw "WCX-SDK is still missing at '$sdkHeader'."
}

$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
if (-not (Test-Path -LiteralPath $vswhere)) {
    throw 'Visual Studio was not found. Install Visual Studio with the "Desktop development with C++" workload.'
}

$installationPath = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if ($LASTEXITCODE -ne 0 -or -not $installationPath) {
    throw 'No Visual Studio installation with the C++ toolset was found.'
}
$installationVersion = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationVersion
$majorVersion = ($installationVersion -split '\.')[0]

$generators = @{
    '16' = 'Visual Studio 16 2019'
    '17' = 'Visual Studio 17 2022'
    '18' = 'Visual Studio 18 2026'
}
$generator = $generators[$majorVersion]
if (-not $generator) {
    throw "Unsupported Visual Studio version: $installationVersion"
}

Write-Host "Visual Studio: $installationPath ($installationVersion)"
Write-Host "CMake generator: $generator"

$testsOption = if ($NoTests) { 'OFF' } else { 'ON' }
$dist = Join-Path $root 'dist'
New-Item -ItemType Directory -Path $dist -Force | Out-Null

$architectures = @(
    @{ Name = 'x86'; Platform = 'Win32'; Output = 'diskdir.wcx' }
    @{ Name = 'x64'; Platform = 'x64'; Output = 'diskdir.wcx64' }
)

foreach ($architecture in $architectures) {
    $buildDirectory = Join-Path $root "build\$($architecture.Name)"
    Write-Host ''
    Write-Host "=== Building $($architecture.Name) ===" -ForegroundColor Cyan

    Invoke-Checked -Executable 'cmake' -Arguments @('-S', $root, '-B', $buildDirectory, '-G', $generator, '-A', $architecture.Platform, "-DDISKDIR_BUILD_TESTS=$testsOption")
    Invoke-Checked -Executable 'cmake' -Arguments @('--build', $buildDirectory, '--config', $Configuration, '--parallel')

    if (-not $NoTests) {
        Invoke-Checked -Executable 'ctest' -Arguments @('--test-dir', $buildDirectory, '-C', $Configuration, '--output-on-failure')
    }

    $artifact = Join-Path $buildDirectory "bin\$Configuration\$($architecture.Output)"
    if (-not (Test-Path -LiteralPath $artifact)) {
        throw "Expected plugin was not built: $artifact"
    }
    Copy-Item -LiteralPath $artifact -Destination $dist -Force
}

Write-Host ''
Write-Host 'Build artifacts:' -ForegroundColor Green
Get-ChildItem -LiteralPath $dist | Sort-Object Name | ForEach-Object {
    Write-Host ("  {0}  ({1:N0} bytes)" -f $_.FullName, $_.Length)
}
