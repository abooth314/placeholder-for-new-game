[CmdletBinding()]
param([Parameter(Mandatory=$true)][string]$VerificationDirectory)
$ErrorActionPreference='Stop'
$prototypeRoot=[IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../../..'))
$taskRoot=Join-Path $prototypeRoot 'out/bot-scripting-20261120'
$verification=[IO.Path]::GetFullPath($VerificationDirectory)
if (-not $verification.StartsWith($taskRoot+[IO.Path]::DirectorySeparatorChar,[StringComparison]::OrdinalIgnoreCase)) { throw 'Verification must belong to this workshop.' }
$result=Get-Content -LiteralPath (Join-Path $verification 'result.json') -Raw | ConvertFrom-Json
if (-not $result.passed) { throw 'Keep unresolved failure evidence in place.' }
$qualified=Join-Path $taskRoot 'qualified'
$frames=Join-Path $qualified 'frames'
$holding=Join-Path $prototypeRoot ('out/manual-delete/bot-scripting-'+[DateTime]::UtcNow.ToString('yyyyMMdd-HHmmss-fff'))
New-Item -ItemType Directory -Force $frames,$holding | Out-Null
$journal=[Collections.Generic.List[object]]::new()
function Move-Owned([string]$Source,[string]$Leaf) {
    if (-not (Test-Path -LiteralPath $Source)) { return }
    $absolute=(Resolve-Path -LiteralPath $Source).ProviderPath
    $resolvedTask=(Resolve-Path -LiteralPath $taskRoot).ProviderPath+[IO.Path]::DirectorySeparatorChar
    $destination=[IO.Path]::GetFullPath((Join-Path $holding $Leaf))
    $resolvedHolding=(Resolve-Path -LiteralPath $holding).ProviderPath+[IO.Path]::DirectorySeparatorChar
    if (-not $absolute.StartsWith($resolvedTask,[StringComparison]::OrdinalIgnoreCase) -or
        -not $destination.StartsWith($resolvedHolding,[StringComparison]::OrdinalIgnoreCase)) { throw 'Move escaped verified source/destination ownership.' }
    $item=Get-Item -LiteralPath $absolute -Force
    if ($item.Attributes -band [IO.FileAttributes]::ReparsePoint) { throw 'Refusing to move a reparse point.' }
    try {
        Move-Item -LiteralPath $absolute -Destination $destination -ErrorAction Stop
        $journal.Add([pscustomobject]@{source=$absolute;destination=$destination;moved=$true})
    } catch { $journal.Add([pscustomobject]@{source=$absolute;destination=$destination;moved=$false;reason=$_.Exception.Message}) }
}
$oldTemp=$env:TEMP;$oldTmp=$env:TMP
$temporary=Join-Path $taskRoot 'compression-temp'
New-Item -ItemType Directory -Force $temporary | Out-Null
try {
    $env:TEMP=$temporary;$env:TMP=$temporary
    Add-Type -AssemblyName System.Drawing
    Add-Type -ReferencedAssemblies System.Drawing -TypeDefinition @'
using System;
using System.Drawing;
using System.Security.Cryptography;
public static class BotEvidencePixels {
    public static string Digest(string path) {
        using (var bitmap = new Bitmap(path)) {
            var rgb = new byte[bitmap.Width * bitmap.Height * 3];
            int at = 0;
            for (int y = 0; y < bitmap.Height; ++y)
                for (int x = 0; x < bitmap.Width; ++x) {
                    var pixel = bitmap.GetPixel(x,y);
                    rgb[at++] = pixel.R; rgb[at++] = pixel.G; rgb[at++] = pixel.B;
                }
            using (var digest = SHA256.Create())
                return BitConverter.ToString(digest.ComputeHash(rgb)).Replace("-","");
        }
    }
}
'@
    $frameManifest=@()
    foreach($case in $result.cases) {
        $caseRoot=Join-Path $verification $case.name
        $receipt=Get-Content -LiteralPath (Join-Path $caseRoot 'receipt.json') -Raw | ConvertFrom-Json
        Copy-Item -LiteralPath (Join-Path $caseRoot 'receipt.json') -Destination (Join-Path $qualified ($case.name+'.json'))
        foreach($frame in $receipt.frames) {
            $raw=Join-Path $caseRoot $frame.file
            $row=[ordered]@{case=$case.name;tick=$frame.tick;raw_sha256=(Get-FileHash -LiteralPath $raw).Hash;raw_holding=(Join-Path $holding ($case.name+'-'+$frame.file))}
            $keep=($case.name -eq 'field' -and ($frame.tick -eq 0 -or $frame.tick -eq 180)) -or
                ($case.name -eq 'replacement' -and $frame.tick -eq 180) -or ($case.name -eq 'empty' -and $frame.tick -eq 180)
            if ($keep) {
                $png=Join-Path $frames ($case.name+'-'+$frame.tick+'.png')
                $bitmap=[Drawing.Bitmap]::FromFile($raw)
                try {$bitmap.Save($png,[Drawing.Imaging.ImageFormat]::Png)} finally {$bitmap.Dispose()}
                $before=[BotEvidencePixels]::Digest($raw);$after=[BotEvidencePixels]::Digest($png)
                if ($before -ne $after) {throw 'PNG conversion changed decoded RGB pixels.'}
                $row.png=$png;$row.png_sha256=(Get-FileHash -LiteralPath $png).Hash;$row.decoded_rgb_sha256=$after
            }
            $frameManifest+=[pscustomobject]$row
            Move-Owned $raw ($case.name+'-'+$frame.file)
        }
    }
    $frameManifest | ConvertTo-Json -Depth 8 | Set-Content (Join-Path $qualified 'frames.json')
    foreach($name in @('result.json','tests.json','tests.stdout.txt','tests.stderr.txt')) {
        Copy-Item -LiteralPath (Join-Path $verification $name) -Destination (Join-Path $qualified $name)
    }
    foreach($name in @('native-regressions.json','protected-inputs.json','protected-comparison.json','baseline-status.txt')) {
        Copy-Item -LiteralPath (Join-Path $taskRoot $name) -Destination (Join-Path $qualified $name)
    }
    Copy-Item -LiteralPath (Join-Path $taskRoot 'overlay/overlay-receipt.json') -Destination (Join-Path $qualified 'native-overlay.json')
    Copy-Item -LiteralPath (Join-Path $taskRoot 'build/last-build.json') -Destination (Join-Path $qualified 'warm-build.json')
    foreach($name in @('fixtures','disposable','active-package')) {Move-Owned (Join-Path $verification $name) ('final-'+$name)}
    foreach($name in @('field','courier','empty','fixtures','patch-check')) {Move-Owned (Join-Path $taskRoot $name) ('superseded-'+$name)}
    Get-ChildItem -LiteralPath $taskRoot -Directory -Filter 'verification-*' | Where-Object {$_.FullName -ne $verification} | ForEach-Object {
        $oldResult=Join-Path $_.FullName 'result.json'
        if (Test-Path -LiteralPath $oldResult) {Copy-Item -LiteralPath $oldResult -Destination (Join-Path $qualified ($_.Name+'-result.json'))}
        Move-Owned $_.FullName $_.Name
    }
} finally {$env:TEMP=$oldTemp;$env:TMP=$oldTmp}
Move-Owned $temporary 'compression-temp'
$journal | ConvertTo-Json -Depth 6 | Set-Content (Join-Path $qualified 'holding-journal.json')
$size=(Get-ChildItem -LiteralPath $holding -Recurse -File | Measure-Object -Property Length -Sum).Sum
$summary=[ordered]@{holding=$holding;holding_mib=[math]::Round($size/1MB,2);files_deleted=0;blocked_moves=@($journal|Where-Object {-not $_.moved});retained_cache=(Join-Path $taskRoot 'build');selected_evidence=$qualified;executable_sha256=(Get-FileHash -LiteralPath (Join-Path $taskRoot 'build/bot_workshop.exe')).Hash}
$summary|ConvertTo-Json -Depth 10|Set-Content (Join-Path $qualified 'retention.json')
$summary|ConvertTo-Json -Compress -Depth 6|Write-Output
