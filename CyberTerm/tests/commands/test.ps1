# Invoked from the host build directory, after compiling the shared vterm objects.
param([string]$Python,[string]$Case,[string[]]$Objects)
$ErrorActionPreference='Stop'
$src='../../../CyberTerm/firmware/CyberTerm'
$tests='../../../CyberTerm/tests'
$flags=@('-std=c++17','-O1','-DCT_FAKE_TIME',"-I$tests/ssh/shim","-I$tests/commands","-I$src")
$modules=Get-ChildItem "$src/src" -Recurse -Filter '*.cpp' | Where-Object Name -ne 'Builtins.cpp' |
    ForEach-Object { "$src/src/" + [IO.Path]::GetRelativePath((Resolve-Path "$src/src").Path,$_.FullName) }
$common=@("$tests/commands/runner.cpp","$src/Launcher.cpp")+@($modules)
$compiled=@()
foreach($file in $common){
    $obj="command-$($compiled.Count).o"
    & g++.exe @flags -c $file -o $obj
    if ($LASTEXITCODE) { throw "Command test compile failed: $file" }
    $compiled+=$obj
}
# Only recompile the registry to insert/remove the independent sensor fixture.
foreach($variant in 'standard','sensor'){
    $extra=@()
    if($variant -eq 'sensor'){ $extra+='-DCT_TEST_ENV' }
    & g++.exe @flags @extra "$src/src/modules/Builtins.cpp" @compiled @Objects -lbcrypt -o "commands-$variant.exe"
    if ($LASTEXITCODE) { throw "Command test link failed: $variant" }
}
& $Python -B -X utf8 "$tests/commands/run.py" --case="$Case"
if ($LASTEXITCODE) { throw 'Command regression failed' }
