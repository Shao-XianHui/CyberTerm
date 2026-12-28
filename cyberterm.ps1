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
    [switch]$Candidate,
    [ValidateSet('Mono','4.2C')][string[]]$Board=@('Mono')
)
$ErrorActionPreference='Stop'
$oldPath=$env:Path
$savedTemp=@{}
Push-Location $PSScriptRoot
try {
    if ($Action -in 'Flash','FlashDirect','Release' -and !$PSBoundParameters.ContainsKey('Board')) {
        throw 'Explicit -Board required for writing or release'
    }
    if ($Action -eq 'Release') {
        if (!$Version -or ($Board -join ',') -ne 'Mono,4.2C' -or $DefaultFeatures -or $FeatureOverride) {
            throw 'Use Release [-Candidate] -Board Mono,4.2C -Version V2.1 with the verified default builds'
        }
    } elseif ($Board.Count -ne 1 -or ($Candidate -and $Action -ne 'FlashDirect')) {
        throw 'Expected one board. -Candidate requires Release or FlashDirect'
    }
    $targetBoard=if ($Board[0] -eq '4.2C') { '4.2C' } else { 'Mono' }
    if ($targetBoard -eq '4.2C' -and $Action -notin 'Build','Plan','FlashDirect') {
        throw '4.2C supports Build, Plan and registered USB FlashDirect only'
    }
    if ($Case -and $Action -ne 'Test') { throw 'Use -Case with Test only' }
    if ($Action -ne 'Init' -and ($WithX5 -or $BuildOnly)) { throw 'Use -WithX5 or -BuildOnly only with Init' }
    if ($Action -ne 'Release' -and [bool]$Candidate -ne [bool]$Version) { throw 'Use -Version with -Candidate' }
    if ($Action -eq 'FlashDirect' -and ($DefaultFeatures -or $FeatureOverride)) { throw 'Choose features when building, before FlashDirect' }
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
        if ($Action -eq 'Release') {
            $mode = if ($Candidate) { '--candidate' } else { '--publish' }
            $releaseArgs = @($mode,$Version,'--boards','Mono','4.2C')
        }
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
        if ($targetBoard -eq '4.2C' -and $Task -eq 'plan') { $Task='plan-4.2c' }
        $extra=if ($Task -eq 'flash') { @('--board','Mono') } else { @() }
        & $Python -B -X utf8 .\CyberTerm\tools\ct.py $Task @extra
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
        & .\CyberTerm\tools\direct-flash.ps1 -Board $targetBoard -Port $Port -Python $Python -Candidate:$Candidate -Version $Version
        return
    }
    if ($Action -in 'Build','Flash') {
        & .\rlcd.ps1 -Sketch .\CyberTerm\firmware\CyberTerm -TargetBoard $targetBoard -DefaultFeatures:$DefaultFeatures -FeatureOverride $FeatureOverride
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
