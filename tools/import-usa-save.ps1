param([switch]$Launch, [switch]$FastTravel)

$ErrorActionPreference = 'Stop'
$lab = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..')).Path
if ((Split-Path -Leaf $lab) -ne 'ArmDucks-PAL-QoL') { throw 'Unexpected lab path' }
$project = Split-Path -Parent $lab
$converter = Join-Path $project 'dw3-save-converter'
$private = Join-Path $converter 'lab-private'
$cli = Join-Path $converter 'src\cli.mjs'
# Resolve the Windows roaming profile even when the lab overrides APPDATA.
$roaming = [Environment]::GetFolderPath([Environment+SpecialFolder]::ApplicationData)
if (!$roaming) { throw 'Windows roaming profile not found.' }
$source = Join-Path $roaming 'DW3Recomp\memcards\slot1.mcd'
$targetDir = Join-Path $lab 'lab-data\profile\DW3Recomp\memcards'
$target = Join-Path $targetDir 'slot1.mcd'
$node = (Get-Command node.exe -ErrorAction Stop).Source
. (Join-Path $PSScriptRoot 'card-publication.ps1')

function Assert-NotLinked([string]$path) {
    if ((Get-Item -LiteralPath $path -Force).Attributes -band [IO.FileAttributes]::ReparsePoint) {
        throw "Linked path refused: $path"
    }
}
function Assert-GameClosed {
    if (Get-Process dw3recomp -ErrorAction SilentlyContinue) {
        throw 'Close the running DW3Recomp instance before importing a card.'
    }
}
function Invoke-Converter([string[]]$arguments) {
    $output = & $node $cli @arguments
    if ($LASTEXITCODE -ne 0) { throw "Converter failed: $($arguments[0])" }
    return ($output | Out-String | ConvertFrom-Json)
}

Assert-GameClosed
foreach ($p in @($lab, $converter, $private, $source, $cli, (Join-Path $lab 'lab-data'), (Join-Path $lab 'lab-data\profile'))) {
    if (!(Test-Path -LiteralPath $p)) { throw "Missing input: $p" }
    Assert-NotLinked $p
}
New-Item -ItemType Directory -Path $targetDir -Force | Out-Null
foreach ($p in @((Join-Path $lab 'lab-data\profile\DW3Recomp'), $targetDir)) { Assert-NotLinked $p }
if (Test-Path -LiteralPath $target) { Assert-NotLinked $target }

$lock = [IO.File]::Open((Join-Path $lab 'lab-data\profile.lock'), [IO.FileMode]::OpenOrCreate, [IO.FileAccess]::ReadWrite, [IO.FileShare]::None)
try {
$stamp = Get-Date -Format 'yyyyMMdd-HHmmss-fff'
$copy = Join-Path $private "usa-copy-$stamp.mcd"
$converted = Join-Path $private "converted-eu-$stamp.mcd"
$backup = Join-Path $targetDir "slot1-before-import-$stamp.mcd"
foreach ($p in @($copy,$converted,$backup)) { if (Test-Path -LiteralPath $p) { throw "Path already exists: $p" } }
$sourceHash = (Get-FileHash -LiteralPath $source -Algorithm SHA256).Hash
$sourceTime = (Get-Item -LiteralPath $source).LastWriteTime
Copy-Item -LiteralPath $source -Destination $copy
if ((Get-FileHash -LiteralPath $copy).Hash -ne $sourceHash) { throw 'Source copy mismatch' }
$info = Invoke-Converter @('inspect', $copy)
if ($info.region -ne 'USA' -or !$info.structurallyValid -or !($info.occupiedSlots -contains $true)) { throw 'Invalid or empty USA card' }
$result = Invoke-Converter @('convert', $copy, $converted, '--experimental')
$verification = Invoke-Converter @('verify', $copy, $converted)
if ($result.region -ne 'EUR' -or !$result.structurallyValid -or !$verification.preservedStateVerified) { throw 'Conversion verification failed' }
Assert-GameClosed
if ((Get-FileHash -LiteralPath $source).Hash -ne $sourceHash) { throw 'USA card changed during import; retry after saving' }
$convertedHash = (Get-FileHash -LiteralPath $converted).Hash
$changed = !(Test-Path -LiteralPath $target) -or (Get-FileHash -LiteralPath $target).Hash -ne $convertedHash
if ($changed) {
    $staged = Join-Path $targetDir "slot1-import-$stamp.pending"
    # Stage on the same volume, flush, and publish in one filesystem operation.
    Assert-GameClosed
    Publish-LabCard $converted $target $backup $staged
}
Write-Host "USA save: $sourceTime | EUR verified | lab updated: $changed"
Write-Host "Converted copy: $converted"
if ($changed -and (Test-Path -LiteralPath $backup)) { Write-Host "Previous lab card: $backup" }
Write-Host "Test card: $target"
} finally {
    $lock.Dispose()
}
if ($Launch) { & (Join-Path $PSScriptRoot 'run-pal-lab.ps1') -XpShare -FastMusic -BattleText instant -FastTravel:$FastTravel }
