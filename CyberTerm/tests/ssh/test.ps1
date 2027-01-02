# Optional Windows fixture. The library is for the host only, never the ESP32.
param([Parameter(Mandatory)][string]$Python)
$ErrorActionPreference='Stop'
$root=(Resolve-Path "$PSScriptRoot\..\..\..").Path
$pkg='mingw-w64-x86_64-libssh-0.11.2-1-any.pkg.tar.zst'
$archive=Join-Path $root ".cyberterm\downloads\$pkg"
$dir=Join-Path $root '.cyberterm\build\ssh-loopback'
$hash='ae371cb4741cfa97a1d72d9d702b9bd02c05398ff858de89886b5485e5c244a4'
if (!(Test-Path -LiteralPath $archive)) {
    & "$env:SystemRoot\System32\curl.exe" -fsSL --retry 2 --max-time 90 "https://repo.msys2.org/mingw/mingw64/$pkg" -o "$archive.part"
    if ($LASTEXITCODE -or (Get-FileHash -LiteralPath "$archive.part").Hash -ne $hash) { throw 'Test library download failed' }
    Move-Item -LiteralPath "$archive.part" -Destination $archive
}
if ((Get-FileHash -LiteralPath $archive).Hash -ne $hash) { throw 'Test library checksum mismatch' }
New-Item -ItemType Directory -Path $dir -Force | Out-Null
$previousPath=$env:Path
Push-Location $dir
try {
    & "$env:SystemRoot\System32\tar.exe" -xf $archive mingw64
    if ($LASTEXITCODE) { throw 'Could not extract the MSYS2 libssh test package' }
    $env:Path="$dir\mingw64\bin;$env:Path"
    $src='../../../CyberTerm/firmware/CyberTerm'
    $tests='../../../CyberTerm/tests/ssh'
    & g++.exe -std=c++17 -O1 -save-temps=obj -Imingw64/include "-I$src" "$tests/lease.cpp" -o ssh-lease.exe
    if ($LASTEXITCODE) { throw 'SSH lease fixture compilation failed' }
    & .\ssh-lease.exe
    if ($LASTEXITCODE) { throw 'SSH lease fixture failed' }
    Write-Output 'PASS SSH lease init failure, busy, cancellation and 100 repeated ownership cycles'
    & g++.exe -std=c++17 -O1 -save-temps=obj -Imingw64/include "-I$src" "$tests/probe_failures.cpp" -o ssh-failures.exe
    if ($LASTEXITCODE) { throw 'SSH ownership fixture compilation failed' }
    & .\ssh-failures.exe
    if ($LASTEXITCODE) { throw 'SSH ownership fixture failed' }
    Write-Output 'PASS SSH probe failure injection, key and fd ownership'
    & g++.exe -std=c++17 -O1 -save-temps=obj -Imingw64/include "-I$src" "$tests/inbound.cpp" -Lmingw64/lib -lssh -lws2_32 -o ssh-inbound.exe
    if ($LASTEXITCODE) { throw 'SSH inbound fixture compilation failed' }
    & $Python -B -X utf8 "$tests/inbound.py"
    if ($LASTEXITCODE) { throw 'SSH inbound loopback failed' }
    $objects=Get-ChildItem -LiteralPath "$src/src/vterm" -Filter '*.c' | ForEach-Object { "../CyberTerm-host/$($_.BaseName).o" }
    $modules = @(Get-ChildItem "$src/src" -Recurse -Filter '*.cpp' | ForEach-Object { "$src/src/" + [IO.Path]::GetRelativePath((Resolve-Path "$src/src").Path,$_.FullName) })
    & g++.exe -std=c++17 -O1 -DCT_RLCD_MONO=1 -DCT_FEATURE_PING=1 -DCT_FEATURE_SCP=1 -DCT_FEATURE_SSHD=1 -DCT_FEATURE_TUNNEL=1 -DCT_REAL_LIBSSH=1 -save-temps=obj "-I$tests/shim" -Imingw64/include "-I$src" -o ssh-sshd-loopback.exe "$tests/sshd_loopback.cpp" "$src/Remote.cpp" @modules -Lmingw64/lib -lssh -lws2_32 -lbcrypt
    if ($LASTEXITCODE) { throw 'V3.1 SSHD loopback fixture compilation failed' }
    & $Python -B -X utf8 "$tests/sshd_loopback.py"
    if ($LASTEXITCODE) { throw 'V3.1 SSHD loopback test failed' }
    & g++.exe -std=c++17 -O1 -DCT_RLCD_MONO=1 -DCT_FEATURE_PING=1 -DCT_FEATURE_SCP=1 -DCT_FEATURE_SSHD=1 -DCT_FEATURE_TUNNEL=1 -DCT_REAL_LIBSSH=1 -save-temps=obj "-I$tests/shim" -Imingw64/include "-I$src" -o ssh-tunnel-loopback.exe "$tests/tunnel_loopback.cpp" "$src/Remote.cpp" @modules -Lmingw64/lib -lssh -lws2_32 -lbcrypt
    if ($LASTEXITCODE) { throw 'V3.2 Tunnel loopback fixture compilation failed' }
    & $Python -B -X utf8 "$tests/tunnel_loopback.py"
    if ($LASTEXITCODE) { throw 'V3.2 Tunnel loopback test failed' }
    # Relative paths prevent MinGW from misreading non-ASCII folder names.
    foreach ($target in '-DCT_RLCD_MONO=1','-DCT_RLCD_42C=1') {
        Write-Output "SSH loopback $target"
        & g++.exe -std=c++17 -O1 $target -DCT_FEATURE_PING=1 -DCT_FEATURE_SCP=1 -DCT_FEATURE_SSHD=1 -DCT_FEATURE_TUNNEL=1 -DCT_SCP_LIMIT=1048576 -DCT_REAL_LIBSSH=1 -save-temps=obj "-I$tests/shim" -Imingw64/include "-I$src" -o ssh-test.exe "$tests/client.cpp" "$src/Launcher.cpp" "$src/Remote.cpp" @modules @objects -Lmingw64/lib -lssh -lws2_32 -lbcrypt
        if ($LASTEXITCODE) { throw 'SSH test client compilation failed' }
        & $Python -B -X utf8 "$tests/server.py"
        if ($LASTEXITCODE) { throw 'SSH loopback test failed' }
    }
} finally {
    $env:Path=$previousPath
    Pop-Location
}
