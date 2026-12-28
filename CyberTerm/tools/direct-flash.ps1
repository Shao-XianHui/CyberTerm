# Safe PC-direct app0 flasher for ESP32-S3-RLCD-4.2 monochrome boards.
# Supports both TinyUSB CDC (1200 bps touch to ROM bootloader) and HWCDC ports.
param(
    [Parameter(Mandatory)][string]$Port,
    [Parameter(Mandatory)][string]$Python,
    [string]$Image = ".\.cyberterm\build\CyberTerm\CyberTerm.ino.bin"
)
$ErrorActionPreference = 'Stop'
if ($Port -notmatch '^COM[0-9]+$') { throw "Expected COM port like COM11, got: $Port" }
if (!(Test-Path -LiteralPath $Image)) { throw "Missing firmware image: $Image. Run .\cyberterm.ps1 Build first." }
if ([Text.Encoding]::ASCII.GetString([IO.File]::ReadAllBytes((Resolve-Path -LiteralPath $Image).Path)).Contains('ST7306')) {
    throw 'ST7306 images are incompatible with the monochrome flasher'
}

$esp = '.\.cyberterm\data\packages\esp32\tools\esptool_py\5.3.1\esptool.exe'
if (!(Test-Path -LiteralPath $esp)) { throw "Missing esptool at $esp. Run .\cyberterm.ps1 Init -BuildOnly first." }

$expectedPartition = 'ACE02503447D0F470692E65FA76002F2D77A92DC81CD3813D8AA66718D716DA9'
$stamp = Get-Date -Format 'yyyyMMdd-HHmmss'
$logDir = (New-Item -ItemType Directory -Force -Path ".\.cyberterm\CyberTerm\verification\direct-$stamp").FullName

# Trigger 1200 bps touch when the board is running TinyUSB CDC (no-op if already in bootloader).
$loaderPort = & $Python -B -X utf8 -c @"
import sys, time, serial, serial.tools.list_ports
port = sys.argv[1]
try:
    s = serial.Serial(port, 1200, timeout=0.5)
    s.close()
except serial.SerialException as e:
    if 'PermissionError' in str(e) or '拒绝访问' in str(e):
        sys.exit(f'Port {port} is busy. Close PuTTY or other serial apps first.')
time.sleep(1.5)
ports = [p.device for p in serial.tools.list_ports.comports() if '303A' in (p.hwid or '').upper()]
print(ports[0] if len(ports) == 1 else port)
"@ $Port
if ($LASTEXITCODE) { throw "Failed preparing bootloader port from $Port" }
$loaderPort = ($loaderPort | Select-Object -Last 1).Trim()
Write-Output "Target bootloader port: $loaderPort"

$partFile = Join-Path $logDir 'partitions.bin'
& $esp --chip esp32s3 --port $loaderPort --before no-reset --after no-reset read-flash 0x8000 0xc00 $partFile 2>&1 | Tee-Object -FilePath (Join-Path $logDir 'layout.log')
if ($LASTEXITCODE) {
    # Fallback for boards still running HWCDC where default RTS reset enters bootloader.
    & $esp --chip esp32s3 --port $loaderPort --after no-reset read-flash 0x8000 0xc00 $partFile 2>&1 | Tee-Object -FilePath (Join-Path $logDir 'layout.log')
    if ($LASTEXITCODE) { throw "Failed reading partition table on $loaderPort" }
}
$partHash = (Get-FileHash -Algorithm SHA256 -LiteralPath $partFile).Hash
if ($partHash -ne $expectedPartition) {
    throw "Partition table mismatch ($partHash). Refusing app0 write."
}

$flashLog = Join-Path $logDir 'flash.log'
& $esp --chip esp32s3 --port $loaderPort --before no-reset write-flash 0x10000 $Image 2>&1 | Tee-Object -FilePath $flashLog
if ($LASTEXITCODE) {
    & $esp --chip esp32s3 --port $loaderPort write-flash 0x10000 $Image 2>&1 | Tee-Object -FilePath $flashLog
    if ($LASTEXITCODE) { throw "Flash failed. See $flashLog" }
}
Write-Output "OK: Verified app0 write on $loaderPort (NVS preserved). Logs: $logDir"
