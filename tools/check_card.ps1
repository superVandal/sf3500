<#
.SYNOPSIS
    Report what Windows can currently see of the SD card.

.DESCRIPTION
    Prints the disks, their partitions and their volumes so the state of a card
    can be checked without guessing. Read-only: it changes nothing.

.EXAMPLE
    powershell -ExecutionPolicy Bypass -File .\tools\check_card.ps1
#>
[CmdletBinding()]
param([int]$DiskNumber = 1)

Write-Host ""
Write-Host "=== Disks ===" -ForegroundColor Cyan
Get-Disk | Format-Table Number, FriendlyName,
    @{n = 'GB'; e = { [math]::Round($_.Size / 1GB, 1) } },
    BusType, OperationalStatus, HealthStatus -AutoSize

Write-Host "=== Partitions on disk $DiskNumber ===" -ForegroundColor Cyan
$parts = Get-Partition -DiskNumber $DiskNumber -ErrorAction SilentlyContinue
if (-not $parts) {
    Write-Host "  none reported" -ForegroundColor Yellow
} else {
    $parts | Format-Table PartitionNumber, DriveLetter, Size, Type, IsActive -AutoSize
}

Write-Host "=== Volumes ===" -ForegroundColor Cyan
Get-Volume | Format-Table DriveLetter, FileSystemLabel, FileSystem,
    @{n = 'GB'; e = { [math]::Round($_.Size / 1GB, 2) } },
    DriveType, HealthStatus -AutoSize

Write-Host "=== Raw partition table (read-only) ===" -ForegroundColor Cyan
$out = "list disk`r`nselect disk $DiskNumber`r`ndetail disk`r`nlist partition`r`nexit`r`n"
$out | diskpart | Select-String -Pattern 'Disk|Partition|Type|Offset|Size|Status' |
    Select-Object -First 30 | ForEach-Object { Write-Host ("  " + $_.Line) }

Write-Host ""
Write-Host "Nothing was changed. Copy this whole output if you need help." -ForegroundColor Green
