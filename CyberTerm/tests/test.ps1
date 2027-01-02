param(
    [string]$Python='python.exe',
    [string]$Case='',
    [ValidateSet('Mono','4.2C')][string[]]$Boards=@('Mono'),
    [switch]$Strict
)
$ErrorActionPreference='Stop'
$root=(Resolve-Path "$PSScriptRoot\..\..").Path
$bin="$root\.cyberterm\build\CyberTerm-host"
New-Item -ItemType Directory -Path $bin -Force | Out-Null
if (!(Get-Command gcc.exe -ErrorAction SilentlyContinue) -or !(Get-Command g++.exe -ErrorAction SilentlyContinue)) {
    throw 'Install MSYS2 UCRT64 GCC or set CYBERTERM_MINGW_BIN, then run cyberterm.ps1 Test'
}
$savedGccTemp=@{}
# MinGW expands relative temp paths and can misread non-ASCII drive paths.
$tempDir=(New-Item -ItemType Directory -Force -Path "$root\.cyberterm\tmp").FullName
$markerFile = Join-Path $tempDir '.tmp-subst-marker'
if (!(Test-Path -LiteralPath $markerFile)) {
    [guid]::NewGuid().ToString('N') | Set-Content -LiteralPath $markerFile -NoNewline -Encoding ascii
}
$marker = (Get-Content -LiteralPath $markerFile -Raw).Trim()
$drive = $null
$ownsDrive = $false
$freeDrive = $null
foreach ($code in 90..68) {
    $cand = "$([char]$code):"
    if (Test-Path "$cand\") {
        $candMarker = "$cand\.tmp-subst-marker"
        if (!$drive -and (Test-Path -LiteralPath $candMarker) -and ((Get-Content -LiteralPath $candMarker -Raw -ErrorAction SilentlyContinue).Trim() -eq $marker)) {
            $drive = $cand
        }
    } elseif (!$freeDrive) {
        $freeDrive = $cand
    }
}
$subst="$env:SystemRoot\System32\subst.exe"
if (!$drive) {
    if (!$freeDrive) { throw 'No free drive letter for MinGW temporary files' }
    $drive = $freeDrive
    & $subst $drive $tempDir
    if ($LASTEXITCODE) { throw "Cannot map $drive" }
    $ownsDrive = $true
}
$pushed=$false
try {
    Push-Location $bin
    $pushed=$true
    foreach ($key in 'TMPDIR','TEMP','TMP') {
        $savedGccTemp[$key]=[Environment]::GetEnvironmentVariable($key)
        [Environment]::SetEnvironmentVariable($key,"$drive\")
    }
    $runCore = $Strict -or !$Case
    if ($runCore) {
        if ($Strict) {
            foreach ($flags in @('', '-DCT_RLCD_MONO=0', '-DCT_RLCD_42C=2', '-DCT_RLCD_MONO=1 -DCT_RLCD_42C=1')) {
                $defines=@($flags.Split(' ',[StringSplitOptions]::RemoveEmptyEntries))
                $errors = '#include "src/config/Board.h"' | & g++.exe -std=c++17 -x c++ -fsyntax-only '-I../../../CyberTerm/firmware/CyberTerm' @defines - 2>&1
                if (!$LASTEXITCODE -or "$errors" -notmatch 'error: #error') { throw "Missing board guard: $flags / $errors" }
            }
            Write-Output 'PASS missing, invalid and conflicting hardware targets rejected'
        }
        & $Python -B -X utf8 "$PSScriptRoot\host_build.py" core --host-dir "$bin"
        if ($LASTEXITCODE) { throw 'Core host test build failed' }
        & .\console_test.exe
        if ($LASTEXITCODE) { throw 'Console test failed' }
        & .\st7306_test.exe
        if ($LASTEXITCODE) { throw 'ST7306 test failed' }
    }
    $targetBoards = if ($Strict) { @('Mono','4.2C') } else { $Boards }
    $variants = if ($Strict) {
        'standard,none,scp,all,sensor'
    } elseif ($Case -match '^env(\.|$)' -or ($Case -match '^m4\.' -and $Case -ne 'm4.closed')) {
        'sensor'
    } else {
        'standard'
    }
    $i18nDone = $false
    foreach ($b in $targetBoards) {
        Write-Output "Command regression [$b] ($variants)"
        & "$PSScriptRoot\commands\test.ps1" -Python $Python -Case $Case -Board $b -Variants $variants -SkipI18n:($i18nDone -or (!$Strict -and [bool]$Case))
        $i18nDone = $true
    }
} finally {
    foreach ($key in $savedGccTemp.Keys) {
        [Environment]::SetEnvironmentVariable($key,$savedGccTemp[$key])
    }
    if ($pushed) { Pop-Location }
    if ($ownsDrive) { & $subst $drive /D }
}
