param(
    [Parameter(Mandatory)] [string]$StickyBuild,
    [Parameter(Mandatory)] [string]$RobotBuild,
    [ValidateSet('Both', 'Robot', 'Sticky')] [string]$Firmware = 'Both'
)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$sources = @{
    sticky = @{
        build = $StickyBuild
        assets = @('sticky_robot_controller.bin', 'srmodels/srmodels.bin')
    }
    robot = @{
        build = $RobotBuild
        assets = @('xiao_motor_firmware.bin')
    }
}
foreach ($device in $sources.Keys) {
    if ($Firmware -ne 'Both' -and $Firmware -ne $device) { continue }
    $source = $sources[$device]
    $build = (Resolve-Path -LiteralPath $source.build).Path
    $release = Join-Path $root "firmware/$device"
    $assets = $source.assets + @('bootloader/bootloader.bin', 'partition_table/partition-table.bin')
    foreach ($asset in $assets + @('flash_args', 'flasher_args.json')) {
        $out = Join-Path $release $asset
        New-Item -ItemType Directory -Path (Split-Path -Parent $out) -Force | Out-Null
        Copy-Item -LiteralPath (Join-Path $build $asset) -Destination $out -Force
    }
    $assets | ForEach-Object {
        $bin = Get-Item -LiteralPath (Join-Path $release $_)
        $hash = Get-FileHash -LiteralPath $bin.FullName -Algorithm SHA256
        Write-Host "$device $_ $($bin.Length) bytes"
        "$($hash.Hash)  $_"
    } | Set-Content -LiteralPath (Join-Path $release 'SHA256SUMS.txt') -Encoding ascii
}
