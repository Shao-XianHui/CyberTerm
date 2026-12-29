#Requires -Version 7.0
<#
.SYNOPSIS
  Pure read-only Windows PnP USB & COM enumeration for Espressif (VID 303A) devices.
  STRICT INVARIANT: Never opens any COM/serial port, never sends data, never changes device state.
#>
[CmdletBinding()]
param(
    [string]$OutFile,
    [switch]$PresentOnly
)

$ErrorActionPreference = 'Stop'
[Console]::OutputEncoding = [System.Text.UTF8Encoding]::new($false)

function Get-DevicePropsMap {
    param([string]$InstanceId)
    $map = @{}
    try {
        foreach ($p in @(Get-PnpDeviceProperty -InstanceId $InstanceId -ErrorAction SilentlyContinue)) {
            if ($p.KeyName) { $map[$p.KeyName] = $p.Data }
        }
    } catch {}
    return $map
}

function Parse-VidPid {
    param([string]$InstanceId)
    $vid = $null; $pidHex = $null; $mi = $null; $leaf = $null
    if ($InstanceId -match 'VID_([0-9A-Fa-f]{4})') { $vid = $Matches[1].ToUpperInvariant() }
    if ($InstanceId -match 'PID_([0-9A-Fa-f]{4})') { $pidHex = $Matches[1].ToUpperInvariant() }
    if ($InstanceId -match '&MI_([0-9A-Fa-f]{2})') { $mi = $Matches[1].ToUpperInvariant() }
    $parts = $InstanceId -split '\\'
    if ($parts.Count -ge 3) { $leaf = $parts[2] }
    return [ordered]@{ vid = $vid; pid = $pidHex; interfaceNumber = $mi; instanceLeaf = $leaf }
}

function Parse-SerialMeta {
    param([string]$SerialCandidate)
    if ([string]::IsNullOrWhiteSpace($SerialCandidate)) {
        return [ordered]@{ usbSerialNumber = $null; canonicalMac = $null; serialFormat = 'none' }
    }
    if ($SerialCandidate -match '^([0-9A-Fa-f]{2}:){5}[0-9A-Fa-f]{2}$') {
        return [ordered]@{
            usbSerialNumber = $SerialCandidate.ToUpperInvariant()
            canonicalMac = ($SerialCandidate -replace ':', '').ToLowerInvariant()
            serialFormat = 'colon_mac_17'
        }
    }
    if ($SerialCandidate -match '^[0-9A-Fa-f]{12}$') {
        return [ordered]@{
            usbSerialNumber = $SerialCandidate.ToUpperInvariant()
            canonicalMac = $SerialCandidate.ToLowerInvariant()
            serialFormat = 'plain_hex_12'
        }
    }
    return [ordered]@{
        usbSerialNumber = $SerialCandidate
        canonicalMac = $null
        serialFormat = 'other'
    }
}

$pnpDevices = @(Get-PnpDevice -ErrorAction SilentlyContinue | Where-Object {
    $_.InstanceId -match 'VID_303A' -and (!$PresentOnly -or $_.Status -eq 'OK')
})

# First pass: index composite parents so child MI_00 / MI_02 nodes inherit parent's exact USB serial string.
$parentSerialMap = @{}
foreach ($dev in $pnpDevices) {
    $parsed = Parse-VidPid $dev.InstanceId
    if ($null -eq $parsed.interfaceNumber -and $parsed.instanceLeaf -and ($parsed.instanceLeaf -notmatch '&')) {
        $parentSerialMap[$dev.InstanceId.ToUpperInvariant()] = $parsed.instanceLeaf
    }
}

$records = @()
foreach ($dev in $pnpDevices) {
    $id = $dev.InstanceId
    $parsed = Parse-VidPid $id
    $props = Get-DevicePropsMap $id
    $parentId = $props['DEVPKEY_Device_Parent']
    $containerId = $props['DEVPKEY_Device_ContainerId']
    $busDesc = $props['DEVPKEY_Device_BusReportedDeviceDesc']
    $hwIds = @($props['DEVPKEY_Device_HardwareIds'] | Where-Object { $_ })
    $compatIds = @($props['DEVPKEY_Device_CompatibleIds'] | Where-Object { $_ })
    $locationInfo = $props['DEVPKEY_Device_LocationInfo']
    $driverInf = $props['DEVPKEY_Device_DriverInfPath']
    $driverDesc = $props['DEVPKEY_Device_DriverDesc']
    $driverProvider = $props['DEVPKEY_Device_DriverProvider']
    $driverVersion = $props['DEVPKEY_Device_DriverVersion']
    $service = $props['DEVPKEY_Device_Service']
    $deviceDesc = $props['DEVPKEY_Device_DeviceDesc']

    $comPort = $null
    if ($dev.FriendlyName -and ($dev.FriendlyName -match '\((COM\d+)\)')) {
        $comPort = $Matches[1]
    }

    $serialSource = $null
    $serialCandidate = $null
    if ($null -eq $parsed.interfaceNumber -and $parsed.instanceLeaf -and ($parsed.instanceLeaf -notmatch '&')) {
        $serialCandidate = $parsed.instanceLeaf
        $serialSource = 'self_composite_instance_id'
    } elseif ($parentId -and $parentSerialMap.ContainsKey($parentId.ToUpperInvariant())) {
        $serialCandidate = $parentSerialMap[$parentId.ToUpperInvariant()]
        $serialSource = 'parent_composite_instance_id'
    }
    $serialMeta = Parse-SerialMeta $serialCandidate

    $usbModeGuess = 'unknown'
    if ($busDesc -eq 'TinyUSB CDC' -or $busDesc -eq 'ESP32S3_DEV') {
        $usbModeGuess = 'tinyusb_cdc'
    } elseif ($busDesc -eq 'USB JTAG/serial debug unit') {
        $usbModeGuess = 'usb_serial_jtag'
    }

    $records += [ordered]@{
        present = ($dev.Status -eq 'OK')
        status = [string]$dev.Status
        pnpClass = [string]$dev.Class
        friendlyName = [string]$dev.FriendlyName
        deviceDesc = $deviceDesc
        busReportedDeviceDesc = $busDesc
        vid = if ($parsed.vid) { "0x$($parsed.vid)" } else { $null }
        pid = if ($parsed.pid) { "0x$($parsed.pid)" } else { $null }
        hardwareIds = $hwIds
        compatibleIds = $compatIds
        instanceId = $id
        parentInstanceId = $parentId
        containerId = if ($containerId) { [string]$containerId } else { $null }
        usbInterfaceNumber = $parsed.interfaceNumber
        comPort = $comPort
        usbSerialNumber = $serialMeta.usbSerialNumber
        serialSource = $serialSource
        serialFormat = $serialMeta.serialFormat
        canonicalMac = $serialMeta.canonicalMac
        observedUsbMode = $usbModeGuess
        locationInfo = $locationInfo
        driverInf = $driverInf
        driverDesc = $driverDesc
        driverProvider = $driverProvider
        driverVersion = $driverVersion
        service = $service
    }
}

$records = @($records | Sort-Object -Property @{Expression='present';Descending=$true}, canonicalMac, observedUsbMode, usbInterfaceNumber, instanceId)

# Also capture summary of all currently present COM ports on the host (read-only)
$allPresentPorts = @(Get-PnpDevice -Class Ports -Status OK -ErrorAction SilentlyContinue | ForEach-Object {
    $com = $null
    if ($_.FriendlyName -match '\((COM\d+)\)') { $com = $Matches[1] }
    [ordered]@{
        comPort = $com
        friendlyName = $_.FriendlyName
        instanceId = $_.InstanceId
        isEspressif = ($_.InstanceId -match 'VID_303A')
    }
} | Sort-Object comPort)

$payload = [ordered]@{
    timestamp = (Get-Date).ToString('o')
    readOnly = $true
    serialPortOpened = $false
    dataSentToDevice = $false
    deviceStateChanged = $false
    presentOnlyFilter = [bool]$PresentOnly
    counts = [ordered]@{
        espressifTotalNodes = $records.Count
        espressifPresentNodes = @($records | Where-Object { $_.present }).Count
        espressifHistoricalNodes = @($records | Where-Object { !$_.present }).Count
        espressifPresentComPorts = @($records | Where-Object { $_.present -and $_.comPort }).Count
        allHostPresentComPorts = $allPresentPorts.Count
    }
    espressifNodes = $records
    allPresentComPorts = $allPresentPorts
}

$json = $payload | ConvertTo-Json -Depth 10
if ($OutFile) {
    $dir = Split-Path -Parent $OutFile
    if ($dir -and !(Test-Path -LiteralPath $dir)) { New-Item -ItemType Directory -Force -Path $dir | Out-Null }
    [System.IO.File]::WriteAllText($OutFile, $json, [System.Text.UTF8Encoding]::new($false))
}
Write-Output $json
