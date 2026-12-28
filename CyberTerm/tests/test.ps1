param([string]$Python='python.exe',[string]$Case)
$ErrorActionPreference='Stop'
$root=(Resolve-Path "$PSScriptRoot\..\..").Path
$src="$root\CyberTerm\firmware\CyberTerm\src\vterm"
$bin="$root\.cyberterm\build\CyberTerm-host"
New-Item -ItemType Directory -Path $bin -Force | Out-Null
if (!(Get-Command gcc.exe -ErrorAction SilentlyContinue) -or !(Get-Command g++.exe -ErrorAction SilentlyContinue)) {
    throw 'Install MSYS2 UCRT64 GCC or set CYBERTERM_MINGW_BIN, then run cyberterm.ps1 Test'
}
$savedGccTemp=@{}
# MinGW expands relative temp paths and can misread non-ASCII drive paths.
$tempDir=(New-Item -ItemType Directory -Force -Path "$root\.cyberterm\tmp").FullName
$drive=90..68 | ForEach-Object { "$([char]$_):" } | Where-Object { !(Test-Path "$_\") } | Select-Object -First 1
if (!$drive) { throw 'No free drive letter for MinGW temporary files' }
$subst="$env:SystemRoot\System32\subst.exe"
& $subst $drive $tempDir
if ($LASTEXITCODE) { throw "Cannot map $drive" }
$pushed=$false
try {
    Push-Location $bin
    $pushed=$true
    foreach ($key in 'TMPDIR','TEMP','TMP') {
        $savedGccTemp[$key]=[Environment]::GetEnvironmentVariable($key)
        [Environment]::SetEnvironmentVariable($key,"$drive\")
    }
    $sources=(Get-ChildItem "$src\*.c").FullName
    foreach ($flags in @('', '-DCT_RLCD_MONO=0', '-DCT_RLCD_42C=2', '-DCT_RLCD_MONO=1 -DCT_RLCD_42C=1')) {
        $defines=@($flags.Split(' ',[StringSplitOptions]::RemoveEmptyEntries))
        $errors = '#include "src/config/Board.h"' | & g++.exe -std=c++17 -x c++ -fsyntax-only '-I../../../CyberTerm/firmware/CyberTerm' @defines - 2>&1
        if (!$LASTEXITCODE -or "$errors" -notmatch 'error: #error') { throw "Missing board guard: $flags / $errors" }
    }
    Write-Output 'PASS missing, invalid and conflicting hardware targets rejected'
    & gcc.exe -std=gnu99 -Wno-attributes -O2 -c @sources
    if ($LASTEXITCODE) { throw 'C compilation failed' }
    $objects=$sources | ForEach-Object { [IO.Path]::GetFileNameWithoutExtension($_)+'.o' }
    & g++.exe -std=c++17 -O2 -DCT_RLCD_MONO=1 "$PSScriptRoot\console_test.cpp" @objects -o console_test.exe
    if ($LASTEXITCODE) { throw 'Test build failed' }
    & .\console_test.exe
    if ($LASTEXITCODE) { throw 'Test failed' }
    & g++.exe -std=c++17 -O2 -DCT_RLCD_42C=1 "$PSScriptRoot\st7306_test.cpp" @objects -o st7306_test.exe
    if ($LASTEXITCODE) { throw 'ST7306 test build failed' }
    & .\st7306_test.exe
    if ($LASTEXITCODE) { throw 'ST7306 test failed' }
    foreach ($target in '-DCT_RLCD_MONO=1','-DCT_RLCD_42C=1') {
        Write-Output "Command regression $target"
        & "$PSScriptRoot\commands\test.ps1" -Python $Python -Case $Case -Objects $objects -TargetFlag $target
    }
} finally {
    foreach ($key in $savedGccTemp.Keys) {
        [Environment]::SetEnvironmentVariable($key,$savedGccTemp[$key])
    }
    if ($pushed) { Pop-Location }
    & $subst $drive /D
}
