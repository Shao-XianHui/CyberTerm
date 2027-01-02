# PowerShell 7. With no arguments this command only checks the PC.
# Daily development defaults to fast Dev mode (incremental, parallel, single-board, dirty-flash allowed).
# Pass -Strict (or use Release / -Candidate) for full pre-release / release verification gates.
[CmdletBinding()]
param(
    [ValidateSet('Init','Doctor','Build','Test','SshTest','Replay','Plan','Status','Flash','FlashDirect','Dev','MigrateCheck','Migrate','RestoreFlash','Install','Capture','PairShots','Release','CheckReleases')]
    [string]$Action='Doctor',
    [string]$Python,
    [switch]$WithX5,
    [switch]$BuildOnly,
    [string]$Case,
    [string]$Version,
    [string]$Port,
    [switch]$DefaultFeatures,
    [ValidateSet('Client','Empty','Probe', IgnoreCase=$false)][string]$SshStudy='Client',
    [string[]]$FeatureOverride,
    [switch]$Candidate,
    [switch]$Strict,
    [switch]$WithTest,
    [switch]$ConfirmMigrate,
    [switch]$ConfirmCtbakBackup,
    [switch]$ConfirmRestore,
    [string]$BackupDir,
    [ValidateSet('Mono','4.2C')][string[]]$Board=@('Mono')
)
$ErrorActionPreference='Stop'
$oldPath=$env:Path
$savedTemp=@{}
Push-Location $PSScriptRoot
try {
    if ($SshStudy -ne 'Client' -and $Action -notin 'Build','Plan','Doctor') {
        throw 'SSH experiments support offline Build, Plan and Doctor only'
    }
    if ($Action -in 'Flash','FlashDirect','MigrateCheck','Migrate','RestoreFlash','Release' -and !$PSBoundParameters.ContainsKey('Board')) {
        throw 'Explicit -Board required for writing, migration or release'
    }
    if ($Action -eq 'Dev' -and $Port -and !$PSBoundParameters.ContainsKey('Board')) {
        throw 'Explicit -Board required when Dev flashes a device (-Port)'
    }
    $multiBoardAllowed = $Action -in 'Release','Build','Test','SshTest','Plan'
    if ($Action -eq 'Release') {
        if (!$Version -or ($Board -join ',') -ne 'Mono,4.2C' -or $DefaultFeatures -or $FeatureOverride) {
            throw 'Use Release [-Candidate] -Board Mono,4.2C -Version V2.6 with the verified default builds'
        }
    } elseif ((!$multiBoardAllowed -and $Board.Count -ne 1) -or ($Candidate -and $Action -notin 'FlashDirect','Migrate')) {
        throw 'Expected one board. -Candidate requires Release, FlashDirect or Migrate'
    }
    $uniqueBoards = @($Board | Select-Object -Unique)
    $targetBoard = if ($uniqueBoards[0] -eq '4.2C') { '4.2C' } else { 'Mono' }
    if ($targetBoard -eq '4.2C' -and $Action -notin 'Build','Plan','Test','SshTest','Dev','FlashDirect','MigrateCheck','Migrate','RestoreFlash','Doctor') {
        throw '4.2C supports Doctor, Build, Plan, Test, SshTest, Dev, registered USB FlashDirect and Migrate/RestoreFlash only'
    }
    if ($Case -and $Action -notin 'Test','Dev') { throw 'Use -Case with Test or Dev only' }
    if ($WithTest -and $Action -ne 'Dev') { throw 'Use -WithTest with Dev only' }
    if ($Action -ne 'Init' -and ($WithX5 -or $BuildOnly)) { throw 'Use -WithX5 or -BuildOnly only with Init' }
    if ($Action -ne 'Release' -and [bool]$Candidate -ne [bool]$Version) { throw 'Use -Version with -Candidate' }
    if ($Action -in 'FlashDirect','MigrateCheck','Migrate','RestoreFlash' -and ($DefaultFeatures -or $FeatureOverride)) { throw 'Choose features when building, before flashing or migrating' }
    if (($Action -in 'FlashDirect','MigrateCheck','Migrate','RestoreFlash') -ne [bool]$Port -and $Action -ne 'Dev') { throw 'Use -Port with FlashDirect, Dev, MigrateCheck, Migrate or RestoreFlash, e.g. -Port COM11' }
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
    if ($Action -in 'Test','SshTest','Replay','Doctor','Init','Dev') {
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
    function Invoke-CyberTermTool([string]$Task, [string]$ForBoard = $targetBoard) {
        if ($ForBoard -eq '4.2C' -and $Task -eq 'plan') { $Task='plan-4.2c' }
        $extra=if ($Task -eq 'flash') { @('--board','Mono') } else { @() }
        & $Python -B -X utf8 .\CyberTerm\tools\ct.py $Task @extra
        if ($LASTEXITCODE) { throw "CyberTerm $Task failed ($LASTEXITCODE)" }
    }
    function Invoke-DualBoardBuild([string[]]$BoardsToBuild) {
        # Ensure one shared subst drive exists before launching parallel builds so both see identical ASCII paths.
        $localHome = Join-Path $PSScriptRoot '.cyberterm'
        New-Item -ItemType Directory -Path $localHome -Force | Out-Null
        $substMarkerFile = Join-Path $localHome '.subst-marker'
        if (!(Test-Path -LiteralPath $substMarkerFile)) {
            [guid]::NewGuid().ToString('N') | Set-Content -LiteralPath $substMarkerFile -NoNewline -Encoding ascii
        }
        $substMarker = (Get-Content -LiteralPath $substMarkerFile -Raw).Trim()
        $drive = $null
        $ownsDrive = $false
        $freeDrive = $null
        foreach ($code in 90..68) {
            $cand = "$([char]$code):"
            if (Test-Path "$cand\") {
                $candMarker = "$cand\.cyberterm\.subst-marker"
                if (!$drive -and (Test-Path -LiteralPath $candMarker) -and ((Get-Content -LiteralPath $candMarker -Raw -ErrorAction SilentlyContinue).Trim() -eq $substMarker)) {
                    $drive = $cand
                }
            } elseif (!$freeDrive) { $freeDrive = $cand }
        }
        $subst = "$env:SystemRoot\System32\subst.exe"
        if (!$drive) {
            if (!$freeDrive) { throw 'No free drive letter for parallel build' }
            $drive = $freeDrive
            & $subst $drive $PSScriptRoot
            if ($LASTEXITCODE) { throw "Cannot map $drive" }
            $ownsDrive = $true
        }
        try {
            $halfJobs = [Math]::Max(4, [int]([Environment]::ProcessorCount / $BoardsToBuild.Count))
            $pwsh = (Get-Process -Id $PID).Path
            $procs = @()
            foreach ($b in $BoardsToBuild) {
                $cliArgs = @('-NoProfile','-File',(Join-Path $PSScriptRoot 'rlcd.ps1'),'-Sketch',(Join-Path $PSScriptRoot 'CyberTerm\firmware\CyberTerm'),'-TargetBoard',$b,'-SshStudy',$SshStudy,'-Jobs',"$halfJobs")
                if ($DefaultFeatures) { $cliArgs += '-DefaultFeatures' }
                if ($FeatureOverride -and $FeatureOverride.Count) {
                    $cliArgs += '-FeatureOverride'
                    $cliArgs += ($FeatureOverride -join ',')
                }
                $outFile = Join-Path $localHome "parallel-$b.out.log"
                $errFile = Join-Path $localHome "parallel-$b.err.log"
                $p = Start-Process -FilePath $pwsh -ArgumentList $cliArgs -WorkingDirectory $PSScriptRoot -NoNewWindow -PassThru -RedirectStandardOutput $outFile -RedirectStandardError $errFile
                $procs += [pscustomobject]@{ Board=$b; Proc=$p; Out=$outFile; Err=$errFile }
            }
            Write-Output "Parallel Build started for: $($BoardsToBuild -join ', ') ($halfJobs jobs/board)"
            $failed = @()
            foreach ($item in $procs) {
                $item.Proc.WaitForExit()
                Write-Output "=== Build [$($item.Board)] (exit=$($item.Proc.ExitCode)) ==="
                if (Test-Path -LiteralPath $item.Out) { Get-Content -LiteralPath $item.Out | Select-Object -Last 8 }
                if ($item.Proc.ExitCode -ne 0) {
                    if (Test-Path -LiteralPath $item.Err) { Get-Content -LiteralPath $item.Err }
                    $failed += $item.Board
                }
            }
            if ($failed.Count) { throw "Parallel compilation failed for: $($failed -join ', ')" }
        } finally {
            if ($ownsDrive) { & $subst $drive /D }
        }
    }

    if ($Action -eq 'Doctor' -or ($Action -eq 'Plan' -and $SshStudy -ne 'Client')) {
        $task=if ($Action -eq 'Doctor') { 'select' } else { 'plan' }
        & $Python -B -X utf8 .\CyberTerm\tools\ssh_profile.py $task $SshStudy $targetBoard
        if ($LASTEXITCODE) { throw 'SSH profile verification failed' }
        if ($Action -eq 'Plan') { return }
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
    if ($Action -eq 'Plan') {
        foreach ($b in $uniqueBoards) { Invoke-CyberTermTool plan $b }
        return
    }
    if ($Action -eq 'FlashDirect') {
        $useDev = !$Strict -and !$Candidate
        if (!$useDev) { Invoke-CyberTermTool plan }
        & .\CyberTerm\tools\direct-flash.ps1 -Board $targetBoard -Port $Port -Python $Python -Candidate:$Candidate -Version $Version -Dev:$useDev
        return
    }
    if ($Action -eq 'Dev') {
        if ($WithTest -or $Case) {
            & .\CyberTerm\tests\test.ps1 -Python $Python -Case $Case -Boards @($targetBoard)
        }
        & .\rlcd.ps1 -Sketch .\CyberTerm\firmware\CyberTerm -TargetBoard $targetBoard -DefaultFeatures:$DefaultFeatures -FeatureOverride $FeatureOverride -SshStudy $SshStudy
        if (!$?) { throw 'Compilation failed' }
        if ($Port) {
            & .\CyberTerm\tools\direct-flash.ps1 -Board $targetBoard -Port $Port -Python $Python -Dev
        } else {
            Invoke-CyberTermTool plan $targetBoard
        }
        return
    }
    if ($Action -eq 'MigrateCheck') {
        & $Python -B -X utf8 .\CyberTerm\tools\migrate.py check $targetBoard $Port
        if ($LASTEXITCODE) { throw "Migration preflight failed ($LASTEXITCODE)" }
        return
    }
    if ($Action -eq 'Migrate') {
        Invoke-CyberTermTool plan
        $migArgs = @('migrate', $targetBoard, $Port)
        if ($Candidate) { $migArgs += @('--candidate', $Version) }
        if ($ConfirmMigrate) { $migArgs += '--confirm-migrate' }
        if ($ConfirmCtbakBackup) { $migArgs += '--confirm-ctbak-backup' }
        & $Python -B -X utf8 .\CyberTerm\tools\migrate.py @migArgs
        if ($LASTEXITCODE) { throw "Partition migration stopped ($LASTEXITCODE)" }
        return
    }
    if ($Action -eq 'RestoreFlash') {
        if (!$BackupDir) { throw 'RestoreFlash requires -BackupDir pointing to a verified private backup folder' }
        $rstArgs = @('restore', $targetBoard, $Port, '--backup-dir', $BackupDir)
        if ($ConfirmRestore) { $rstArgs += '--confirm-restore' }
        & $Python -B -X utf8 .\CyberTerm\tools\migrate.py @rstArgs
        if ($LASTEXITCODE) { throw "Full Flash restore stopped ($LASTEXITCODE)" }
        return
    }
    if ($Action -in 'Build','Flash') {
        if ($Action -eq 'Build' -and $uniqueBoards.Count -gt 1) {
            Invoke-DualBoardBuild $uniqueBoards
            if ($SshStudy -ne 'Client') { return }
            foreach ($b in $uniqueBoards) { Invoke-CyberTermTool plan $b }
            return
        }
        & .\rlcd.ps1 -Sketch .\CyberTerm\firmware\CyberTerm -TargetBoard $targetBoard -DefaultFeatures:$DefaultFeatures -FeatureOverride $FeatureOverride -SshStudy $SshStudy
        if (!$?) { throw 'Compilation failed' }
        if ($SshStudy -ne 'Client') { return }
        Invoke-CyberTermTool plan
        if ($Action -eq 'Build') { return }
    }
    if ($Action -in 'Test','Replay','SshTest') {
        $runToolTests = $Strict -or ($Action -eq 'Replay') -or ($Action -eq 'Test' -and !$Case)
        if ($runToolTests) {
            & $Python -B -X utf8 -m unittest discover -s .\CyberTerm\tests -p test_tools.py -v
            if ($LASTEXITCODE) { throw 'Tool regression tests failed' }
        }
        if ($Action -eq 'Replay') {
            & wsl.exe -d Ubuntu -- python3 CyberTerm/tests/test_flash.py
            if ($LASTEXITCODE) { throw 'Offline flash simulations failed' }
            & wsl.exe -d Ubuntu -- python3 CyberTerm/tests/capture_top.py
            if ($LASTEXITCODE) { throw 'Ubuntu capture failed' }
        }
        $runUnitTests = ($Action -in 'Test','Replay') -or $Strict
        if ($runUnitTests) {
            & .\CyberTerm\tests\test.ps1 -Python $Python -Case $Case -Boards $uniqueBoards -Strict:($Strict -or $Action -eq 'Replay')
        }
        if ($Action -eq 'SshTest') {
            & .\CyberTerm\tests\ssh\test.ps1 -Python $Python -Boards $uniqueBoards -Strict:$Strict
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
