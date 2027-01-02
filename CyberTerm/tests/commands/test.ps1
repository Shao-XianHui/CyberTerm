# Invoked from the host build directory, after compiling the shared vterm objects.
param([string]$Python,[string]$Case,[string[]]$Objects,[string]$TargetFlag)
$ErrorActionPreference='Stop'
$src='../../../CyberTerm/firmware/CyberTerm'
$tests='../../../CyberTerm/tests'
& $Python -B -X utf8 "$tests/check_i18n.py"
if ($LASTEXITCODE) { throw 'UI translations or font coverage failed' }
$gitHash='unknown'
$gitDirty=0
try {
    $h=(& git -C "$PSScriptRoot/../../.." rev-parse --short HEAD 2>$null | Select-Object -First 1)
    if ($LASTEXITCODE -eq 0 -and $h) { $gitHash=$h.Trim() }
    $st=@(& git -C "$PSScriptRoot/../../.." status --porcelain 2>$null)
    if ($LASTEXITCODE -eq 0 -and $st.Count -gt 0) { $gitDirty=1 }
} catch {}
$flags=@('-std=c++17','-O1','-DCT_FAKE_TIME',"-DCT_GIT_HASH=$gitHash","-DCT_GIT_DIRTY=$gitDirty","-I$tests/ssh/shim","-I$tests/commands","-I$src")
$flags+=$TargetFlag
$modules=Get-ChildItem "$src/src" -Recurse -Filter '*.cpp' |
    Where-Object { $_.Name -notin 'Builtins.cpp','Ping.cpp','Scp.cpp','Sshd.cpp','Tunnel.cpp','Storage.cpp' } |
    ForEach-Object { "$src/src/" + [IO.Path]::GetRelativePath((Resolve-Path "$src/src").Path,$_.FullName) }
$common=@($modules)
$compiled=@()
foreach($file in $common){
    $obj="command-$($compiled.Count).o"
    & g++.exe @flags -c $file -o $obj
    if ($LASTEXITCODE) { throw "Command test compile failed: $file" }
    $compiled+=$obj
}
# Build all 4 static feature combinations (ping=0/1, scp=0/1) plus sensor fixture.
$variants=@(
    @{Name='standard'; Flags=@('-DCT_FEATURE_PING=1','-DCT_FEATURE_SCP=0','-DCT_FEATURE_SSHD=1','-DCT_FEATURE_TUNNEL=1')},
    @{Name='none';     Flags=@('-DCT_FEATURE_PING=0','-DCT_FEATURE_SCP=0','-DCT_FEATURE_SSHD=0','-DCT_FEATURE_TUNNEL=0')},
    @{Name='scp';      Flags=@('-DCT_FEATURE_PING=0','-DCT_FEATURE_SCP=1','-DCT_FEATURE_SSHD=0','-DCT_FEATURE_TUNNEL=0')},
    @{Name='all';      Flags=@('-DCT_FEATURE_PING=1','-DCT_FEATURE_SCP=1','-DCT_FEATURE_SSHD=1','-DCT_FEATURE_TUNNEL=1')},
    @{Name='sensor';   Flags=@('-DCT_FEATURE_PING=1','-DCT_FEATURE_SCP=0','-DCT_FEATURE_SSHD=1','-DCT_FEATURE_TUNNEL=1','-DCT_TEST_ENV','-DCT_DEVICE_FIXTURE')}
)
$featSources=@("$tests/commands/runner.cpp","$src/Launcher.cpp","$src/src/modules/Builtins.cpp","$src/src/services/Ping.cpp","$src/src/services/Scp.cpp","$src/src/services/Sshd.cpp","$src/src/services/Tunnel.cpp","$src/src/services/Storage.cpp")
foreach($v in $variants){
    $vObjs=@()
    foreach($f in $featSources){
        $obj="feat-$($v.Name)-$($vObjs.Count).o"
        & g++.exe @flags @($v.Flags) -c $f -o $obj
        if ($LASTEXITCODE) { throw "Command test compile failed ($($v.Name)): $f" }
        $vObjs+=$obj
    }
    & g++.exe @flags @vObjs @compiled @Objects -lbcrypt -o "commands-$($v.Name).exe"
    if ($LASTEXITCODE) { throw "Command test link failed: $($v.Name)" }
}
& $Python -B -X utf8 "$tests/commands/run.py" --case="$Case"
if ($LASTEXITCODE) { throw 'Command regression failed' }
