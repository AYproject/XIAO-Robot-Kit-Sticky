param(
    [Parameter(Mandatory)]
    [ValidateSet('Sticky', 'Robot')]
    [string]$Firmware
)
$ErrorActionPreference = 'Stop'
if (!$env:IDF_PATH) { throw 'Activate the required ESP-IDF version first.' }
$directory = if ($Firmware -eq 'Sticky') { 'sticky_controller' } else { 'robot_firmware' }
$expected = if ($Firmware -eq 'Sticky') { '5.4' } else { '6.0.2' }
$version = & python (Join-Path $env:IDF_PATH 'tools/idf.py') --version
if ($LASTEXITCODE -ne 0 -or $version -notlike "*v$expected*") {
    throw "$Firmware expects ESP-IDF v$expected. Current environment reports $version."
}
Push-Location (Join-Path (Split-Path -Parent $PSScriptRoot) $directory)
try {
    & python (Join-Path $env:IDF_PATH 'tools/idf.py') -D IDF_TARGET=esp32s3 build
    if ($LASTEXITCODE -ne 0) { throw "Build failed ($LASTEXITCODE)." }
} finally {
    Pop-Location
}
