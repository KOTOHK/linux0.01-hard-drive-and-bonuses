param(
    [string]$Disk = 'C:\vm\debian.qcow2',
    [string]$Stage = 'C:\vm',
    [int]$SshPort = 2222
)
$ErrorActionPreference = 'Stop'

$root = Split-Path -Parent $PSScriptRoot

$qemu = @(
    'C:\qemu\qemu-system-x86_64.exe',
    (Join-Path $root 'tools\qemu\qemu-system-x86_64.exe')
) | Where-Object { Test-Path $_ } | Select-Object -First 1
if (-not $qemu) {
    $cmd = Get-Command qemu-system-x86_64 -ErrorAction SilentlyContinue
    if ($cmd) { $qemu = $cmd.Source }
}
if (-not $qemu) { throw 'QEMU not found (install it or put it on PATH).' }

if (-not (Test-Path $Disk)) {
    throw "Disk image not found: $Disk`nDownload a Debian cloud image, e.g. https://cloud.debian.org/images/cloud/bookworm/latest/debian-12-genericcloud-amd64.qcow2"
}
New-Item -ItemType Directory -Force -Path $Stage | Out-Null

$seedImg = Join-Path $Stage 'seed.img'
if (-not (Test-Path $seedImg)) {
    python (Join-Path $root 'scripts\make_seed_fat.py') $seedImg (Join-Path $root 'tools\seed')
}

$serial = Join-Path $Stage 'serial.log'
$qemuArgs = @(
    '-accel', 'tcg,thread=multi',
    '-m', '2048',
    '-smp', '2',
    '-drive', "file=$Disk,if=virtio,format=qcow2",
    '-drive', "file=$seedImg,if=virtio,format=raw,readonly=on",
    '-netdev', "user,id=net0,hostfwd=tcp:127.0.0.1:$SshPort-:22",
    '-device', 'virtio-net-pci,netdev=net0',
    '-display', 'none',
    '-serial', "file:$serial",
    '-monitor', 'none',
    '-no-reboot'
)

Write-Host "Starting Debian builder VM (ssh on 127.0.0.1:$SshPort, serial log $serial)..."
& $qemu @qemuArgs
