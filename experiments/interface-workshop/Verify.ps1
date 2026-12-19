param([switch]$SkipBuild)
$ErrorActionPreference='Stop'
$workshopRoot=[IO.Path]::GetFullPath($PSScriptRoot)
$prototypeRoot=[IO.Path]::GetFullPath((Join-Path $workshopRoot '../..'))
. (Join-Path $prototypeRoot 'tools/build-common.ps1')
if (!$SkipBuild) { & (Join-Path $workshopRoot 'Build.ps1'); if (!$?) { throw 'Interface build failed' } }
$executable=Join-Path $prototypeRoot 'out/interface-workshop/build/interface_workshop.exe'
$stamp=[DateTime]::UtcNow.ToString('yyyyMMdd-HHmmss-fff')
$results=Join-CurvedOwnedPath $prototypeRoot "out/interface-workshop/verification-$stamp"
[IO.Directory]::CreateDirectory($results) | Out-Null
$hashBefore=Get-CurvedHash $executable
$savedAudio=$env:SDL_AUDIODRIVER
try {
    $env:SDL_AUDIODRIVER='dummy'
    $field=Join-Path $workshopRoot 'packages/field'
    $replacement=Join-Path $workshopRoot 'packages/replacement'
    $fixture=Join-Path $workshopRoot 'fixtures/battle.json'
    $cases=@(
      @{name='field-gallery';package=$field;arguments=@('--gallery','--width','1280','--height','800')},
      @{name='field-interaction';package=$field;arguments=@('--exercise',(Join-Path $workshopRoot 'fixtures/interaction.json'),'--width','1280','--height','800')},
      @{name='field-compact';package=$field;arguments=@('--exercise',(Join-Path $workshopRoot 'fixtures/compact.json'),'--width','800','--height','600')},
      @{name='field-large-text';package=$field;arguments=@('--exercise',(Join-Path $workshopRoot 'fixtures/compact.json'),'--width','1280','--height','800','--scale','1.5')}
    )
    foreach ($case in $cases) {
        $output=Join-Path $results $case.name
        $arguments=@('--package',$case.package,'--fixture',$fixture,'--output',$output,'--hidden')+$case.arguments
        $code=Invoke-CurvedNative $executable $arguments $prototypeRoot (Join-Path $results ($case.name+'-run'))
        if ($code) { throw "Interface case failed: $($case.name); see $results" }
    }
    # Replace every package file at the same runtime path. No compiler, build
    # tool, game profile, installed content or player launcher participates.
    $slot=Join-Path $results 'replacement-slot'
    Copy-Item -LiteralPath $field -Destination $slot -Recurse
    $code=Invoke-CurvedNative $executable @('--package',$slot,'--fixture',$fixture,'--output',(Join-Path $results 'before-replacement'),'--exercise',(Join-Path $workshopRoot 'fixtures/compact.json'),'--hidden') $prototypeRoot (Join-Path $results 'before-replacement-run')
    if ($code) { throw 'Initial replacement slot failed' }
    $slotFull=[IO.Path]::GetFullPath($slot)
    $holding=Join-CurvedOwnedPath $prototypeRoot "out/interface-workshop/verification-$stamp/superseded-field-package"
    if (!$slotFull.StartsWith($results+[IO.Path]::DirectorySeparatorChar,[StringComparison]::OrdinalIgnoreCase)) { throw 'Replacement slot escaped its owner' }
    Move-Item -LiteralPath $slotFull -Destination $holding
    Copy-Item -LiteralPath $replacement -Destination $slot -Recurse
    $code=Invoke-CurvedNative $executable @('--package',$slot,'--fixture',$fixture,'--output',(Join-Path $results 'after-replacement'),'--exercise',(Join-Path $workshopRoot 'fixtures/replacement.json'),'--hidden') $prototypeRoot (Join-Path $results 'after-replacement-run')
    if ($code) { throw 'Replacement interface failed' }
    # Exercise the actual reload/swap and listener retirement in one process,
    # including a missing package and a presenter whose plan is invalid.
    $broken=Join-Path $results 'invalid-package'
    Copy-Item -LiteralPath $replacement -Destination $broken -Recurse
    [IO.File]::WriteAllText((Join-Path $broken 'desk.lua'),'return function() return {document="absent",patches={},requests={}} end',[Text.UTF8Encoding]::new($false))
    $live=Join-Path $results 'live-reload.json'
    Write-CurvedJson $live @{steps=@(
      @{click='title-settings';expect_document='settings'},
      @{reload_package=(Join-Path $results 'missing-package');expect_reload=$false;expect_document='settings'},
      @{reload_package=$broken;expect_reload=$false;expect_document='settings'},
      @{click='open-audio';expect_document='audio'},
      @{reload_package=$replacement;expect_reload=$true;expect_document='desk';capture='replacement-live'},
      @{click='hold-training';expect_accepted=$true},
      @{click='telemetry-tab';expect_document='telemetry'},
      @{reload_package=$field;expect_reload=$true;expect_document='title'},
      @{click='title-battlefields';expect_document='battlefields';capture='field-restored'}
    )}
    $code=Invoke-CurvedNative $executable @('--package',$field,'--fixture',$fixture,'--output',(Join-Path $results 'live-reload'),'--exercise',$live,'--hidden') $prototypeRoot (Join-Path $results 'live-reload-run')
    if ($code) { throw 'Live replacement / failed-reload retention failed' }
    $geometryChecks=0
    foreach ($directory in @('field-gallery','field-interaction','field-compact','field-large-text','after-replacement','live-reload')) {
        foreach ($file in Get-ChildItem -LiteralPath (Join-Path $results $directory) -Filter '*.json' -File) {
            if ($file.Name -eq 'result.json') { continue }
            $geometry=Read-CurvedJson $file.FullName
            foreach ($node in $geometry.elements) {
                if ($node.id -eq 'frame') {
                    if ($node.x -lt -1 -or $node.y -lt -1 -or $node.x+$node.width -gt $geometry.width+1 -or $node.y+$node.height -gt $geometry.height+1) { throw "Frame escaped viewport: $($file.FullName)" }
                    $geometryChecks++
                }
                if ($node.id -eq 'content') {
                    if ($node.scroll_width -gt $node.client_width+1) { throw "Horizontal interface overflow: $($file.FullName)" }
                    $geometryChecks++
                }
            }
        }
    }
    $hashAfter=Get-CurvedHash $executable
    if ($hashBefore -ne $hashAfter) { throw 'Interface executable changed during replacement' }
    Write-CurvedJson (Join-Path $results 'verification.json') @{success=$true;executable_sha256_before=$hashBefore;executable_sha256_after=$hashAfter;same_executable=$true;replaced_directory=$slot;live_reload=$true;failed_reload_retained_previous=$true;geometry_checks=$geometryChecks;native_game_dependency=$false;physical_controller_tested=$false;audio_listening_tested=$false}
    Write-Host "PASS: external package replacement with unchanged executable. Evidence: $results"
} finally { $env:SDL_AUDIODRIVER=$savedAudio }
