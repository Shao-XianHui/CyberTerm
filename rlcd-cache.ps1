# Reuse the official package index when Arduino CLI's HEAD requests fail.
$ErrorActionPreference = 'Stop'
$localHome=Join-Path $PSScriptRoot '.cyberterm'
$version = (Get-Content "$localHome\ESP32-S3-RLCD-4.2\.github\product.json" -Raw | ConvertFrom-Json).arduino.core
$pkg = (Get-Content "$localHome\data\package_esp32_index.json" -Raw | ConvertFrom-Json).packages | Where-Object name -eq esp32
$platform = $pkg.platforms | Where-Object version -eq $version
if (!$platform) { throw "Run rlcd.ps1 -Setup to refresh the index for $version" }
$cache = (New-Item -ItemType Directory -Path "$localHome\downloads\packages" -Force).FullName
$files = @($platform)
foreach ($dep in $platform.toolsDependencies | Where-Object packager -eq esp32) {
    $tool = $pkg.tools | Where-Object { $_.name -eq $dep.name -and $_.version -eq $dep.version }
    $win = $tool.systems | Where-Object host -match 'mingw' | Sort-Object host -Descending | Select-Object -First 1
    if (!$win) { throw "No Windows archive for $($dep.name)" }
    $files += $win
}
foreach ($file in $files) {
    $name = $file.archiveFileName
    if (!$name -or $name -ne [IO.Path]::GetFileName($name) -or $file.url -notlike 'https://*' -or $file.checksum -notmatch '^SHA-256:([A-Fa-f0-9]{64})$') {
        throw "Unexpected package metadata for $name"
    }
    $expected = $Matches[1]
    $path = Join-Path $cache $name
    if ((Test-Path -LiteralPath $path) -and (Get-FileHash -LiteralPath $path).Hash -eq $expected) { continue }
    Write-Output "Downloading $name"
    & "$env:SystemRoot\System32\curl.exe" -fsSL --retry 3 --retry-all-errors --connect-timeout 20 $file.url -o "$path.part"
    if ($LASTEXITCODE -or (Get-FileHash -LiteralPath "$path.part").Hash -ne $expected) { throw "Download or checksum failed for $name" }
    Move-Item -LiteralPath "$path.part" -Destination $path -Force
}
Write-Output "Verified $($files.Count) ESP32 archives for $version"
