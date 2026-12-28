# Safe PC-direct app0 flasher for ESP32-S3-RLCD-4.2 monochrome boards.
# Supports both TinyUSB CDC (1200 bps touch to ROM bootloader) and HWCDC ports.
param(
    [Parameter(Mandatory)][string]$Port,
    [Parameter(Mandatory)][string]$Python,
    [ValidateSet('Mono')][string]$Board
)
$ErrorActionPreference = 'Stop'
if ($Board -ne 'Mono') { throw 'Explicit -Board Mono required' }
if ($Port -notmatch '^COM[0-9]+$') { throw 'Expected a COM port' }
$Image = Join-Path $PSScriptRoot '../../.cyberterm/build/CyberTerm/CyberTerm.ino.bin'
$expectedImage = & $Python -B -X utf8 "$PSScriptRoot/firmware.py" direct Mono
if ($LASTEXITCODE -or $expectedImage -notmatch '^[a-f0-9]{64}$') { throw 'Unverified Mono image' }
$registration = Join-Path $PSScriptRoot '../../.cyberterm/mono-usb.txt'
if (!(Test-Path -LiteralPath $registration)) { throw 'Missing private Mono USB registration' }
function Get-VerifiedMonoPort([string]$Requested) {
    $result = & $Python -B -X utf8 -c @"
import sys, serial.tools.list_ports
sys.path.insert(0,sys.argv[3])
from pathlib import Path
from firmware import mono_port
print(mono_port(serial.tools.list_ports.comports(), Path(sys.argv[1]).read_text(encoding='utf-8-sig').strip(), sys.argv[2]))
"@ $registration "port:$Requested" $PSScriptRoot
    if ($LASTEXITCODE -or $result -notmatch '^COM[0-9]+$') { throw 'Cannot bind the registered Mono device' }
    return $result
}
$esp = '.\.cyberterm\data\packages\esp32\tools\esptool_py\5.3.1\esptool.exe'
if (!(Test-Path -LiteralPath $esp)) { throw "Missing esptool at $esp. Run .\cyberterm.ps1 Init -BuildOnly first." }

$expectedPartition = 'ACE02503447D0F470692E65FA76002F2D77A92DC81CD3813D8AA66718D716DA9'
$stamp = Get-Date -Format 'yyyyMMdd-HHmmss'
$logDir = (New-Item -ItemType Directory -Force -Path ".\.cyberterm\CyberTerm\verification\direct-$stamp").FullName

# Trigger 1200 bps touch when the board is running TinyUSB CDC (no-op if already in bootloader).
$Port = Get-VerifiedMonoPort $Port
& $Python -B -X utf8 -c @"
import sys, time, serial, serial.tools.list_ports
port = sys.argv[1]
try:
    s = serial.Serial(port, 1200, timeout=0.5)
    s.close()
except serial.SerialException as e:
    sys.exit('Cannot open the selected port')
time.sleep(1.5)
"@ $Port
if ($LASTEXITCODE) { throw "Failed preparing bootloader port from $Port" }
$loaderPort = Get-VerifiedMonoPort ''
Write-Output "Target bootloader port: $loaderPort"

$partFile = Join-Path $logDir 'partitions.bin'
& $esp --chip esp32s3 --port $loaderPort --before no-reset --after no-reset read-flash 0x8000 0xc00 $partFile 2>&1 | Tee-Object -FilePath (Join-Path $logDir 'layout.log')
if ($LASTEXITCODE) {
    # Fallback for boards still running HWCDC where default RTS reset enters bootloader.
    if ((Get-VerifiedMonoPort $loaderPort) -ne $loaderPort) { throw 'Device identity changed' }
    & $esp --chip esp32s3 --port $loaderPort --after no-reset read-flash 0x8000 0xc00 $partFile 2>&1 | Tee-Object -FilePath (Join-Path $logDir 'layout.log')
    if ($LASTEXITCODE) { throw "Failed reading partition table on $loaderPort" }
}
$partHash = (Get-FileHash -Algorithm SHA256 -LiteralPath $partFile).Hash
if ($partHash -ne $expectedPartition) {
    throw "Partition table mismatch ($partHash). Refusing app0 write."
}

if ((Get-VerifiedMonoPort $loaderPort) -ne $loaderPort -or
    (Get-FileHash -LiteralPath $Image -Algorithm SHA256).Hash -ne $expectedImage) {
    throw 'Device or image changed after partition check'
}
$flashLog = Join-Path $logDir 'flash.log'
& $esp --chip esp32s3 --port $loaderPort --before no-reset write-flash 0x10000 $Image 2>&1 | Tee-Object -FilePath $flashLog
if ($LASTEXITCODE -or !(Select-String -LiteralPath $flashLog -Pattern 'Hash of data verified|at 0x00010000 verified' -Quiet)) {
    throw "Write failed or verification missing. Re-check the device before retrying. Logs: $logDir"
}
Write-Output "OK: Verified app0 write on $loaderPort (NVS preserved). Logs: $logDir"
