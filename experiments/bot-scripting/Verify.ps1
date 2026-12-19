[CmdletBinding()]
param([switch]$SkipBuild)
$ErrorActionPreference='Stop'
$prototypeRoot=[IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../..'))
$outputRoot=Join-Path $prototypeRoot 'out/bot-scripting-20261120'
$runRoot=Join-Path $outputRoot ('verification-'+[DateTime]::UtcNow.ToString('yyyyMMdd-HHmmss-fff'))
New-Item -ItemType Directory -Force $runRoot | Out-Null
$oldPath=$env:PATH
function Assert-OwnedPath([string]$Path) {
    $absolute=[IO.Path]::GetFullPath($Path)
    $allowed=[IO.Path]::GetFullPath($runRoot)+[IO.Path]::DirectorySeparatorChar
    if (-not ($absolute+[IO.Path]::DirectorySeparatorChar).StartsWith($allowed,[StringComparison]::OrdinalIgnoreCase)) { throw "Not an owned verification path: $absolute" }
    if (Test-Path -LiteralPath $absolute) {
        $resolved=(Resolve-Path -LiteralPath $absolute).ProviderPath
        if (-not ($resolved+[IO.Path]::DirectorySeparatorChar).StartsWith($allowed,[StringComparison]::OrdinalIgnoreCase)) { throw 'Resolved output escaped this verification.' }
        if ((Get-Item -LiteralPath $absolute -Force).Attributes -band [IO.FileAttributes]::ReparsePoint) { throw 'Verification never moves a reparse point.' }
    }
    return $absolute
}
function Copy-Package([string]$Name,[string]$Destination) {
    $target=Assert-OwnedPath $Destination
    New-Item -ItemType Directory -Force $target | Out-Null
    Get-ChildItem -LiteralPath (Join-Path $PSScriptRoot ('packs/'+$Name)) -Force | ForEach-Object { Copy-Item -LiteralPath $_.FullName -Destination $target -Recurse }
}
function Invoke-Preview([string]$Name,[string]$Pack) {
    $destination=Assert-OwnedPath (Join-Path $runRoot $Name)
    New-Item -ItemType Directory -Force $destination | Out-Null
    & $script:executable $prototypeRoot $Pack 'bots.json' (Join-Path $PSScriptRoot 'scenes/duel.json') $destination 1> (Join-Path $destination 'stdout.txt') 2> (Join-Path $destination 'stderr.txt')
    if ($LASTEXITCODE -ne 0) { throw "Native preview failed: $Name ($LASTEXITCODE)" }
    $receipt=Get-Content -LiteralPath (Join-Path $destination 'receipt.json') -Raw | ConvertFrom-Json
    $last=$receipt.frames[-1]
    return [pscustomobject]@{name=$Name;fingerprint=$receipt.package_fingerprint;tick=$last.tick;hits=$last.hits;melee=$last.melee;policies=@($last.actors | ForEach-Object {$_.policy} | Where-Object {$_} | Sort-Object -Unique);errors=($last.actors | Measure-Object -Property errors -Sum).Sum}
}
try {
    if (-not $SkipBuild) {
        & (Join-Path $PSScriptRoot 'tools/build.ps1') -Target bot_scripting_tests
        & (Join-Path $PSScriptRoot 'tools/build.ps1') -Target bot_workshop
    }
    $env:PATH=(Join-Path $prototypeRoot '.tools/llvm-mingw-20260616-ucrt-x86_64/bin')+';'+$env:PATH
    $script:executable=Join-Path $outputRoot 'build/bot_workshop.exe'
    $before=(Get-FileHash -LiteralPath $executable -Algorithm SHA256).Hash
    $testExecutable=Join-Path $outputRoot 'build/bot_scripting_tests.exe'
    & $testExecutable $prototypeRoot $PSScriptRoot (Join-Path $runRoot 'fixtures') 1> (Join-Path $runRoot 'tests.stdout.txt') 2> (Join-Path $runRoot 'tests.stderr.txt')
    if ($LASTEXITCODE -ne 0) { throw "Native policy tests failed ($LASTEXITCODE)." }
    $tests=Get-Content -LiteralPath (Join-Path $runRoot 'fixtures/results.json') -Raw | ConvertFrom-Json
    Copy-Item -LiteralPath (Join-Path $runRoot 'fixtures/results.json') -Destination (Join-Path $runRoot 'tests.json')
    $active=Join-Path $runRoot 'active-package'
    $disposable=Join-Path $runRoot 'disposable'
    New-Item -ItemType Directory -Force $disposable | Out-Null
    Copy-Package 'field' $active
    $cases=@(Invoke-Preview 'field' $active)
    $oldField=Assert-OwnedPath (Join-Path $disposable 'field-package')
    Move-Item -LiteralPath (Assert-OwnedPath $active) -Destination $oldField
    Copy-Package 'courier' $active
    $cases+=Invoke-Preview 'replacement' $active
    $manifestPath=Assert-OwnedPath (Join-Path $active 'bots.json')
    $manifest=Get-Content -LiteralPath $manifestPath -Raw | ConvertFrom-Json
    $oldEntry=Assert-OwnedPath (Join-Path $active $manifest.policies[0].source)
    $newEntry=Assert-OwnedPath (Join-Path $active 'completely-renamed-entry.lua')
    Move-Item -LiteralPath $oldEntry -Destination $newEntry
    $manifest.policies[0].source='completely-renamed-entry.lua'
    [IO.File]::WriteAllText($manifestPath,($manifest|ConvertTo-Json -Depth 20),[Text.UTF8Encoding]::new($false))
    $cases+=Invoke-Preview 'renamed-entry' $active
    $oldCourier=Assert-OwnedPath (Join-Path $disposable 'courier-package')
    Move-Item -LiteralPath (Assert-OwnedPath $active) -Destination $oldCourier
    Copy-Package 'empty' $active
    $cases+=Invoke-Preview 'empty' $active
    Move-Item -LiteralPath (Assert-OwnedPath $active) -Destination (Assert-OwnedPath (Join-Path $disposable 'empty-package'))
    New-Item -ItemType Directory -Force $active | Out-Null
    $cases+=Invoke-Preview 'deleted-package' $active
    $after=(Get-FileHash -LiteralPath $executable -Algorithm SHA256).Hash
    if ($before -ne $after) { throw 'Executable changed during content-only verification.' }
    if ($cases[0].melee -le 0 -or $cases[1].melee -ne 0 -or $cases[3].hits -ne 0 -or $cases[4].melee -ne 0) { throw 'Replacement/deletion outcomes do not match their external policies.' }
    if (@($cases | Where-Object {$_.errors -gt 0}).Count -ne 0) { throw 'A preview policy failed.' }
    [ordered]@{passed=$true;checks=$tests.checks;executable=$executable;sha256_before=$before;sha256_after=$after;content_only=$true;cases=$cases;scope='isolated native World and procedural chart frames; no live game integration'} | ConvertTo-Json -Depth 15 | Set-Content (Join-Path $runRoot 'result.json')
    Write-Output ("Passed {0} checks plus five same-executable policy replacements. Evidence: {1}" -f $tests.checks,$runRoot)
} finally { $env:PATH=$oldPath }
