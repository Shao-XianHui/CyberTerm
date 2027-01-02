# Optional Windows fixture. The library is for the host only, never the ESP32.
param(
    [Parameter(Mandatory)][string]$Python,
    [ValidateSet('Mono','4.2C')][string[]]$Boards=@('Mono'),
    [switch]$Strict
)
$ErrorActionPreference='Stop'
$root=(Resolve-Path "$PSScriptRoot\..\..\..").Path
$pkg='mingw-w64-x86_64-libssh-0.11.2-1-any.pkg.tar.zst'
$archive=Join-Path $root ".cyberterm\downloads\$pkg"
$dir=Join-Path $root '.cyberterm\build\ssh-loopback'
$hostDir=Join-Path $root '.cyberterm\build\CyberTerm-host'
$hash='ae371cb4741cfa97a1d72d9d702b9bd02c05398ff858de89886b5485e5c244a4'
if (!(Test-Path -LiteralPath $archive)) {
    & "$env:SystemRoot\System32\curl.exe" -fsSL --retry 2 --max-time 90 "https://repo.msys2.org/mingw/mingw64/$pkg" -o "$archive.part"
    if ($LASTEXITCODE -or (Get-FileHash -LiteralPath "$archive.part").Hash -ne $hash) { throw 'Test library download failed' }
    Move-Item -LiteralPath "$archive.part" -Destination $archive
}
$extractStamp = Join-Path $dir 'mingw64\.extracted-sha256'
$needExtract = !(Test-Path -LiteralPath "$dir\mingw64\bin\libssh.dll") -or !(Test-Path -LiteralPath $extractStamp) -or ((Get-Content -LiteralPath $extractStamp -Raw -ErrorAction SilentlyContinue).Trim() -ne $hash)
if ($needExtract) {
    if ((Get-FileHash -LiteralPath $archive).Hash -ne $hash) { throw 'Test library checksum mismatch' }
}
New-Item -ItemType Directory -Path $dir -Force | Out-Null
New-Item -ItemType Directory -Path $hostDir -Force | Out-Null

# Map ASCII TEMP drive for MinGW on non-ASCII repo paths (reusing existing mapping if present).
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

$previousPath=$env:Path
$savedTemp=@{}
Push-Location $dir
try {
    foreach ($key in 'TMPDIR','TEMP','TMP') {
        $savedTemp[$key]=[Environment]::GetEnvironmentVariable($key)
        [Environment]::SetEnvironmentVariable($key,"$drive\")
    }
    if ($needExtract) {
        & "$env:SystemRoot\System32\tar.exe" -xf $archive mingw64
        if ($LASTEXITCODE) { throw 'Could not extract the MSYS2 libssh test package' }
        Set-Content -LiteralPath $extractStamp -Value $hash -NoNewline -Encoding ascii
    }
    $env:Path="$dir\mingw64\bin;$env:Path"
    $tests="$root\CyberTerm\tests\ssh"
    $targetBoards = if ($Strict) { @('Mono','4.2C') } else { $Boards }
    $boardsCsv = ($targetBoards -join ',')
    & $Python -B -X utf8 "$root\CyberTerm\tests\host_build.py" ssh --ssh-dir "$dir" --host-dir "$hostDir" --boards "$boardsCsv"
    if ($LASTEXITCODE) { throw 'SSH loopback incremental compilation failed' }

    & .\ssh-lease.exe
    if ($LASTEXITCODE) { throw 'SSH lease fixture failed' }
    Write-Output 'PASS SSH lease init failure, busy, cancellation and 100 repeated ownership cycles'
    & .\ssh-failures.exe
    if ($LASTEXITCODE) { throw 'SSH ownership fixture failed' }
    Write-Output 'PASS SSH probe failure injection, key and fd ownership'
    & $Python -B -X utf8 "$tests\inbound.py"
    if ($LASTEXITCODE) { throw 'SSH inbound loopback failed' }
    if ($targetBoards -contains 'Mono') {
        & $Python -B -X utf8 "$tests\sshd_loopback.py"
        if ($LASTEXITCODE) { throw 'V3.1 SSHD loopback test failed' }
        & $Python -B -X utf8 "$tests\tunnel_loopback.py"
        if ($LASTEXITCODE) { throw 'V3.2 Tunnel loopback test failed' }
    }
    foreach ($b in $targetBoards) {
        Write-Output "SSH loopback [$b]"
        $prevExe = $env:CT_SSH_CLIENT_EXE
        $env:CT_SSH_CLIENT_EXE = "ssh-test-$b.exe"
        try {
            & $Python -B -X utf8 "$tests\server.py"
            if ($LASTEXITCODE) { throw "SSH loopback test failed ($b)" }
        } finally {
            if ($null -eq $prevExe) { Remove-Item Env:CT_SSH_CLIENT_EXE -ErrorAction SilentlyContinue }
            else { $env:CT_SSH_CLIENT_EXE = $prevExe }
        }
    }
} finally {
    foreach ($key in $savedTemp.Keys) {
        [Environment]::SetEnvironmentVariable($key,$savedTemp[$key])
    }
    $env:Path=$previousPath
    Pop-Location
    if ($ownsDrive) { & $subst $drive /D }
}
