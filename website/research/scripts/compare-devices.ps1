#Requires -Version 7.0
<#
.SYNOPSIS
  Dual-board USB identity correlation and descriptor comparison (B-01, strictly read-only).
  Groups present and historical Windows PnP records by normalized 6-byte Base MAC without opening any serial port.
#>
[CmdletBinding()]
param(
    [string]$InputJson,
    [string]$OutFile
)

$ErrorActionPreference = 'Stop'
[Console]::OutputEncoding = [System.Text.UTF8Encoding]::new($false)

if ($InputJson) {
    $enumData = Get-Content -LiteralPath $InputJson -Raw | ConvertFrom-Json
} else {
    $rawJson = & (Join-Path $PSScriptRoot 'usb-enumeration.ps1')
    $enumData = $rawJson | ConvertFrom-Json
}

# Known repository reference mapping (ct.py:20 documents 44:B1:76:A3:2C:08 as monochrome RLCD-4.2)
$knownBoards = @{
    '44b176a32c08' = [ordered]@{
        label = 'Board-A (Monochrome ESP32-S3-RLCD-4.2)'
        evidenceNote = 'Base MAC 44:B1:76:A3:2C:08 recorded in CyberTerm/tools/ct.py:20 and flash-x5.sh:9; TinyUSB COM11 previously reported by maintainer.'
        expectedTinyUsbCom = 'COM11'
    }
    'e8f60aa7a1b8' = [ordered]@{
        label = 'Board-B (Tricolor ESP32-S3-Touch-RLCD-4.2C)'
        evidenceNote = 'Second ESP32-S3 board identified by maintainer as tricolor board (TinyUSB COM13); hardware/partition details remain [D] until B-02+ ROM read.'
        expectedTinyUsbCom = 'COM13'
    }
}

$grouped = @{}
foreach ($node in @($enumData.espressifNodes)) {
    $key = if ($node.canonicalMac) { $node.canonicalMac } else { 'unattributed' }
    if (!$grouped.ContainsKey($key)) {
        $grouped[$key] = @()
    }
    $grouped[$key] += $node
}

$boards = @()
foreach ($mac in ($grouped.Keys | Sort-Object)) {
    $nodes = @($grouped[$mac])
    $tinyNodes = @($nodes | Where-Object { $_.observedUsbMode -eq 'tinyusb_cdc' })
    $usjNodes = @($nodes | Where-Object { $_.observedUsbMode -eq 'usb_serial_jtag' })

    $tinyComposite = $tinyNodes | Where-Object { $null -eq $_.usbInterfaceNumber } | Select-Object -First 1
    $tinyComNode = $tinyNodes | Where-Object { $_.comPort } | Select-Object -First 1
    $usjComposite = $usjNodes | Where-Object { $null -eq $_.usbInterfaceNumber } | Select-Object -First 1
    $usjComNode = $usjNodes | Where-Object { $_.comPort } | Select-Object -First 1
    $usjJtagNode = $usjNodes | Where-Object { $_.usbInterfaceNumber -eq '02' } | Select-Object -First 1

    $presentModes = @()
    if (@($tinyNodes | Where-Object { $_.present }).Count -gt 0) { $presentModes += 'tinyusb_cdc' }
    if (@($usjNodes | Where-Object { $_.present }).Count -gt 0) { $presentModes += 'usb_serial_jtag' }

    $meta = if ($knownBoards.ContainsKey($mac)) { $knownBoards[$mac] } else {
        [ordered]@{ label = "Unknown ESP32-S3 ($mac)"; evidenceNote = 'Not pre-registered in repository.'; expectedTinyUsbCom = $null }
    }

    $boards += [ordered]@{
        canonicalMac = $mac
        colonMac = if ($mac.Length -eq 12) { ($mac.ToUpperInvariant() -replace '(.{2})(?=.)', '$1:') } else { $null }
        boardLabel = $meta.label
        attributionNote = $meta.evidenceNote
        currentlyPresentModes = $presentModes
        tinyUsbMode = [ordered]@{
            observedInPnp = ($tinyNodes.Count -gt 0)
            currentlyPresent = (@($tinyNodes | Where-Object { $_.present }).Count -gt 0)
            vid = if ($tinyComposite) { $tinyComposite.vid } elseif ($tinyComNode) { $tinyComNode.vid } else { $null }
            pid = if ($tinyComposite) { $tinyComposite.pid } elseif ($tinyComNode) { $tinyComNode.pid } else { $null }
            usbSerialNumber = if ($tinyComposite) { $tinyComposite.usbSerialNumber } elseif ($tinyComNode) { $tinyComNode.usbSerialNumber } else { $null }
            serialFormat = if ($tinyComposite) { $tinyComposite.serialFormat } elseif ($tinyComNode) { $tinyComNode.serialFormat } else { $null }
            compositeBusDesc = if ($tinyComposite) { $tinyComposite.busReportedDeviceDesc } else { $null }
            serialInterfaceDesc = if ($tinyComNode) { $tinyComNode.busReportedDeviceDesc } else { $null }
            comPort = if ($tinyComNode) { $tinyComNode.comPort } else { $null }
            containerId = if ($tinyComposite) { $tinyComposite.containerId } elseif ($tinyComNode) { $tinyComNode.containerId } else { $null }
            interfaces = @($tinyNodes | Where-Object { $_.usbInterfaceNumber } | Select-Object -ExpandProperty usbInterfaceNumber -Unique)
            driverInf = if ($tinyComNode) { $tinyComNode.driverInf } else { $null }
            locationInfo = if ($tinyComposite) { $tinyComposite.locationInfo } else { $null }
        }
        usbSerialJtagMode = [ordered]@{
            observedInPnp = ($usjNodes.Count -gt 0)
            currentlyPresent = (@($usjNodes | Where-Object { $_.present }).Count -gt 0)
            vid = if ($usjComposite) { $usjComposite.vid } elseif ($usjComNode) { $usjComNode.vid } else { $null }
            pid = if ($usjComposite) { $usjComposite.pid } elseif ($usjComNode) { $usjComNode.pid } else { $null }
            usbSerialNumber = if ($usjComposite) { $usjComposite.usbSerialNumber } elseif ($usjComNode) { $usjComNode.usbSerialNumber } else { $null }
            serialFormat = if ($usjComposite) { $usjComposite.serialFormat } elseif ($usjComNode) { $usjComNode.serialFormat } else { $null }
            compositeBusDesc = if ($usjComposite) { $usjComposite.busReportedDeviceDesc } else { $null }
            serialInterfaceDesc = if ($usjComNode) { $usjComNode.busReportedDeviceDesc } else { $null }
            comPort = if ($usjComNode) { $usjComNode.comPort } else { $null }
            containerId = if ($usjComposite) { $usjComposite.containerId } elseif ($usjComNode) { $usjComNode.containerId } else { $null }
            interfaces = @($usjNodes | Where-Object { $_.usbInterfaceNumber } | Select-Object -ExpandProperty usbInterfaceNumber -Unique)
            serialDriverInf = if ($usjComNode) { $usjComNode.driverInf } else { $null }
            jtagDriverInf = if ($usjJtagNode) { $usjJtagNode.driverInf } else { $null }
            locationInfo = if ($usjComposite) { $usjComposite.locationInfo } else { $null }
        }
        crossModeChecks = [ordered]@{
            sameVidPidAcrossModes = (
                $tinyComposite -and $usjComposite -and
                $tinyComposite.vid -eq $usjComposite.vid -and
                $tinyComposite.pid -eq $usjComposite.pid
            )
            serialMatchesAfterColonRemoval = (
                $tinyComposite -and $usjComposite -and
                $tinyComposite.canonicalMac -eq $usjComposite.canonicalMac
            )
            containerIdChangesAcrossModes = (
                $tinyComposite -and $usjComposite -and
                $tinyComposite.containerId -ne $usjComposite.containerId
            )
            comPortChangesAcrossModes = (
                $tinyComNode -and $usjComNode -and
                $tinyComNode.comPort -ne $usjComNode.comPort
            )
        }
    }
}

$identityReliabilityMatrix = @(
    [ordered]@{
        field = 'eFuse 6-byte Base MAC (normalized 12-hex) / Node ID v1'
        reliability = 'PRIMARY_CANONICAL_ANCHOR'
        availableInWebSerial = $false
        availableInRom = $true
        availableInOsPnp = $true
        grade = 'A'
        note = 'Factory-burned immutable silicon ID; shared by TinyUSB USB_SERIAL (__MAC__ without colons), hardware USB-Serial/JTAG (with colons), ROM readMac(0x60007044), and CT::Identity Node ID v1.'
    },
    [ordered]@{
        field = 'USB Serial Number String (OS PnP / WebUSB USBDevice.serialNumber)'
        reliability = 'HIGH_AFTER_NORMALIZATION_AUXILIARY_FOR_BOARD_MODEL'
        availableInWebSerial = $false
        availableInRom = $true
        availableInOsPnp = $true
        grade = 'A'
        note = 'Distinguishes physical chip and correlates TinyUSB vs USJ once colons are stripped, but does NOT by itself prove monochrome vs tricolor board model (firmware can also override USB serial).'
    },
    [ordered]@{
        field = 'VID : PID (0x303A : 0x1001)'
        reliability = 'UNRELIABLE_ALONE'
        availableInWebSerial = $true
        availableInRom = $true
        availableInOsPnp = $true
        grade = 'A'
        note = 'Collides identically across BOTH boards (mono and tricolor) AND across BOTH TinyUSB CDC and Hardware USB-Serial/JTAG modes. Only usable as a coarse Espressif filter.'
    },
    [ordered]@{
        field = 'COM Port Name (COM7 / COM11 / COM12 / COM13)'
        reliability = 'AUXILIARY_UNSTABLE_ACROSS_MODES_AND_HOSTS'
        availableInWebSerial = $false
        availableInRom = $false
        availableInOsPnp = $true
        grade = 'A'
        note = 'OS-assigned per USB device instance; changes between TinyUSB CDC and USB-Serial/JTAG on the exact same physical board, and varies across hosts/USB hubs.'
    },
    [ordered]@{
        field = 'Windows ContainerId'
        reliability = 'AUXILIARY_MODE_SCOPED_ONLY'
        availableInWebSerial = $false
        availableInRom = $false
        availableInOsPnp = $true
        grade = 'A'
        note = 'Groups MI_00 and MI_02 within one USB mode, but CHANGES between TinyUSB CDC and USB-Serial/JTAG because serial string and composite descriptors differ.'
    },
    [ordered]@{
        field = 'BusReportedDeviceDesc & MI_02 JTAG Interface'
        reliability = 'AUXILIARY_MODE_DETECTION_ONLY'
        availableInWebSerial = $false
        availableInRom = $false
        availableInOsPnp = $true
        grade = 'A'
        note = 'Distinguishes TinyUSB CDC (ESP32S3_DEV / TinyUSB CDC / no MI_02) from Hardware USB-Serial/JTAG (USB JTAG/serial debug unit / has MI_02), but does NOT identify which board.'
    },
    [ordered]@{
        field = 'USB LocationInfo (Port_# / Hub_#)'
        reliability = 'AUXILIARY_PHYSICAL_SLOT_ONLY'
        availableInWebSerial = $false
        availableInRom = $false
        availableInOsPnp = $true
        grade = 'C'
        note = 'Can tie pre/post re-enumeration on the same hub port while cable is untouched, but breaks immediately if user swaps cables/ports; unavailable to Web Serial.'
    },
    [ordered]@{
        field = 'Web Serial SerialPort Object Identity'
        reliability = 'SESSION_HANDLE_WITHIN_SINGLE_USB_INSTANCE'
        availableInWebSerial = $true
        availableInRom = $false
        availableInOsPnp = $false
        grade = 'B'
        note = 'Pinpoints the exact OS port the user selected in requestPort() within one USB mode, but cannot correlate across a TinyUSB <-> USJ serial-string re-enumeration without MAC/protocol evidence.'
    }
)

$output = [ordered]@{
    generatedAt = (Get-Date).ToString('o')
    readOnly = $true
    serialPortOpened = $false
    dataSentToDevice = $false
    sourceEnumerationTimestamp = $enumData.timestamp
    boardCount = $boards.Count
    boards = $boards
    identityReliabilityMatrix = $identityReliabilityMatrix
}

$json = $output | ConvertTo-Json -Depth 10
if ($OutFile) {
    $dir = Split-Path -Parent $OutFile
    if ($dir -and !(Test-Path -LiteralPath $dir)) { New-Item -ItemType Directory -Force -Path $dir | Out-Null }
    [System.IO.File]::WriteAllText($OutFile, $json, [System.Text.UTF8Encoding]::new($false))
}
Write-Output $json
