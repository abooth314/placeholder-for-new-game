# Editable source for the qualification pack's small CWL1 numeric attachment.
$ErrorActionPreference='Stop'
$root=Split-Path -Parent $PSScriptRoot
$path=Join-Path $root 'tests/fixtures/content-qualification/user/mods/qualification/route.lnd'
$stream=[IO.MemoryStream]::new()
$writer=[IO.BinaryWriter]::new($stream,[Text.Encoding]::UTF8,$true)
try {
    $writer.Write([Text.Encoding]::ASCII.GetBytes('CWL1'))
    $writer.Write([uint32]1)
    $id=[Text.Encoding]::UTF8.GetBytes('qualification/route')
    $writer.Write([uint16]$id.Length); $writer.Write($id)
    $writer.Write([byte]6); $writer.Write([byte]1)
    $writer.Write([uint32]2); $writer.Write([uint32]32)
    $writer.Write([uint32]2)
    foreach($value in @(-6.0,0.0,6.0,0.0)) { $writer.Write([double]$value) }
    $writer.Flush()
    [IO.File]::WriteAllBytes($path,$stream.ToArray())
} finally { $writer.Dispose(); $stream.Dispose() }
