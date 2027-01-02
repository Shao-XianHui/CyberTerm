# Explicit target required even when invoked outside cyberterm.ps1.
param(
    [Parameter(Mandatory)][string]$Port,
    [Parameter(Mandatory)][string]$Python,
    [ValidateSet('Mono','4.2C')][string]$Board,
    [switch]$Candidate,
    [string]$Version,
    [switch]$Dev
)
$ErrorActionPreference='Stop'
if (!$Board -or $Port -notmatch '^COM[0-9]+$') { throw 'Expected an explicit board and COM port' }
if ([bool]$Candidate -ne [bool]$Version) { throw 'Candidate requires an exact version' }
if ($Dev -and $Candidate) { throw 'Candidate flash requires strict mode (cannot combine -Dev and -Candidate)' }
$extra=@()
if ($Candidate) { $extra += @('--candidate',$Version) }
if ($Dev) { $extra += '--dev' }
& $Python -B -X utf8 "$PSScriptRoot/direct.py" $Board $Port @extra
if ($LASTEXITCODE) { throw 'USB update stopped. Check the private log before any new attempt.' }
