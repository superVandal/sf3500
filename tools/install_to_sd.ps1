<#
.SYNOPSIS
    Copy the Star Fighter 3000 port onto a Linux-formatted SD card.

.DESCRIPTION
    Windows cannot read ext4, so this script hands the whole card to WSL, mounts
    it there, copies the port into roms/ports/, sets the launcher executable and
    unmounts cleanly.

    Requirements:
      * Windows 10 2004+ or Windows 11
      * WSL2 installed with at least one distro (wsl -l -v)
      * An ADMINISTRATOR PowerShell window
      * The card reader plugged in

.PARAMETER DiskNumber
    The disk number of the SD card, as shown by Get-Disk.

.PARAMETER Distro
    WSL distribution name. Defaults to whatever is the default distro.

.EXAMPLE
    .\install_to_sd.ps1 -DiskNumber 3
#>
[CmdletBinding()]
param(
    # Use this when the card already has a drive letter (FAT32/FAT16/exFAT).
    [string]$DriveLetter = "",

    # Use this when Windows cannot read the card (ext4 and friends).
    [int]$DiskNumber = -1,

    [string]$Distro = ""
)

$ErrorActionPreference = "Stop"

function Fail($msg) {
    Write-Host ""
    Write-Host "FAILED: $msg" -ForegroundColor Red
    exit 1
}

# --- sanity checks -------------------------------------------------------
# ---------------------------------------------------------------------------
# Mode 1: the card has a drive letter.  Just copy - no WSL, no admin needed.
# ---------------------------------------------------------------------------
if ($DriveLetter -ne "") {
    $drive = $DriveLetter.TrimEnd(':') + ":"
    if (-not (Test-Path "$drive\")) {
        Write-Host "FAILED: $drive is not available." -ForegroundColor Red
        exit 1
    }

    $root = Split-Path -Parent $PSScriptRoot
    $portDir = Join-Path $root "dist\starfighter"
    $shim = Join-Path $root "dist\Star Fighter 3000.sh"
    if (-not (Test-Path $portDir)) {
        Write-Host "FAILED: dist\starfighter not found. Run tools\package_port.py." -ForegroundColor Red
        exit 1
    }

    Write-Host "Card:   $drive"
    Write-Host "Source: $portDir"
    $answer = Read-Host "Copy the port onto $drive ? Type YES to continue"
    if ($answer -ne "YES") {
        Write-Host "Cancelled. Nothing was changed."
        exit 0
    }

    $dest = Join-Path "$drive\" "roms\ports"
    New-Item -ItemType Directory -Force $dest | Out-Null
    $target = Join-Path $dest "starfighter"

    # Replace any previous copy so stale files cannot linger.
    if (Test-Path $target) { Remove-Item $target -Recurse -Force }
    Copy-Item -Recurse -Force $portDir $target
    if (Test-Path $shim) { Copy-Item -Force $shim (Join-Path $dest "Star Fighter 3000.sh") }

    Write-Host ""
    Write-Host "Installed:" -ForegroundColor Green
    Get-ChildItem $dest -Recurse | Select-Object FullName |
        ForEach-Object { Write-Host ("  " + $_.FullName) }
    Write-Host ""
    Write-Host "Next: copy your disc image into $(Join-Path $target '')" -ForegroundColor Yellow
    Write-Host "as 'Star Fighter 3000.iso' (or .cue/.bin, or .chd)."
    exit 0
}

if ($DiskNumber -lt 0) {
    Write-Host "Give either -DriveLetter D (card readable by Windows)" -ForegroundColor Red
    Write-Host "or -DiskNumber 1 (card is ext4 and needs WSL)." -ForegroundColor Red
    exit 1
}

$isAdmin = ([Security.Principal.WindowsPrincipal] `
    [Security.Principal.WindowsIdentity]::GetCurrent()
).IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)
if (-not $isAdmin) {
    Fail "Run this in an Administrator PowerShell window (right-click > Run as administrator)."
}

if (-not (Get-Command wsl.exe -ErrorAction SilentlyContinue)) {
    Fail "WSL is not installed. Run 'wsl --install -d Ubuntu' as admin, reboot, then try again."
}

# --- show the disk so the user can confirm -------------------------------
Write-Host "Disk $DiskNumber looks like:" -ForegroundColor Cyan
try {
    Get-Disk -Number $DiskNumber |
        Select-Object Number, FriendlyName, @{n = 'GB'; e = { [math]::Round($_.Size / 1GB, 1) } }, BusType |
        Format-List | Out-String | Write-Host
} catch {
    Fail "No disk numbered $DiskNumber. Run: Get-Disk"
}

$answer = Read-Host "Is this your SD card? Type YES to continue"
if ($answer -ne "YES") {
    Write-Host "Cancelled. Nothing was changed."
    exit 0
}

# --- where the port lives on Windows ------------------------------------
$root = Split-Path -Parent $PSScriptRoot
$portDir = Join-Path $root "dist\starfighter"
$shim = Join-Path $root "dist\Star Fighter 3000.sh"

if (-not (Test-Path $portDir)) {
    Fail "dist\starfighter not found. Run 'python tools\package_port.py' first."
}

# Windows path -> WSL path:  C:\Users\me\x  ->  /mnt/c/Users/me/x
function ToWslPath([string]$p) {
    $full = (Resolve-Path $p).Path
    $drive = $full.Substring(0, 1).ToLower()
    return "/mnt/$drive" + ($full.Substring(2) -replace '\\', '/')
}

$wslPort = ToWslPath $portDir
$wslShim = ToWslPath $shim
Write-Host ""
Write-Host "Port source: $wslPort" -ForegroundColor DarkGray

# --- mount the disk into WSL --------------------------------------------
$physical = "\\.\PHYSICALDRIVE$DiskNumber"
Write-Host "Mounting $physical into WSL..." -ForegroundColor Cyan

# A previous failed run can leave it attached.
& wsl.exe --unmount $physical 2>$null | Out-Null

& wsl.exe --mount $physical --bare
if ($LASTEXITCODE -ne 0) {
    Fail "wsl --mount failed. The card may be in use, or the reader may not expose raw sectors."
}

# --- do the copy inside WSL ---------------------------------------------
$distroArgs = @()
if ($Distro -ne "") { $distroArgs = @("-d", $Distro) }

$script = @"
set -e
DEV=`$(lsblk -rno NAME,FSTYPE | awk '`$2=="ext4" || `$2=="ext3" || `$2=="ext2" {print `$1; exit}')
if [ -z "`$DEV" ]; then
    echo "NO_LINUX_PARTITION"
    lsblk -o NAME,SIZE,FSTYPE,LABEL
    exit 3
fi
echo "Found Linux partition: /dev/`$DEV"
mkdir -p /mnt/sdcard
mount /dev/`$DEV /mnt/sdcard

if [ ! -d /mnt/sdcard/roms ]; then
    echo "NOTE: no roms/ folder on the card - creating it."
fi

mkdir -p /mnt/sdcard/roms/ports
rm -rf /mnt/sdcard/roms/ports/starfighter
cp -r "$wslPort" /mnt/sdcard/roms/ports/starfighter
cp "$wslShim" "/mnt/sdcard/roms/ports/Star Fighter 3000.sh"
chmod +x /mnt/sdcard/roms/ports/starfighter/run.sh
chmod +x "/mnt/sdcard/roms/ports/Star Fighter 3000.sh"
sync

echo "--- installed ---"
ls -l /mnt/sdcard/roms/ports/ /mnt/sdcard/roms/ports/starfighter/
umount /mnt/sdcard
echo "OK_UNMOUNTED"
"@

$tmp = Join-Path $env:TEMP "sf3500_install.sh"
# LF line endings are mandatory for the shell script.
[IO.File]::WriteAllText($tmp, ($script -replace "`r`n", "`n"), (New-Object Text.UTF8Encoding($false)))
$wslTmp = ToWslPath $tmp

Write-Host ""
& wsl.exe @distroArgs -- bash $wslTmp
$code = $LASTEXITCODE

# --- always release the disk --------------------------------------------
& wsl.exe --unmount $physical 2>$null | Out-Null
Remove-Item $tmp -ErrorAction SilentlyContinue

Write-Host ""
if ($code -ne 0) {
    Fail "The copy did not complete (exit $code). Read the messages above."
}

Write-Host "Done. Eject the card safely, put it back, and start 'Star Fighter 3000' from Ports." -ForegroundColor Green
Write-Host "Remember to copy your disc image into roms/ports/starfighter/ as well." -ForegroundColor Yellow
