param([switch]$CoreOnly, [string]$ResultsDirectory = 'out/validation/tests', [string]$BuildDirectory = '')
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$outputStorageScript = Join-Path $PSScriptRoot 'output-storage.ps1'
if (Test-Path -LiteralPath $outputStorageScript -PathType Leaf) {
    . $outputStorageScript
    Initialize-ProjectOutputStorage -RepositoryRoot $root
}
$env:PATH = "$(Join-Path $root '.tools/llvm-mingw-20260616-ucrt-x86_64/bin');$env:PATH"
$ctest = Join-Path $root '.tools/cmake-4.1.0-windows-x86_64/bin/ctest.exe'
$build = if ($BuildDirectory) { [IO.Path]::GetFullPath($BuildDirectory) } else {
    Join-Path $root $(if ($CoreOnly) { 'out/core' } else { 'out/build' })
}
if (![IO.Path]::IsPathRooted($ResultsDirectory)) { $ResultsDirectory=Join-Path $root $ResultsDirectory }
New-Item -ItemType Directory -Force -Path $ResultsDirectory | Out-Null
$expected=@('geometry','terrain','values','content','lua','identity','spatial','combat','diplomacy','tactics','possession','replay','bridge_world','budgets','structures','jumping','weapon_input','support_cache','projectile_sweep','collider_kernel','profiling','terrain_kernel')
$expected += 'movement_cache'
$expected+=@('water_mechanics','frontier','spooky','animals','closed_world','class_abilities','building_routes','valley','gulch',
    'combat_learning','typed_policy','autonomous_embodiment','autonomous_checkpoint','autonomous_gulch','network_lobby','team_chat_tactics','arena','bot_policies')
if (!$CoreOnly) {
    $expected += 'mesh_lod'
    $expected += @('training_episodes','guided_training','training_regimen','training_gulch','training_log')
    $expected+=@('water_presentation','camera','recipes','input_settings','console','music','ui_polish','arena_hud','gameplay_polish','mounts',
        'structure_gameplay','coordinates','motion','landscape','spherical_gameplay',
        'policy_loss_gpu','autonomous_complex_gpu','combat_learning_gpu','combat_learning_gpu_cartesian','combat_learning_gpu_bearing',
        'combat_learning_gpu_full_complex','combat_learning_gpu_full_complex_duel','combat_learning_gpu_full_complex_gated')
}
$cache = Join-Path $build 'CMakeCache.txt'
if ((Test-Path -LiteralPath $cache) -and
    (Select-String -LiteralPath $cache -Pattern '^CURVED_BUILD_KILNWATER:BOOL=(1|ON|TRUE|YES|Y)$' -Quiet)) {
    $expected += 'kilnwater'
}
if ((Test-Path -LiteralPath $cache) -and
    (Select-String -LiteralPath $cache -Pattern '^CURVED_BUILD_CINDERLOCK:BOOL=(1|ON|TRUE|YES|Y)$' -Quiet)) {
    $expected += 'cinderlock'
}
if ((Test-Path -LiteralPath $cache) -and
    (Select-String -LiteralPath $cache -Pattern '^CURVED_BUILD_COPPERMERE:BOOL=(1|ON|TRUE|YES|Y)$' -Quiet) -and
    (Test-Path -LiteralPath (Join-Path $root 'src/modes/coppermere/CMakeLists.txt'))) {
    $expected += 'coppermere'
}
if ((Test-Path -LiteralPath $cache) -and
    (Select-String -LiteralPath $cache -Pattern '^CURVED_BUILD_TIDEGLASS:BOOL=(1|ON|TRUE|YES|Y)$' -Quiet)) {
    $expected += 'tideglass'
}
if ((Test-Path -LiteralPath $cache) -and
    (Select-String -LiteralPath $cache -Pattern '^CURVED_BUILD_STORMGLASS:BOOL=(1|ON|TRUE|YES|Y)$' -Quiet)) {
    $expected += 'stormglass'
}
$inventoryText=& $ctest --test-dir $build --show-only=json-v1
if ((Test-Path -LiteralPath $cache) -and
    (Select-String -LiteralPath $cache -Pattern '^CURVED_BUILD_SALTWAKE:BOOL=(1|ON|TRUE|YES|Y)$' -Quiet)) {
    $expected += 'isle_of_conquest'
    if (!$CoreOnly) { $expected += 'training_saltwake' }
}
if ($LASTEXITCODE -ne 0) { throw 'Test inventory failed' }
$inventory=($inventoryText -join [Environment]::NewLine) | ConvertFrom-Json
foreach($name in $expected) { if($name -notin $inventory.tests.name){throw "Required test is missing: $name"} }
$junit=Join-Path $ResultsDirectory 'junit.xml'
& $ctest --test-dir $build --output-on-failure --no-tests=error --timeout 90 --output-junit $junit
$testExit=$LASTEXITCODE
if (!(Test-Path -LiteralPath $junit)) { throw 'No test receipt was generated' }
[xml]$receipt=Get-Content -LiteralPath $junit -Raw
$cases=@($receipt.testsuite.testcase)
foreach($name in $expected) { if(@($cases | Where-Object {$_.name -eq $name}).Count -ne 1){throw "Missing/duplicate test receipt: $name"} }
if($testExit -ne 0 -or [int]$receipt.testsuite.failures -ne 0 -or [int]$receipt.testsuite.disabled -ne 0 -or $receipt.SelectNodes('//skipped').Count -ne 0){throw 'Native tests failed or skipped a required case'}
Write-Host "Verified $($cases.Count) completed test receipts: $junit"
