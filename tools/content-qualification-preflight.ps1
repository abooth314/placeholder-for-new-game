param([switch]$Presentation,[switch]$Simulation,[switch]$Landscape,[switch]$Boundaries)
$ErrorActionPreference='Stop'
$root=Split-Path -Parent $PSScriptRoot
. (Join-Path $PSScriptRoot 'build-common.ps1')
$build=Join-Path $root 'out/build'
$output=Join-Path $root 'out/content-migration-20261118/qualification/preflight'
$tools=Get-CurvedTools (Join-Path $root '.tools') (Join-Path $PSScriptRoot 'setup-toolchain.ps1')
$sources=@('src/content/pack_inputs.cpp','src/content/prepared_lua.cpp','src/content/lua_policy.cpp',
    'src/content/combat_content.cpp','src/content/combat_lua.cpp','src/content/visuals_content.cpp',
    'src/content/visual_scalar.cpp','src/content/visual_icon.cpp','src/world/landscape_data.cpp',
    'src/content/audio_content.cpp','src/content/audio_recipes.cpp','src/audio/score.cpp')
$targets=@($sources | ForEach-Object {"CMakeFiles/curved_domain.dir/$_.obj"})
if($Presentation) {
    $output=Join-Path $output 'presentation'
    $sources=@('src/view/actor_motion.cpp','src/view/actor_rig.cpp','src/view/renderer.cpp','src/view/rune_art.cpp',
        'src/view/spell_art.cpp','src/ui/character_hud.cpp','src/ui/icons.cpp','src/ui/ui.cpp','src/audio/bank.cpp',
        'src/audio/music.cpp','src/audio/audio.cpp','src/audio/scene.cpp','src/audio/ambience.cpp')
    $targets=@($sources | ForEach-Object {"CMakeFiles/curved_presentation.dir/$_.obj"})
    $testSources=[ordered]@{
        'src/content/foundation_tests.cpp'='curved_content_foundation_tests'
        'tests/combat_content_tests.cpp'='curved_combat_content_tests'
        'tests/visual_content_tests.cpp'='curved_visual_content_tests'
        'tests/motion_tests.cpp'='curved_motion_tests'
        'src/audio/content_tests.cpp'='curved_audio_content_tests'
        'tests/content_qualification_tests.cpp'='curved_content_qualification_tests'
        'tests/content_qualification_render.cpp'='curved_content_qualification_render'
    }
    foreach($source in $testSources.Keys) {
        $sources+=$source
        $targets+="CMakeFiles/$($testSources[$source]).dir/$source.obj"
    }
}
if($Simulation) {
    $output=Join-Path $output 'simulation'
    $sources=@('src/sim/tactics.cpp','src/sim/combat_ai.cpp','src/sim/combat_observation.cpp',
        'src/sim/class_actions.cpp','src/sim/class_status.cpp','src/sim/composed_abilities.cpp',
        'src/sim/content_status.cpp','src/sim/combat_effects.cpp','src/sim/combat.cpp','src/sim/spells.cpp',
        'src/sim/aegis.cpp','src/sim/runes.cpp','src/sim/stealth.cpp','src/sim/weapon_action.cpp')
    $targets=@($sources | ForEach-Object {"CMakeFiles/curved_domain.dir/$_.obj"})
}
if($Boundaries) {
    $output=Join-Path $output 'boundaries'
    $sources=@('src/content/catalog.cpp','src/sim/world.cpp','src/sim/objects.cpp')
    $targets=@($sources | ForEach-Object {"CMakeFiles/curved_domain.dir/$_.obj"})
}
if($Landscape) {
    $output=Join-Path $output 'landscape'
    $lane=Read-CurvedJson (Join-Path $root 'out/content-migration-20261118/landscape/ready.json')
    $sources=@($lane.changed_paths | Where-Object {$_ -like 'src/modes/*.cpp'})+
        @('src/world/terrain.cpp','src/world/terrain_sampling.cpp','src/world/structure.cpp','src/assets/mesh.cpp')
    $objectMap=@{}
    $nativePrefix=$root.Replace('\','/')+'/'
    foreach($line in [IO.File]::ReadLines((Join-Path $build 'build.ninja'))) {
        if($line -match '^build ([^:]+\.obj): CXX_COMPILER[^ ]* (.+?\.cpp) \|\|') {
            $nativeTarget=$matches[1]
            $nativeSource=$matches[2].Replace('$:',':').Replace('$ ',' ')
            if($nativeSource.StartsWith($nativePrefix,[StringComparison]::OrdinalIgnoreCase)) {
                $objectMap[$nativeSource.Substring($nativePrefix.Length)]=$nativeTarget
            }
        }
    }
    $targets=@(foreach($source in $sources) {
        if(!$objectMap.ContainsKey($source)) {throw "No existing native object target for $source"}
        $objectMap[$source]
    })
}
function Snapshot-Inputs {
    $paths=@($sources)+@(rg --files src -g '*.hpp')
    foreach($path in ($paths | Sort-Object -Unique)) {
        [ordered]@{path=$path.Replace('\','/');sha256=Get-CurvedHash (Join-Path $root $path)}
    }
}
New-Item -ItemType Directory -Force -Path $output | Out-Null
$before=@(Snapshot-Inputs)
$lock=Enter-CurvedLock (Join-Path $build '.curved-build.lock')
$started=[DateTime]::UtcNow
$oldPath=$env:PATH
$receipt=[ordered]@{schema=1;phase=$(if($Presentation){'stable observer and acceptance object preflight'}elseif($Simulation){'stable combat consumer object preflight'}elseif($Landscape){'stable landscape consumer object preflight'}elseif($Boundaries){'reserved boundary object preflight'}else{'stable content object preflight'});source=$root;build=$build;
    targets=$targets;jobs=4;success=$false;started_utc=$started.ToString('o')}
try {
    $env:PATH=$tools.bin+';'+(Split-Path -Parent $tools.ninja)+';'+$oldPath
    $code=Invoke-CurvedNative $tools.cmake (@('--build',$build,'--parallel','4','--target')+$targets) $root (Join-Path $output 'objects')
    $receipt.exit_code=$code
    $receipt.success=$code -eq 0
    if($code -ne 0) { throw "Native content object preflight failed ($code); logs: $output" }
} finally {
    $receipt.elapsed_seconds=([DateTime]::UtcNow-$started).TotalSeconds
    $receipt.before=$before
    $receipt.after=@(Snapshot-Inputs)
    Write-CurvedJson (Join-Path $output 'receipt.json') $receipt
    $env:PATH=$oldPath
    $lock.Dispose()
}
