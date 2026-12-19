[CmdletBinding()]
param([ValidateRange(1,4)][int]$Jobs=2,[string]$Target='bot_scripting_tests')
$ErrorActionPreference='Stop'
$prototypeRoot=[IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../../..'))
$workshopRoot=[IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'))
$outputRoot=Join-Path $prototypeRoot 'out/bot-scripting-20261120'
New-Item -ItemType Directory -Force $outputRoot | Out-Null
$lockPath=Join-Path $prototypeRoot 'out/native-compiler.lock'
$writer=$null
try {
    $writer=[IO.File]::Open($lockPath,[IO.FileMode]::OpenOrCreate,[IO.FileAccess]::ReadWrite,[IO.FileShare]::None)
} catch { throw 'Another native compiler owns out/native-compiler.lock. Retry after it finishes.' }
try {
    @{owner='bot-scripting';state='compiling';jobs=$Jobs;global_lock='out/native-compiler.lock'} | ConvertTo-Json | Set-Content (Join-Path $outputRoot 'compiler-owner.json')
    & (Join-Path $PSScriptRoot 'prepare-overlay.ps1') -Destination (Join-Path $outputRoot 'overlay')
    & (Join-Path $prototypeRoot 'tools/build.ps1') -CoreOnly -Jobs $Jobs -SourceDirectory $workshopRoot -BuildDirectory (Join-Path $outputRoot 'build') -NoInstall -Target $Target
    $receipt=Get-Content -LiteralPath (Join-Path $outputRoot 'build/last-build.json') -Raw | ConvertFrom-Json
    if (-not $receipt.success) { throw 'Isolated native build receipt reports failure.' }
    foreach($runtimeName in @('libc++.dll','libunwind.dll','libwinpthread-1.dll')) {
        $runtimeSource=Join-Path $prototypeRoot ('.tools/llvm-mingw-20260616-ucrt-x86_64/bin/'+$runtimeName)
        $runtimeTarget=Join-Path $outputRoot ('build/'+$runtimeName)
        if (-not (Test-Path -LiteralPath $runtimeTarget) -or
            (Get-FileHash -LiteralPath $runtimeTarget).Hash -ne (Get-FileHash -LiteralPath $runtimeSource).Hash) {
            Copy-Item -LiteralPath $runtimeSource -Destination $runtimeTarget
        }
    }
} finally {
    @{owner='bot-scripting';state='source-work';compiling=$false} | ConvertTo-Json | Set-Content (Join-Path $outputRoot 'compiler-owner.json')
    $writer.Dispose()
}
