function Publish-LabCard([string]$verified, [string]$target, [string]$backup, [string]$staged) {
    $expected = (Get-FileHash -LiteralPath $verified -Algorithm SHA256).Hash
    if (Test-Path -LiteralPath $backup) { throw 'Backup already exists.' }
    [IO.File]::Copy($verified, $staged, $false)
    $stream = [IO.File]::Open($staged, [IO.FileMode]::Open, [IO.FileAccess]::ReadWrite, [IO.FileShare]::None)
    try { $stream.Flush($true) } finally { $stream.Dispose() }
    if ((Get-FileHash -LiteralPath $staged -Algorithm SHA256).Hash -ne $expected) { throw 'Staged card mismatch.' }
    if (Test-Path -LiteralPath $target) {
        if ((Get-Item -LiteralPath $target -Force).Attributes -band [IO.FileAttributes]::ReparsePoint) { throw 'Linked target refused.' }
        [IO.File]::Replace($staged, $target, $backup)
    } else {
        [IO.File]::Move($staged, $target)
    }
    if ((Get-FileHash -LiteralPath $target -Algorithm SHA256).Hash -ne $expected) { throw 'Published card mismatch; previous card retained as backup.' }
}
