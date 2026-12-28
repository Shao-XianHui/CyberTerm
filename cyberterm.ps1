# PowerShell 7. With no arguments this command only checks the PC.
[CmdletBinding()]
param(
    [ValidateSet('Init','Doctor','Build','Test','SshTest','Replay','Plan','Status','Flash','FlashDirect','Install','Capture','PairShots','Release','CheckReleases')]
    [string]$Action='Doctor',
    [string]$Python,
    [switch]$WithX5,
    [switch]$BuildOnly,
    [string]$Case,
    [string]$Version,
    [string]$Port,
    [switch]$DefaultFeatures,
    [string[]]$FeatureOverride,
    [ValidateSet('Mono','4.2C')][string]$Board='Mono'
)
$ErrorActionPreference='Stop'
$oldPath=$env:Path
$savedTemp=@{}
Push-Location $PSScriptRoot
try {
    if ($Action -in 'Flash','FlashDirect','Release' -and !$PSBoundParameters.ContainsKey('Board')) {
        throw 'Explicit -Board required for writing or release'
    }
    if ($Board -eq '4.2C' -and $Action -notin 'Build','Plan') {
        throw 'RLCD-4.2C supports offline Build and Plan only'
    }
    if ($Case -and $Action -ne 'Test') { throw 'Use -Case with Test only' }
    if ($Action -ne 'Init' -and ($WithX5 -or $BuildOnly)) { throw 'Use -WithX5 or -BuildOnly only with Init' }
    if (($Action -eq 'Release') -ne [bool]$Version) { throw 'Use -Version only with Release, e.g. Release -Version V0.6' }
    if (($Action -eq 'FlashDirect') -ne [bool]$Port) { throw 'Use -Port only with FlashDirect, e.g. FlashDirect -Port COM11' }
    if ($Action -notin 'Doctor','Plan','Status','CheckReleases') {
        $tempDir=(New-Item -ItemType Directory -Force -Path "$PSScriptRoot\.cyberterm\tmp").FullName
        foreach ($key in 'TEMP','TMP','TMPDIR') {
            $savedTemp[$key]=[Environment]::GetEnvironmentVariable($key)
            [Environment]::SetEnvironmentVariable($key,$tempDir)
        }
    }
    if (!$Python) {
        $Python = if ($Action -ne 'Init' -and (Test-Path -LiteralPath '.\.cyberterm\tools\ct-venv\ready')) {
            Join-Path $PSScriptRoot '.cyberterm\tools\ct-venv\Scripts\python.exe'
        } else { 'python.exe' }
    }
    # Resolve Python before MSYS2 contributes its own python.exe to PATH.
    $Python = (Get-Command -Name $Python -CommandType Application -ErrorAction Stop | Select-Object -First 1).Source
    if ($Action -in 'Release','CheckReleases') {
        $releaseArgs = @()
        if ($Action -eq 'Release') { $releaseArgs = @('--version',$Version) }
        & $Python -B -X utf8 .\CyberTerm\tools\release.py @releaseArgs
        if ($LASTEXITCODE) { throw 'Release check failed' }
        return
    }
    $gccDirs = @($env:CYBERTERM_MINGW_BIN, 'C:\msys64\ucrt64\bin', 'D:\msys64\ucrt64\bin', 'C:\msys64\mingw64\bin', 'D:\msys64\mingw64\bin')
    if ($Action -in 'Test','SshTest','Replay','Doctor','Init') {
        foreach ($dir in $gccDirs) {
            if ($dir -and (Test-Path -LiteralPath "$dir\gcc.exe") -and (Test-Path -LiteralPath "$dir\g++.exe")) {
                $env:Path="$dir;$env:Path"
                break
            }
        }
    }
    if ($Action -eq 'Init') {
        & .\CyberTerm\tools\init-windows.ps1 -Python $Python -WithX5:$WithX5 -BuildOnly:$BuildOnly
        return
    }
    function Invoke-CyberTermTool([string]$Task) {
        if ($Board -eq '4.2C' -and $Task -eq 'plan') { $Task='plan-4.2c' }
        & $Python -B -X utf8 .\CyberTerm\tools\ct.py $Task
        if ($LASTEXITCODE) { throw "CyberTerm $Task failed ($LASTEXITCODE)" }
    }
    if ($Action -eq 'Doctor') {
        Invoke-CyberTermTool doctor
        try {
            $adapters = @(Get-NetAdapter | Where-Object InterfaceDescription -Match 'RNDIS|Remote NDIS')
        } catch {
            Write-Warning "RNDIS status unavailable: $($_.Exception.Message)"
            return
        }
        if (!$adapters) { Write-Output 'X5 RNDIS not detected (optional for offline builds)' }
        foreach ($card in $adapters) {
            $ip = @(Get-NetIPAddress -AddressFamily IPv4 -InterfaceIndex $card.ifIndex -ErrorAction SilentlyContinue).IPAddress
            Write-Output "RNDIS #$($card.ifIndex) $($card.Status) $ip"
            if ($ip -notcontains '192.168.128.100') { Write-Warning 'Check X5 link address before SSH. No network settings changed.' }
        }
        return
    }
    if ($Action -eq 'FlashDirect') {
        Invoke-CyberTermTool plan
        & .\CyberTerm\tools\direct-flash.ps1 -Port $Port -Python $Python
        return
    }
    if ($Action -in 'Build','Flash') {
        & .\rlcd.ps1 -Sketch .\CyberTerm\firmware\CyberTerm -TargetBoard $Board -DefaultFeatures:$DefaultFeatures -FeatureOverride $FeatureOverride
        if (!$?) { throw 'Compilation failed' }
        Invoke-CyberTermTool plan
        if ($Action -eq 'Build') { return }
    }
    if ($Action -in 'Test','Replay','SshTest') {
        & $Python -B -X utf8 -m unittest discover -s .\CyberTerm\tests -p test_tools.py -v
        if ($LASTEXITCODE) { throw 'Tool regression tests failed' }
        if ($Action -eq 'Replay') {
            & wsl.exe -d Ubuntu -- python3 CyberTerm/tests/test_flash.py
            if ($LASTEXITCODE) { throw 'Offline flash simulations failed' }
            & wsl.exe -d Ubuntu -- python3 CyberTerm/tests/capture_top.py
            if ($LASTEXITCODE) { throw 'Ubuntu capture failed' }
        }
        & .\CyberTerm\tests\test.ps1 -Python $Python -Case $Case
        if ($Action -eq 'SshTest') {
            & .\CyberTerm\tests\ssh\test.ps1 -Python $Python
        }
        return
    }
    Invoke-CyberTermTool ($Action.ToLowerInvariant())
} finally {
    foreach ($key in $savedTemp.Keys) {
        [Environment]::SetEnvironmentVariable($key,$savedTemp[$key])
    }
    $env:Path=$oldPath
    Pop-Location
}
