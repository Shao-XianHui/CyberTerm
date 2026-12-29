#Requires -Version 7.0
<#
.SYNOPSIS
  Read-only local research environment collector (B-01).
  Never opens any serial port or modifies device/system state.
#>
[CmdletBinding()]
param(
    [string]$OutFile
)

$ErrorActionPreference = 'Stop'
[Console]::OutputEncoding = [System.Text.UTF8Encoding]::new($false)

$researchRoot = Split-Path -Parent $PSScriptRoot
$repoRoot = Resolve-Path (Join-Path $researchRoot '..\..')

$os = Get-CimInstance Win32_OperatingSystem
$nodeVer = (& node -v 2>$null | Select-Object -First 1)
$npmVer = (& npm -v 2>$null | Select-Object -First 1)
$pythonVer = (& python --version 2>&1 | Select-Object -First 1)

$chromePath = @(
    'C:\Program Files\Google\Chrome\Application\chrome.exe',
    'C:\Program Files (x86)\Google\Chrome\Application\chrome.exe',
    "$env:LOCALAPPDATA\Google\Chrome\Application\chrome.exe"
) | Where-Object { Test-Path -LiteralPath $_ } | Select-Object -First 1

$edgePath = @(
    'C:\Program Files (x86)\Microsoft\Edge\Application\msedge.exe',
    'C:\Program Files\Microsoft\Edge\Application\msedge.exe'
) | Where-Object { Test-Path -LiteralPath $_ } | Select-Object -First 1

$chromeVer = if ($chromePath) { (Get-Item -LiteralPath $chromePath).VersionInfo.ProductVersion } else { $null }
$edgeVer = if ($edgePath) { (Get-Item -LiteralPath $edgePath).VersionInfo.ProductVersion } else { $null }

$pwPkgPath = Join-Path $researchRoot 'node_modules\playwright\package.json'
$pwVersion = if (Test-Path -LiteralPath $pwPkgPath) {
    (Get-Content -LiteralPath $pwPkgPath -Raw | ConvertFrom-Json).version
} else {
    $pkg = Get-Content -LiteralPath (Join-Path $researchRoot 'package.json') -Raw | ConvertFrom-Json
    "$($pkg.dependencies.playwright) (declared, not installed)"
}

# Read-only USB PnP counts (zero serial port access)
$allPresentUsbClass = @(Get-PnpDevice -Class USB -Status OK -ErrorAction SilentlyContinue)
$allPresentUsbBus = @(Get-PnpDevice -Status OK -ErrorAction SilentlyContinue | Where-Object { $_.InstanceId -like 'USB\*' })
$presentPorts = @(Get-PnpDevice -Class Ports -Status OK -ErrorAction SilentlyContinue)
$espressifPresent = @(Get-PnpDevice -Status OK -ErrorAction SilentlyContinue | Where-Object { $_.InstanceId -match 'VID_303A' })
$espressifAll = @(Get-PnpDevice -ErrorAction SilentlyContinue | Where-Object { $_.InstanceId -match 'VID_303A' })

$gitCommit = (& git -C $repoRoot rev-parse HEAD 2>$null | Select-Object -First 1)
$gitBranch = (& git -C $repoRoot rev-parse --abbrev-ref HEAD 2>$null | Select-Object -First 1)
$gitDirty = @(& git -C $repoRoot status --porcelain 2>$null).Count -gt 0

$usbPcapPath = 'C:\Program Files\USBPcap\USBPcapCMD.exe'
$esptoolLocal = Join-Path $repoRoot '.cyberterm\data\packages\esp32\tools\esptool_py\5.3.1\esptool.exe'

$result = [ordered]@{
    collectedAt = (Get-Date).ToString('o')
    readOnly = $true
    serialPortOpened = $false
    dataSentToDevice = $false
    git = [ordered]@{
        branch = $gitBranch
        commit = $gitCommit
        dirty = $gitDirty
    }
    os = [ordered]@{
        caption = $os.Caption
        version = $os.Version
        buildNumber = $os.BuildNumber
        architecture = $os.OSArchitecture
    }
    runtime = [ordered]@{
        powershell = $PSVersionTable.PSVersion.ToString()
        node = $nodeVer
        npm = $npmVer
        python = "$pythonVer"
        playwright = $pwVersion
    }
    browsers = [ordered]@{
        chrome = [ordered]@{ installed = [bool]$chromePath; version = $chromeVer; path = $chromePath }
        edge = [ordered]@{ installed = [bool]$edgePath; version = $edgeVer; path = $edgePath }
    }
    auxiliaryTools = [ordered]@{
        usbPcapInstalled = (Test-Path -LiteralPath $usbPcapPath)
        localEsptool531Present = (Test-Path -LiteralPath $esptoolLocal)
        note = 'Python esptool not invoked against any device in B-01.'
    }
    usbSummary = [ordered]@{
        presentUsbClassCount = $allPresentUsbClass.Count
        presentUsbBusDeviceCount = $allPresentUsbBus.Count
        presentSerialPortCount = $presentPorts.Count
        espressifPresentNodeCount = $espressifPresent.Count
        espressifTotalRecordedNodeCount = $espressifAll.Count
    }
}

$json = $result | ConvertTo-Json -Depth 8
if ($OutFile) {
    $dir = Split-Path -Parent $OutFile
    if ($dir -and !(Test-Path -LiteralPath $dir)) { New-Item -ItemType Directory -Force -Path $dir | Out-Null }
    [System.IO.File]::WriteAllText($OutFile, $json, [System.Text.UTF8Encoding]::new($false))
}
Write-Output $json
