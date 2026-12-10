param(
    [switch]$Tcp,
    [switch]$Vga,
    [switch]$Net,
    [switch]$Sound,
    [switch]$Disk,
    [int]$Port = 4444
)
$ErrorActionPreference = 'Stop'

$root = Split-Path -Parent $PSScriptRoot

$candidates = @(
    'C:\qemu\qemu-system-i386.exe',
    (Join-Path $root 'tools\qemu\qemu-system-i386.exe'),
    (Join-Path $root 'tools\qemu\qemu-system-x86_64.exe')
)
$qemu = $candidates | Where-Object { Test-Path $_ } | Select-Object -First 1
if (-not $qemu) {
    $cmd = Get-Command qemu-system-i386 -ErrorAction SilentlyContinue
    if ($cmd) { $qemu = $cmd.Source }
}
if (-not $qemu) {
    throw 'QEMU not found. Install it or put qemu-system-i386.exe on PATH.'
}

$srcDisk = Join-Path $root $(if ($Disk) { 'distro\hd_boot.img' } else { 'distro\hd_oldlinux.img' })
$srcImage = $null
if (-not $Disk) {
    $srcImage = Join-Path $root $(if ($Vga) { 'distro\Image.vga' } else { 'distro\Image' })
}
foreach ($f in @($srcImage, $srcDisk)) {
    if ($f -and -not (Test-Path $f)) { throw "Missing $f - build the distribution first." }
}

# QEMU on Windows cannot open files under non-ASCII paths (the project path
# contains Cyrillic), so stage the images in an ASCII temp directory.
$stage = Join-Path $env:TEMP 'linux01-retro'
if ($stage -match '[^\x00-\x7F]') {
    throw "Temporary path must be ASCII for QEMU: $stage"
}
New-Item -ItemType Directory -Force -Path $stage | Out-Null
Copy-Item $srcDisk (Join-Path $stage 'hd.img') -Force
if ($srcImage) { Copy-Item $srcImage (Join-Path $stage 'Image') -Force }

$qemuArgs = @()
if (-not $Disk) {
    $qemuArgs += @(
        '-drive', "format=raw,file=$(Join-Path $stage 'Image'),index=0,if=floppy",
        '-boot', 'a'
    )
}
$qemuArgs += @(
    '-drive', "format=raw,file=$(Join-Path $stage 'hd.img'),index=0,if=ide",
    '-m', '8',
    '-machine', 'pc',
    '-nic', 'none'
)

if ($Disk -or $Vga) {
    if ($Tcp) {
        $qemuArgs += @('-display', 'none', '-serial', 'none')
    } else {
        $qemuArgs += @('-display', 'sdl', '-serial', 'none')
    }
} else {
    $serial = if ($Tcp) { "tcp:127.0.0.1:$Port,server=on,wait=off" } else { 'stdio' }
    $qemuArgs += @('-display', 'none', '-serial', $serial)
}

if ($Net) {
    # COM2 is the SLIP link for the userland TCP/IP stack.
    $qemuArgs += @('-serial', 'tcp:127.0.0.1:4445,server=on,wait=off')
}

if ($Sound) {
    # SB16 for /dev/dsp; QEMU uses its default audio backend.
    $qemuArgs += @('-device', 'sb16')
}

if ($Tcp) {
    $qemuArgs += @('-monitor', "tcp:127.0.0.1:$($Port + 1111),server=on,wait=off")
} elseif (-not ($Vga -or $Disk)) {
    $qemuArgs += @('-monitor', 'none')
}

if ($Disk) {
    Write-Host 'Linux 0.01 Retro - booting from hard disk'
} elseif ($Vga) {
    Write-Host 'Linux 0.01 Retro - VGA window (close it to quit)'
} elseif ($Tcp) {
    Write-Host "Linux 0.01 Retro - serial console on 127.0.0.1:$Port"
} else {
    Write-Host 'Linux 0.01 Retro - press Ctrl-A X to quit QEMU'
}
if ($Net) {
    Write-Host 'SLIP link on 127.0.0.1:4445 - start: python scripts\slip_peer.py 127.0.0.1 4445'
}
& $qemu @qemuArgs
