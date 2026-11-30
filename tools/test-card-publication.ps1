$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'card-publication.ps1')
$dir = Join-Path ([IO.Path]::GetTempPath()) ('dw3-card-test-' + [guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $dir | Out-Null
$verified = Join-Path $dir 'verified.mcd'
$target = Join-Path $dir 'target.mcd'
$backup = Join-Path $dir 'backup.mcd'
$stage = Join-Path $dir 'staged.pending'
[IO.File]::WriteAllBytes($verified, [byte[]](1,2,3))
Publish-LabCard $verified $target $backup $stage
if ([IO.File]::ReadAllBytes($target)[0] -ne 1 -or (Test-Path $backup)) { throw 'Initial publication failed.' }
[IO.File]::WriteAllBytes($verified, [byte[]](4,5,6))
Publish-LabCard $verified $target $backup $stage
if ([IO.File]::ReadAllBytes($target)[0] -ne 4 -or [IO.File]::ReadAllBytes($backup)[0] -ne 1) { throw 'Replacement failed.' }
$rejected = $false
try { Publish-LabCard $verified $target $backup $stage } catch { $rejected = $true }
if (!$rejected -or [IO.File]::ReadAllBytes($backup)[0] -ne 1) { throw 'Existing backup was not protected.' }
Write-Host 'Card publication: 3 checks passed (synthetic files only).'
