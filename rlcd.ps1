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
    [ValidateSet('Client','Empty','Probe', IgnoreCase=$false)][string]$SshStudy='Client',
    [string[]]$FeatureOverride,
    [ValidateSet('Mono','4.2C')][string]$TargetBoard='Mono',
    [ValidateRange(1,64)][int]$Jobs = 0
)
$ErrorActionPreference = "Stop"
if ($SshStudy -ne 'Client' -and ($Flash -or $Monitor -or $ReadSeconds -or $Setup -or $Check -or $Report -or
    (Split-Path $Sketch -Leaf) -ne 'CyberTerm')) { throw 'SSH study requires offline CyberTerm compilation' }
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
# Per-board lock so Mono and 4.2C can compile in parallel without colliding.
$buildLock=$null
try {
if ((Split-Path $Sketch.TrimEnd('/','\') -Leaf) -in 'CyberTerm','CyberTerm.ino') {
    New-Item -ItemType Directory -Path $localHome -Force | Out-Null
    $lockName = if ($SshStudy -ne 'Client') { "build-$TargetBoard-$SshStudy.lock" } else { "build-$TargetBoard.lock" }
    $buildLock=[IO.File]::Open((Join-Path $localHome $lockName),'OpenOrCreate','ReadWrite','None')
}
# Keep all compiler and linker paths ASCII, reusing an existing subst drive for this workspace when present.
New-Item -ItemType Directory -Path $localHome -Force | Out-Null
$substMarkerFile = Join-Path $localHome '.subst-marker'
if (!(Test-Path -LiteralPath $substMarkerFile)) {
    [guid]::NewGuid().ToString('N') | Set-Content -LiteralPath $substMarkerFile -NoNewline -Encoding ascii
}
$substMarker = (Get-Content -LiteralPath $substMarkerFile -Raw).Trim()
$drive = $null
$ownsDrive = $false
$freeDrive = $null
foreach ($code in 90..68) {
    $cand = "$([char]$code):"
    if (Test-Path "$cand\") {
        $candMarker = "$cand\.cyberterm\.subst-marker"
        if (!$drive -and (Test-Path -LiteralPath $candMarker) -and ((Get-Content -LiteralPath $candMarker -Raw -ErrorAction SilentlyContinue).Trim() -eq $substMarker)) {
            $drive = $cand
        }
    } elseif (!$freeDrive) {
        $freeDrive = $cand
    }
}
$subst = "$env:SystemRoot\System32\subst.exe"
if (!$drive) {
    if (!$freeDrive) { throw "No free drive letter" }
    $drive = $freeDrive
    & $subst $drive $PSScriptRoot
    if ($LASTEXITCODE) { throw "Cannot map $drive" }
    $ownsDrive = $true
}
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
    $isCT=(Split-Path $Sketch -Leaf) -eq 'CyberTerm'
    if ($isCT) {
        if (!$buildLock -or $Flash) { throw 'Use the CyberTerm build entry point' }
        $py = Join-Path $PSScriptRoot '.cyberterm/tools/ct-venv/Scripts/python.exe'
        if (!(Test-Path -LiteralPath $py)) { $py = 'python.exe' }
        $firmware=Join-Path $PSScriptRoot 'CyberTerm/tools/firmware.py'
        $target=& $py -B -X utf8 $firmware config $TargetBoard | ConvertFrom-Json
        if ($LASTEXITCODE -or !$target.directory) { throw 'Unknown board' }
        $build=Join-Path $root "build/$($target.directory)"
        $fqbn=$target.fqbn
        $profileTool=Join-Path $PSScriptRoot 'CyberTerm/tools/ssh_profile.py'
        if ($SshStudy -eq 'Client') {
            $manifest=Join-Path $build 'manifest.json'
            if (Test-Path -LiteralPath $manifest) { Remove-Item -LiteralPath $manifest }
        }
    }
    $jobCount = if ($Jobs -gt 0) { $Jobs } else { [Math]::Max(8, [Environment]::ProcessorCount) }
    $options = @("compile","--fqbn",$fqbn,"--build-path",$build,"--jobs","$jobCount")
    if ($isCT) {
        # Remove any legacy shared FeatureResolved.h so per-board gen/ always wins.
        $legacyResolved = Join-Path $PSScriptRoot 'CyberTerm\firmware\CyberTerm\src\config\FeatureResolved.h'
        if (Test-Path -LiteralPath $legacyResolved) {
            Remove-Item -LiteralPath $legacyResolved -ErrorAction SilentlyContinue
        }
        # First resolve into a temp path to determine sshMode, then write into final per-board gen/ without touching mtime if unchanged.
        $featBaseArgs = @('-B', '-X', 'utf8', (Join-Path $PSScriptRoot 'CyberTerm\tools\features.py'), '--resolve')
        if ($DefaultFeatures) { $featBaseArgs += '--use-defaults' }
        foreach ($ov in $FeatureOverride) {
            if ($ov) { $featBaseArgs += @('--override', $ov) }
        }
        $probeHeader = Join-Path $root "gen/$($target.directory)/FeatureResolved.h"
        & $py @featBaseArgs --output $probeHeader
        if ($LASTEXITCODE) {
            Remove-Item -LiteralPath $probeHeader -ErrorAction SilentlyContinue
            throw 'Feature configuration resolution failed'
        }
        $sshMode = $SshStudy
        if ($SshStudy -eq 'Client' -and (Select-String -LiteralPath $probeHeader -Pattern '^\s*#define\s+CT_FEATURE_SSHD\s+1\b' -Quiet)) {
            $sshMode = 'Server'
        }
        $spec=& $py -B -X utf8 $profileTool select $sshMode $TargetBoard | ConvertFrom-Json
        if ($LASTEXITCODE -or !$spec.library -or !$spec.directory) { throw 'Invalid SSH profile' }
        $ssh=Join-Path $root $spec.library
        $build=Join-Path $root "build/$($spec.directory)"
        $options[4]=$build
        # Keep generated headers outside arduino-cli --build-path so cache resets never wipe them.
        $genDir = Join-Path $root "gen/$($spec.directory)"
        New-Item -ItemType Directory -Path $genDir -Force | Out-Null
        $resolvedHeader = Join-Path $genDir 'FeatureResolved.h'
        if ($resolvedHeader -ne $probeHeader) {
            & $py @featBaseArgs --output $resolvedHeader
            if ($LASTEXITCODE) { throw 'Feature configuration resolution failed' }
        }
        if ($spec.study -and (Test-Path "$build/study.json")) { Remove-Item -LiteralPath "$build/study.json" }
        $revision=& git -C $PSScriptRoot rev-parse HEAD
        $gitDirty=1
        if ($LASTEXITCODE -or !$revision) { $revision='unknown' }
        else {
            $changes=@(& git -C $PSScriptRoot status --porcelain)
            if (!$LASTEXITCODE -and !$changes.Count) { $gitDirty=0 }
        }
        $gitHash=$revision.Substring(0,7)
        # Keep Git revision/dirty out of global compiler.cpp.extra_flags so arduino-cli keeps full incremental cache across commits.
        $buildInfoPath = Join-Path $genDir 'BuildInfo.h'
        $buildInfoContent = "// Auto-generated by rlcd.ps1. Do not commit.`n#pragma once`n#define CT_GIT_HASH $gitHash`n#define CT_GIT_REV $revision`n#define CT_GIT_DIRTY $gitDirty`n"
        $oldBuildInfo = if (Test-Path -LiteralPath $buildInfoPath) { [IO.File]::ReadAllText($buildInfoPath) } else { $null }
        if ($oldBuildInfo -ne $buildInfoContent) {
            [IO.File]::WriteAllText($buildInfoPath, $buildInfoContent, [Text.UTF8Encoding]::new($false))
        }
        $genInclude = "$drive/.cyberterm/gen/$($spec.directory)"
        $flags="-DCT_USE_RESOLVED_FEATURES=1 -DCT_USE_BUILD_INFO=1 -D$($target.flag)=1 -I$genInclude"
        if ($spec.study) {
            $flags+=" -DCT_SSH_STUDY=1 -I$drive/CyberTerm/experiments/ssh-reuse"
            if ($SshStudy -eq 'Probe') { $options += @('--build-property','compiler.c.elf.extra_flags=-u ct_ssh_probe') }
        }
        $options += @('--library',$ssh,'--build-property',"upload.maximum_size=$($target.capacity)",'--build-property',"compiler.cpp.extra_flags=$flags")
    }
    if ($Flash) { $options += @("--upload","--port",$Port) }
    $logPath = Join-Path $localHome $(if ($Flash) { 'flash.log' } elseif ($isCT) { "build-$TargetBoard.log" } else { 'build.log' })
    & $cli @options $Sketch 2>&1 | Tee-Object -FilePath $logPath
    if ($LASTEXITCODE) { throw "Arduino CLI failed ($LASTEXITCODE)" }
    if ($isCT -and !$Flash) {
        Copy-Item -LiteralPath $logPath -Destination (Join-Path $localHome 'build.log') -Force -ErrorAction SilentlyContinue
    }
    if ($isCT) {
        if ($spec.study) {
            & $py -B -X utf8 $profileTool record $SshStudy $TargetBoard
            if ($LASTEXITCODE) { throw 'SSH study validation failed' }
            return
        }
        $cliVersion=& $cli version
        if ($LASTEXITCODE) { throw 'Missing CLI version' }
        & $py -B -X utf8 $firmware seal $TargetBoard --cli "$cliVersion"
        if ($LASTEXITCODE) { throw 'Candidate validation failed' }
    }
    if ($Flash) { Show-RlcdUpload $logPath; Start-Sleep -Seconds 2 }
    if ($ReadSeconds) { Read-RlcdSerial }
    if ($Monitor) { & $cli monitor -p $Port --config baudrate=115200 }
} finally {
    if ($ownsDrive) { & $subst $drive /D }
    foreach ($key in $previous.Keys) {
        if ($null -eq $previous[$key]) { Remove-Item -LiteralPath "Env:$key" -ErrorAction SilentlyContinue }
        else { [Environment]::SetEnvironmentVariable($key, $previous[$key]) }
    }
}
} finally {
    if ($buildLock) { $buildLock.Dispose() }
}
