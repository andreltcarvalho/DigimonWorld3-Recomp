param([switch]$SmokeTest, [switch]$CurrentUSA, [switch]$PrepareOnly, [switch]$XpShare, [switch]$FastMusic, [switch]$FastTravel, [switch]$QuickBattleResults = $true, [ValidateSet('inherit','fast','instant')][string]$BattleText = 'inherit')

$ErrorActionPreference = 'Stop'
if ($CurrentUSA -and !$SmokeTest) { throw 'CurrentUSA is only supported for disposable smoke tests.' }
if (Get-Process dw3recomp -ErrorAction SilentlyContinue) { throw 'Close DW3Recomp before starting another lab instance.' }
$lab = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..')).Path
if ((Split-Path -Leaf $lab) -ne 'ArmDucks-PAL-QoL') { throw 'Unexpected lab path' }
$source = Join-Path (Split-Path -Parent $lab) 'dw3-save-converter\lab-private'
$exe = Join-Path $lab 'build\pal-check\app\dw3recomp.exe'
$disc = Join-Path $lab 'game\Digimon World 2003 (Europe).cue'
$profile = Join-Path $lab 'lab-data\profile'
$local = Join-Path $lab 'lab-data\local'
$temp = Join-Path $lab 'lab-data\tmp'
$card = Join-Path $profile 'DW3Recomp\memcards\slot1.mcd'
$toolchain = Join-Path $source 'eu-runtime\app\toolchain'
$module = Join-Path $lab 'build\pal-check\dw3game.dll'
foreach ($path in @($exe, $disc)) {
    if (!(Test-Path -LiteralPath $path -PathType Leaf)) { throw "Missing lab input: $path" }
}
foreach ($path in @($lab, (Join-Path $lab 'lab-data'), $profile, (Join-Path $profile 'DW3Recomp'), (Split-Path -Parent $card), $local, $temp)) {
    if (Test-Path -LiteralPath $path) {
        if ((Get-Item -LiteralPath $path -Force).Attributes -band [IO.FileAttributes]::ReparsePoint) { throw "Linked lab path: $path" }
    } else {
        New-Item -ItemType Directory -Path $path | Out-Null
    }
}
if (!(Test-Path -LiteralPath $card)) {
    if ($SmokeTest) { throw 'Import a lab card before running a smoke test.' }
    & (Join-Path $PSScriptRoot 'import-usa-save.ps1')
}
foreach ($path in @($card)) {
    if ((Get-Item -LiteralPath $path -Force).Attributes -band [IO.FileAttributes]::ReparsePoint) { throw "Linked lab file: $path" }
}
if ($SmokeTest) {
    $originalLabCard = $card
    $originalLabHash = (Get-FileHash -LiteralPath $card -Algorithm SHA256).Hash
    $run = Join-Path $lab ('lab-data\smoke-' + [guid]::NewGuid().ToString('N'))
    $profile = Join-Path $run 'profile'
    $local = Join-Path $run 'local'
    $temp = Join-Path $run 'tmp'
    $card = Join-Path $profile 'DW3Recomp\memcards\slot1.mcd'
    New-Item -ItemType Directory -Path $run | Out-Null
    New-Item -ItemType Directory -Path $local,$temp,(Split-Path -Parent $card) -Force | Out-Null
    if ($CurrentUSA) {
        $roaming = [Environment]::GetFolderPath([Environment+SpecialFolder]::ApplicationData)
        if (!$roaming) { throw 'Windows roaming profile not found.' }
        $usa = Join-Path $roaming 'DW3Recomp\memcards\slot1.mcd'
        $usaHash = (Get-FileHash -LiteralPath $usa -Algorithm SHA256).Hash
        $usaCopy = Join-Path $run 'source-usa.mcd'
        [IO.File]::Copy($usa, $usaCopy, $false)
        if ((Get-FileHash -LiteralPath $usaCopy -Algorithm SHA256).Hash -ne $usaHash) { throw 'USA copy mismatch.' }
        $cli = Join-Path (Split-Path -Parent $lab) 'dw3-save-converter\src\cli.mjs'
        & node.exe $cli convert $usaCopy $card --experimental | Out-Null
        if ($LASTEXITCODE -ne 0) { throw 'USA conversion failed.' }
        $verification = & node.exe $cli verify $usaCopy $card | Out-String | ConvertFrom-Json
        if ($LASTEXITCODE -ne 0 -or !$verification.preservedStateVerified) { throw 'USA conversion verification failed.' }
        if ((Get-FileHash -LiteralPath $usa -Algorithm SHA256).Hash -ne $usaHash) { throw 'USA card changed during capture.' }
    } else {
        [IO.File]::Copy($originalLabCard, $card, $false)
        if ((Get-FileHash -LiteralPath $card -Algorithm SHA256).Hash -ne $originalLabHash) { throw 'Smoke card copy mismatch.' }
    }
    Write-Host "Isolated smoke profile: $run"
}
$envMap = @{ APPDATA = $profile; LOCALAPPDATA = $local; TEMP = $temp; TMP = $temp; DW3_TOOLCHAIN = $toolchain; ZIG_GLOBAL_CACHE_DIR = (Join-Path $local 'zig-global'); ZIG_LOCAL_CACHE_DIR = (Join-Path $local 'zig-local') }
if ($SmokeTest) { $envMap['SDL_VIDEODRIVER'] = 'dummy' }
$previous = @{}
foreach ($key in $envMap.Keys) {
    $previous[$key] = [Environment]::GetEnvironmentVariable($key, 'Process')
    [Environment]::SetEnvironmentVariable($key, $envMap[$key], 'Process')
}
$gameArgs = @('--disc', $disc, '--no-config', '--renderer', 'software', '--window-size', '960x720', '--battle-text-speed', $BattleText)
if ($XpShare) { $gameArgs += '--xp-share' }
if ($QuickBattleResults) { $gameArgs += '--quick-battle-results' }
if ($FastTravel) { $gameArgs += '--fast-travel' }
if ($FastMusic) { $gameArgs += @('--fast-forward-music', 'normal', '--fast-forward-speed', '2x') }
if ($SmokeTest) {
    $gameArgs += @('--frames', '3200', '--mute', '--screenshot', (Join-Path $run 'final.bmp'), '--press', 'START@600+20', '--press', 'START@1000+20', '--press', 'CROSS@1200+20', '--press', 'START@1600+20')
    if ($FastMusic) { $gameArgs += @('--audit-ff', '1400', '3000') }
}
Push-Location -LiteralPath $lab
try {
    if (Test-Path -LiteralPath $module -PathType Leaf) {
        $gameArgs += @('--module', $module)
    } else {
        & $exe --disc $disc --no-config --prepare
        if ($LASTEXITCODE -ne 0) { throw "PAL module preparation failed ($LASTEXITCODE)" }
    }
    if ($PrepareOnly) { return }
    & $exe @gameArgs
    if ($LASTEXITCODE -ne 0) { throw "PAL lab execution failed ($LASTEXITCODE)" }
} finally {
    Pop-Location
    foreach ($key in $envMap.Keys) { [Environment]::SetEnvironmentVariable($key, $previous[$key], 'Process') }
    if ($SmokeTest -and (Get-FileHash -LiteralPath $originalLabCard -Algorithm SHA256).Hash -ne $originalLabHash) {
        throw 'Persistent lab card changed during smoke test.'
    }
    if ($CurrentUSA -and (Get-FileHash -LiteralPath $usa -Algorithm SHA256).Hash -ne $usaHash) {
        throw 'Original USA card changed during smoke test.'
    }
}
