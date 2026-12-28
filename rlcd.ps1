param(
    [string]$Sketch = "10_U8G2_Test",
    [string]$Port,
    [switch]$Setup,
    [switch]$Check,
    [string]$Report,
    [ValidateRange(0,3600)][int]$ReadSeconds = 0,
    [switch]$Flash,
    [switch]$Monitor,
    [switch]$DefaultFeatures,
    [string[]]$FeatureOverride,
    [ValidateSet('Mono','4.2C')][string]$TargetBoard='Mono'
)
$ErrorActionPreference = "Stop"
$tricolor = $TargetBoard -eq '4.2C'
if (($Flash -or $Monitor -or $ReadSeconds) -and
    ((Split-Path $Sketch.TrimEnd('/','\') -Leaf) -in 'CyberTerm','CyberTerm.ino')) {
    throw 'Use the guarded CyberTerm entry point for device operations'
}
if ($tricolor -and ($Flash -or $Monitor -or $ReadSeconds -or $Setup -or $Check -or $Report -or
                    (Split-Path $Sketch -Leaf) -ne 'CyberTerm')) {
    throw 'RLCD-4.2C supports offline CyberTerm compilation only'
}
$localHome=Join-Path $PSScriptRoot '.cyberterm'
function Show-RlcdUpload([string]$Path) {
    $log = Get-Content -LiteralPath $Path -Raw
    # esptool 5 can verify unchanged images and verify a group of sectors once.
    if ($log -match 'fast reflashing|No changed sectors found') {
        $parts = @([regex]::Split($log,"(?m)^Writing '") | Select-Object -Skip 1)
        $app = $parts | Where-Object { $_ -match "^.*' at 0x00010000\." } | Select-Object -Last 1
        $bad = @($parts | Where-Object { $_ -notmatch 'Hash of data verified|at 0x[0-9a-f]+ verified\.' })
        if (!$app -or $bad.Count -or $log -match 'fatal error|Failed uploading' -or $log -notmatch 'Hard resetting') {
            throw "Incomplete incremental upload evidence. Check $Path"
        }
        $total=0
        foreach($chunk in [regex]::Matches($app,'Wrote (\d+) bytes[^\r\n]+')){
            $total+=[int]$chunk.Groups[1].Value
            Write-Output $chunk.Value
        }
        Write-Output "App: $total bytes rewritten. Verified $($parts.Count) images."
        return
    }
    $writes = [regex]::Matches($log, 'Wrote (\d+) bytes[^\r\n]*?at (0x[\da-fA-F]+) in ([\d.]+) seconds \(([\d.]+) kbit/s\)')
    $verified = [regex]::Matches($log, 'Hash of data verified').Count
    $app = $writes | Where-Object { [Convert]::ToInt64($_.Groups[2].Value,16) -eq 65536 } | Select-Object -Last 1
    if (!$app -or $verified -ne $writes.Count -or $log -match 'fatal error|Failed uploading') {
        throw "Incomplete upload evidence. Check $Path"
    }
    Write-Output "App $($app.Groups[1].Value) bytes, $($app.Groups[3].Value) s, $($app.Groups[4].Value) kbit/s. Verified $verified writes."
}
function Get-RlcdPorts {
    Get-CimInstance Win32_SerialPort | Where-Object PNPDeviceID -like 'USB\VID_303A&PID_1001*' | Select-Object -ExpandProperty DeviceID
}
if ($Report) { Show-RlcdUpload $Report; return }
if ($Setup -or $Check) {
    if ($Flash -or $Monitor -or $ReadSeconds) { throw "Run setup/check separately from device actions." }
}
if ($Flash -or $Monitor -or $ReadSeconds) {
    $ports = @(Get-RlcdPorts)
    if (!$Port -and $ports.Count -eq 1) { $Port = $ports[0] }
    if (!$Port -or $Port -notin $ports) { throw "Specify one connected Espressif USB port using -Port. Found: $ports" }
    Write-Output "USB Serial/JTAG $Port"
}
function Read-RlcdSerial {
    $serial = [System.IO.Ports.SerialPort]::new($Port,115200)
    try {
        $serial.DtrEnable = $true
        $serial.Open()
        $clock = [Diagnostics.Stopwatch]::StartNew()
        $buffer = [Text.StringBuilder]::new()
        while ($clock.Elapsed.TotalSeconds -lt $ReadSeconds) {
            Start-Sleep -Milliseconds 100
            [void]$buffer.Append($serial.ReadExisting())
        }
        $buffer.ToString() | Tee-Object -FilePath "$localHome\monitor.log"
    } finally { $serial.Dispose() }
}
if ($ReadSeconds -and !$Flash -and !$Monitor) { Read-RlcdSerial; return }
# Keep all compiler and linker paths ASCII, including paths inside response files.
$drive = 90..68 | ForEach-Object { "$([char]$_):" } | Where-Object { !(Test-Path "$_\") } | Select-Object -First 1
if (!$drive) { throw "No free drive letter" }
$subst = "$env:SystemRoot\System32\subst.exe"
& $subst $drive $PSScriptRoot
if ($LASTEXITCODE) { throw "Cannot map $drive" }
$previous = @{}
foreach ($key in 'ARDUINO_DIRECTORIES_DATA','ARDUINO_DIRECTORIES_DOWNLOADS','ARDUINO_DIRECTORIES_USER','ARDUINO_BOARD_MANAGER_ADDITIONAL_URLS','ARDUINO_NETWORK_CONNECTION_TIMEOUT','ARDUINO_BUILD_CACHE_PATH','TEMP','TMP','TMPDIR') {
    $previous[$key] = [Environment]::GetEnvironmentVariable($key)
}
try {
    $root = "$drive\.cyberterm\"
    $env:ARDUINO_BUILD_CACHE_PATH = Join-Path $root 'build\arduino-cache'
    $env:TEMP = (New-Item -ItemType Directory -Path "$root\tmp" -Force).FullName
    $env:TMP = $env:TEMP
    $env:TMPDIR = $env:TEMP
    $repo = Join-Path $root "ESP32-S3-RLCD-4.2"
    $board = (Get-Content "$repo\.github\product.json" -Raw | ConvertFrom-Json).arduino
    $cli = Join-Path $root 'tools\arduino-cli.exe'
    $env:ARDUINO_DIRECTORIES_DATA = Join-Path $root 'data'
    $env:ARDUINO_DIRECTORIES_DOWNLOADS = Join-Path $root 'downloads'
    $env:ARDUINO_DIRECTORIES_USER = "$repo\examples\arduino"
    $env:ARDUINO_BOARD_MANAGER_ADDITIONAL_URLS = "https://espressif.github.io/arduino-esp32/package_esp32_index.json"
    $env:ARDUINO_NETWORK_CONNECTION_TIMEOUT = '180s'
    if ($Setup -and !(Test-Path $cli)) {
        $zip = Join-Path $root 'downloads\cli.zip'
        $hash = 'AF2575009A30A0E7963985322857C8EC2439F8ED026C06F293219EE314F99D87'
        if (!(Test-Path $zip) -or (Get-FileHash $zip).Hash -ne $hash) {
            & "$env:SystemRoot\System32\curl.exe" -fsSL --connect-timeout 20 --speed-limit 1 --speed-time 60 --retry 3 'https://downloads.arduino.cc/arduino-cli/arduino-cli_1.6.1_Windows_64bit.zip' -o "$zip.part"
            if ($LASTEXITCODE -or (Get-FileHash "$zip.part").Hash -ne $hash) { throw 'CLI download or checksum failed' }
            Move-Item -LiteralPath "$zip.part" -Destination $zip -Force
        }
        Expand-Archive -LiteralPath $zip -DestinationPath (Split-Path $cli) -Force
    }
    if (!(Test-Path $cli)) { throw 'Run .\rlcd.ps1 -Setup first' }
    $core = "$env:ARDUINO_DIRECTORIES_DATA\packages\esp32\hardware\esp32\$($board.core)\platform.txt"
    if ($Setup -and !(Test-Path $core)) {
        & $cli core update-index
        if ($LASTEXITCODE) { throw 'Index update failed' }
        & $cli core install "esp32:esp32@$($board.core)"
        if ($LASTEXITCODE) { throw 'Core install failed' }
    }
    if ($Setup -or $Check) {
        & $cli version
        if ($LASTEXITCODE -or !(Test-Path $core)) { throw "Missing CLI or ESP32 $($board.core)" }
        if (!(Test-Path "$env:ARDUINO_DIRECTORIES_USER\libraries\U8g2\library.properties")) { throw 'Missing bundled U8g2' }
        Write-Output "ESP32 $($board.core) $($board.fqbn)"
        if ($Check) { Write-Output "Espressif USB ports: $(@(Get-RlcdPorts) -join ', ')" }
        return
    }
    if (!(Test-Path -LiteralPath $Sketch)) {
        $Sketch = "$env:ARDUINO_DIRECTORIES_USER\examples\$Sketch"
    }
    $Sketch = (Resolve-Path -LiteralPath $Sketch).Path.Replace("$PSScriptRoot\","$drive\")
    $fqbn = $board.fqbn
    $build = Join-Path $root "build\$(Split-Path $Sketch -Leaf)"
    if ($tricolor) {
        # Waveshare 4.2C product.json @ da661b2, with CyberTerm TinyUSB CDC.
        $fqbn = 'esp32:esp32:esp32s3:FlashSize=16M,PartitionScheme=app3M_fat9M_16MB,PSRAM=opi,USBMode=default,CDCOnBoot=cdc'
        $build = Join-Path $root 'build\CyberTerm-4.2C'
    }
    if ((Split-Path $Sketch -Leaf) -eq 'CyberTerm') {
        $fqbn = $fqbn -replace 'USBMode=hwcdc', 'USBMode=default'
    }
    $options = @("compile","--fqbn",$fqbn,"--build-path",$build,"--jobs","8")
    if ((Split-Path $Sketch -Leaf) -eq 'CyberTerm') {
        $ssh=Join-Path $root 'libraries\ssh-client\LibSSH_ESP32-5.10.0'
        if (!(Test-Path "$ssh\client.ready")) { throw 'Missing SSH client. Run .\cyberterm.ps1 Init -BuildOnly' }
        $py = Join-Path $PSScriptRoot '.cyberterm\tools\ct-venv\Scripts\python.exe'
        if (!(Test-Path -LiteralPath $py)) { $py = 'python.exe' }
        $featArgs = @('-B', '-X', 'utf8', (Join-Path $PSScriptRoot 'CyberTerm\tools\features.py'), '--resolve')
        if ($DefaultFeatures) { $featArgs += '--use-defaults' }
        foreach ($ov in $FeatureOverride) {
            if ($ov) { $featArgs += @('--override', $ov) }
        }
        $resolvedHeader = Join-Path $PSScriptRoot 'CyberTerm\firmware\CyberTerm\src\config\FeatureResolved.h'
        & $py @featArgs
        if ($LASTEXITCODE) {
            Remove-Item -LiteralPath $resolvedHeader -ErrorAction SilentlyContinue
            throw 'Feature configuration resolution failed'
        }
        $gitHash = 'unknown'
        $gitDirty = 0
        try {
            $h = (& git -C $PSScriptRoot rev-parse --short HEAD 2>$null | Select-Object -First 1)
            if ($LASTEXITCODE -eq 0 -and $h) { $gitHash = $h.Trim() }
            $st = @(& git -C $PSScriptRoot status --porcelain 2>$null)
            if ($LASTEXITCODE -eq 0 -and $st.Count -gt 0) { $gitDirty = 1 }
        } catch {}
        if ($Flash) { throw 'CyberTerm requires app-only flashing through cyberterm.ps1' }
        $boardFlag = if ($tricolor) { ' -DCT_RLCD_42C=1' } else { ' -DCT_RLCD_MONO=1' }
        $options += @('--library',$ssh,'--build-property',"compiler.cpp.extra_flags=-DCT_USE_RESOLVED_FEATURES=1 -DCT_GIT_HASH=$gitHash -DCT_GIT_DIRTY=$gitDirty$boardFlag")
    }
    if ($Flash) { $options += @("--upload","--port",$Port) }
    $logPath = Join-Path $localHome $(if ($Flash) { 'flash.log' } else { 'build.log' })
    & $cli @options $Sketch 2>&1 | Tee-Object -FilePath $logPath
    if ($LASTEXITCODE) { throw "Arduino CLI failed ($LASTEXITCODE)" }
    if ($Flash) { Show-RlcdUpload $logPath; Start-Sleep -Seconds 2 }
    if ($ReadSeconds) { Read-RlcdSerial }
    if ($Monitor) { & $cli monitor -p $Port --config baudrate=115200 }
} finally {
    & $subst $drive /D
    foreach ($key in $previous.Keys) {
        if ($null -eq $previous[$key]) { Remove-Item -LiteralPath "Env:$key" -ErrorAction SilentlyContinue }
        else { [Environment]::SetEnvironmentVariable($key, $previous[$key]) }
    }
}
