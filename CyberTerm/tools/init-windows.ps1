#requires -Version 7.0
[CmdletBinding()]
param([string]$Python,[switch]$WithX5,[switch]$BuildOnly)
$ErrorActionPreference='Stop'
if (!$IsWindows -or ![Environment]::Is64BitOperatingSystem) { throw 'Windows x64 required' }
if ($BuildOnly -and $WithX5) { throw 'Choose -BuildOnly or -WithX5' }
$root=(Resolve-Path "$PSScriptRoot\..\..").Path
$vendor='ESP32-S3-RLCD-4.2'
$rev='f7ba4c49773d4a285491916a797783b82cb8ef6f'
$cliHash='C757F5143104FE1997DDD5C09B258C207352C9C556E4C0327963F921D00FECE4'
function Confirm-CtHash([string]$File,[string]$Hash) {
    if ((Get-FileHash -LiteralPath $File -Algorithm SHA256).Hash -ne $Hash) {
        throw "SHA-256 mismatch. Inspect the existing file before retrying: $File"
    }
}
function Initialize-CtSshClient {
    $name='LibSSH_ESP32-5.10.0'
    $archive="downloads\$name.zip"
    $sha='E1B6AB338FF2087AB4427363350849416C371F90AE675D1304C6B78721E5B9E3'
    if (!(Test-Path -LiteralPath $archive)) {
        & "$env:SystemRoot\System32\curl.exe" -fsSL --retry 3 --connect-timeout 20 "https://downloads.arduino.cc/libraries/github.com/ewpa/$name.zip" -o "$archive.part"
        if ($LASTEXITCODE) { throw 'LibSSH-ESP32 download failed' }
        Confirm-CtHash "$archive.part" $sha
        Move-Item -LiteralPath "$archive.part" -Destination $archive
    }
    Confirm-CtHash $archive $sha
    # Prepare only the client in a separate directory. Keep the verified ZIP pristine.
    $dir="libraries\ssh-client\$name"
    if (!(Test-Path -LiteralPath "$dir\client.ready")) {
        Expand-Archive -LiteralPath $archive -DestinationPath 'libraries\ssh-client' -Force
        foreach ($file in 'server.c','bind.c','bind_config.c','scp.c') {
            Move-Item -LiteralPath "$dir\src\$file" -Destination "$dir\$file.disabled" -Force
        }
        foreach ($file in 'libssh_esp32_config.h','libssh\libssh_esp32_config.h') {
            $path="$dir\src\$file"
            $config=Get-Content -LiteralPath $path -Raw
            foreach ($flag in 'WITH_SERVER','DEBUG_CALLTRACE') {
                if (!$config.Contains("#define $flag 1")) { throw "Unknown SSH configuration $flag" }
                $config=$config.Replace("#define $flag 1","#undef $flag")
            }
            Set-Content -LiteralPath $path -Value $config -NoNewline -Encoding utf8NoBOM
        }
        Set-Content -LiteralPath "$dir\client.ready" -Value $sha -Encoding ascii
    }
    if (!(Select-String -LiteralPath "$dir\library.properties" -Pattern '^version=5\.10\.0$' -Quiet)) {
        throw 'Unexpected LibSSH-ESP32 version'
    }
}
function Initialize-CtArmTool {
    $exe='tools\esptool-linux-aarch64\esptool'
    $binHash='78DB2803F59F355E396339A928ACB63A9060B3AAEA7612B23F7B6AFF3F6A8891'
    $name='esptool-v5.3.1-linux-aarch64.tar.gz'
    $archive="downloads\$name"
    $hash='DD2613CDC8E73D1200A3DAFF2025FF51DAA5BBDB3A352FE35D6B7377891AECC8'
    if (!(Test-Path -LiteralPath $exe)) {
        if (!(Test-Path -LiteralPath $archive)) {
            & "$env:SystemRoot\System32\curl.exe" -fsSL --retry 3 --connect-timeout 20 "https://github.com/espressif/esptool/releases/download/v5.3.1/$name" -o "$archive.part"
            if ($LASTEXITCODE) { throw 'X5 tool download failed' }
            Confirm-CtHash "$archive.part" $hash
            Move-Item -LiteralPath "$archive.part" -Destination $archive
        }
        Confirm-CtHash $archive $hash
        & "$env:SystemRoot\System32\tar.exe" -xf $archive -C tools esptool-linux-aarch64/esptool
        if ($LASTEXITCODE) { throw 'X5 tool extraction failed' }
    }
    Confirm-CtHash $exe $binHash
    Write-Output "OK $exe (local verification copy only)"
}
$localHome=Join-Path $root '.cyberterm'
New-Item -ItemType Directory -Force -Path $localHome | Out-Null
Push-Location $localHome
try {
    if (!$Python) { $Python='python.exe' }
    & $Python -c 'import sys,sysconfig; sys.exit(0 if sys.version_info >= (3,10) and sysconfig.get_platform()=="win-amd64" else "Use native Windows x64 Python 3.10+")'
    if ($LASTEXITCODE) { throw 'Use -Python with an installed Python 3.12 x64 executable' }
    foreach ($dir in 'tools','downloads','data','build','libraries') {
        if (!(Test-Path -LiteralPath $dir)) { New-Item -ItemType Directory -Path $dir | Out-Null }
    }
    if (!(Test-Path -LiteralPath $vendor)) {
        & git -c core.autocrlf=false clone --no-checkout "https://github.com/waveshareteam/$vendor.git" $vendor
        if ($LASTEXITCODE) { throw 'Waveshare clone failed' }
        & git -C $vendor -c core.autocrlf=false checkout --detach $rev
        if ($LASTEXITCODE) { throw 'Pinned Waveshare checkout failed' }
    }
    if (Test-Path -LiteralPath "$vendor\.git") {
        $head=& git -C $vendor rev-parse HEAD
        if ($LASTEXITCODE -or $head -ne $rev) { throw "Existing vendor checkout differs. Expected $rev. No files reset." }
    }
    $meta="$vendor\.github\product.json"
    $lib="$vendor\examples\arduino\libraries\U8g2\library.properties"
    if (!(Test-Path -LiteralPath $meta) -or !(Test-Path -LiteralPath $lib)) { throw 'Incomplete or nested vendor directory' }
    if ((Get-Content $meta -Raw | ConvertFrom-Json).arduino.core -ne '3.3.12' -or
        !(Select-String -LiteralPath $lib -Pattern '^version=2\.36\.18$' -Quiet)) { throw 'Unexpected ESP32 or U8g2 version' }
    $cli='tools\arduino-cli.exe'
    if (Test-Path -LiteralPath $cli) { Confirm-CtHash $cli $cliHash }
    Initialize-CtSshClient
    & "$root\rlcd.ps1" -Setup
    Confirm-CtHash $cli $cliHash
    if (!$BuildOnly) {
        $venv=Join-Path $localHome 'tools\ct-venv'
        $local="$venv\Scripts\python.exe"
        if (!(Test-Path -LiteralPath $local)) {
            if (Test-Path -LiteralPath "$venv\bin\python.exe") { throw 'Unexpected MSYS2 venv. Move tools\ct-venv aside and select native Windows Python.' }
            & $Python -m venv $venv
            if ($LASTEXITCODE) { throw 'Could not create local venv' }
        }
        & $local -m pip install --disable-pip-version-check --cache-dir "$localHome\downloads\pip" --only-binary=:all: -r "$PSScriptRoot\requirements-windows.txt"
        if ($LASTEXITCODE) { throw 'Windows tool dependencies failed to install' }
        & $local -c 'import serial, paramiko, PIL'
        if ($LASTEXITCODE) { throw 'Dependency check failed' }
        Set-Content -LiteralPath "$venv\ready" -Value 'CyberTerm Windows' -Encoding ascii
        $Python=$local
    }
    if ($WithX5) { Initialize-CtArmTool }
    & $Python -B -X utf8 "$PSScriptRoot\features.py" --init
    if ($LASTEXITCODE) { throw 'Feature configuration initialization failed' }
    & $Python -B -X utf8 "$PSScriptRoot\ct.py" doctor
    if ($LASTEXITCODE) { throw 'Local file check failed' }
    Write-Output 'Next: .\cyberterm.ps1 Build (no board required)'
} finally {
    Pop-Location
}
