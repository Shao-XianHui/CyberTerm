# Invoked from the host build directory. Builds incrementally in parallel per board.
param(
    [string]$Python='python.exe',
    [string]$Case='',
    [ValidateSet('Mono','4.2C')][string]$Board='Mono',
    [string]$Variants='standard',
    [switch]$SkipI18n
)
$ErrorActionPreference='Stop'
$root=(Resolve-Path "$PSScriptRoot\..\..\..").Path
$tests="$root\CyberTerm\tests"
$hostDir=(Get-Location).Path
if (!$SkipI18n) {
    & $Python -B -X utf8 "$tests\check_i18n.py"
    if ($LASTEXITCODE) { throw 'UI translations or font coverage failed' }
}
& $Python -B -X utf8 "$tests\host_build.py" commands --host-dir "$hostDir" --board $Board --variants $Variants
if ($LASTEXITCODE) { throw "Command test incremental build failed ($Board)" }
$boardDir = Join-Path $hostDir $Board
Push-Location $boardDir
try {
    & $Python -B -X utf8 "$tests\commands\run.py" --case="$Case" --variants="$Variants"
    if ($LASTEXITCODE) { throw 'Command regression failed' }
} finally {
    Pop-Location
}
