# Exercise the production wrappers against a tiny real C++ project. All edits,
# compiler failures, corrupted bundles, logs and receipts stay in this fixture.
param([string]$ResultsDirectory = '')
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'build-common.ps1')
$repo = Split-Path -Parent $PSScriptRoot
$fixture = if ($ResultsDirectory) { Join-CurvedOwnedPath $repo $ResultsDirectory } else {
    Join-Path $repo ('out/workflow-tests/' + (Get-Date -Format 'yyyyMMdd-HHmmss') + '-' + [guid]::NewGuid().ToString('N').Substring(0,8))
}
$outBoundary = [IO.Path]::GetFullPath((Join-Path $repo 'out')).TrimEnd('\','/') + [IO.Path]::DirectorySeparatorChar
if (!$fixture.StartsWith($outBoundary, [StringComparison]::OrdinalIgnoreCase)) { throw 'Workflow test output must be under repository out/' }
foreach ($relative in @('out/playtest','out/valley-playtest','out/coppermere-playtest')) {
    $reserved = [IO.Path]::GetFullPath((Join-Path $repo $relative))
    if ($fixture -ieq $reserved -or $fixture.StartsWith($reserved + [IO.Path]::DirectorySeparatorChar, [StringComparison]::OrdinalIgnoreCase)) {
        throw "Workflow tests must not write in player-owned $relative"
    }
}
if (Test-Path -LiteralPath $fixture) { throw "Workflow test output already exists; preserve it and choose a fresh directory: $fixture" }
$live = Join-CurvedOwnedPath $fixture 'live'
$build = Join-CurvedOwnedPath $fixture 'build'
$playtest = Join-CurvedOwnedPath $fixture 'playtest'
[IO.Directory]::CreateDirectory($live) | Out-Null
$script:checks = [Collections.Generic.List[string]]::new()
$script:runs = [Collections.Generic.List[object]]::new()
$shell = Join-Path $env:SystemRoot 'System32/WindowsPowerShell/v1.0/powershell.exe'

function Assert-Workflow([bool]$Condition, [string]$Message) {
    if (!$Condition) { throw "Workflow assertion failed: $Message" }
    $script:checks.Add($Message)
    Write-Host "PASS $Message"
}
function Write-Fixture([string]$Relative, [string]$Text) {
    $path = Join-CurvedOwnedPath $live $Relative
    [IO.Directory]::CreateDirectory((Split-Path -Parent $path)) | Out-Null
    [IO.File]::WriteAllText($path, $Text, [Text.UTF8Encoding]::new($false))
}
function Invoke-Wrapper([string]$Label, [string]$Script, [string[]]$Arguments, [switch]$Fails) {
    $log = Join-CurvedOwnedPath $fixture ($Label + '.log')
    $program = $shell
    if ([IO.Path]::GetExtension($Script) -ieq '.bat') {
        $program = $env:ComSpec
        $argumentText = '/d /s /c "' + ((@($Script) + $Arguments | ForEach-Object { ConvertTo-CurvedNativeArgument $_ }) -join ' ') + '"'
    } else {
        $argumentText = (@('-NoProfile','-ExecutionPolicy','Bypass','-File',$Script) + $Arguments | ForEach-Object { ConvertTo-CurvedNativeArgument $_ }) -join ' '
    }
    $process = Start-Process -FilePath $program -ArgumentList $argumentText -WindowStyle Hidden -PassThru -RedirectStandardOutput ($log + '.stdout') -RedirectStandardError ($log + '.stderr')
    try { $null = $process.Handle; $process.WaitForExit(); $process.Refresh(); $code = $process.ExitCode }
    finally { $process.Dispose() }
    [IO.File]::WriteAllText($log, [IO.File]::ReadAllText($log + '.stdout') + "`n" + [IO.File]::ReadAllText($log + '.stderr'))
    $script:runs.Add([pscustomobject]@{label=$Label; exit_code=$code; expected_failure=[bool]$Fails; log=$log})
    Write-CurvedJson (Join-Path $fixture 'runs.json') @($script:runs.ToArray())
    Assert-Workflow $(if ($Fails) { $code -ne 0 } else { $code -eq 0 }) "$Label exit status (actual $code)"
    return $log
}
function Run-Build([string]$Label, [string[]]$Extra = @(), [switch]$Fails) {
    $arguments = @('-SourceDirectory',$live,'-BuildDirectory',$build,'-ToolchainDirectory',(Join-Path $repo '.tools'),'-NoInstall') + $Extra
    $log = Invoke-Wrapper $Label (Join-Path $PSScriptRoot 'build.ps1') $arguments -Fails:$Fails
    if (!$Fails) { Write-CurvedJson (Join-Path $fixture ($Label + '.build.json')) (Read-CurvedJson (Join-Path $build 'last-build.json')) }
    return $log
}
function Run-Playtest([string]$Label, [string[]]$Extra = @(), [switch]$Fails, [switch]$DesktopLauncher) {
    $arguments = @('-Agent','-SourceDirectory',$live,'-PlaytestDirectory',$playtest,'-PrepareOnly') + $Extra
    $scriptPath = if ($DesktopLauncher) { Join-Path $repo 'Playtest_Prototype.bat' } else { Join-Path $PSScriptRoot 'playtest.ps1' }
    $log = Invoke-Wrapper $Label $scriptPath $arguments -Fails:$Fails
    if (!$Fails) {
        $last = Read-CurvedJson (Join-Path $playtest 'last-preparation.json')
        Write-CurvedJson (Join-Path $fixture ($Label + '.preparation.json')) (Read-CurvedJson (Join-Path $last.report 'preparation.json'))
    }
    return $log
}
function Object-Times([string]$Directory) {
    return [pscustomobject]@{
        main=[IO.File]::GetLastWriteTimeUtc((Join-Path $Directory 'CMakeFiles/curved_world.dir/src/main.cpp.obj')).Ticks
        other=[IO.File]::GetLastWriteTimeUtc((Join-Path $Directory 'CMakeFiles/curved_world.dir/src/other.cpp.obj')).Ticks
    }
}
function Assert-Result([string]$Exe, [int]$Expected, [string]$Label) {
    $actual = @(& $Exe)
    Assert-Workflow ($LASTEXITCODE -eq 0 -and $actual.Count -eq 1 -and $actual[0] -ceq "$Expected") $Label
}
function Assert-CompileWork([string]$ReceiptName, [int]$Expected, [string]$ObjectSuffix, [string]$Label) {
    $work = (Read-CurvedJson (Join-Path $fixture $ReceiptName)).native_work
    Assert-Workflow ($work.compile_count -eq $Expected -and @($work.compiler_inputs).Count -eq $Expected -and
        $work.total_steps -eq ($work.compile_count + $work.link_count + $work.resource_count + $work.other_step_count)) $Label
    if ($ObjectSuffix) {
        Assert-Workflow ($work.compiler_inputs[0].object.EndsWith($ObjectSuffix, [StringComparison]::Ordinal)) "$Label identifies the actual translation unit"
    }
}

try {
    foreach ($directory in @('src','tests','cmake','assets','docs','notices','tools','user/mods/fixture')) {
        [IO.Directory]::CreateDirectory((Join-CurvedOwnedPath $live $directory)) | Out-Null
    }
    foreach ($file in @('build.ps1','build-common.ps1','setup-toolchain.ps1','playtest.ps1')) {
        Copy-Item -LiteralPath (Join-Path $PSScriptRoot $file) -Destination (Join-CurvedOwnedPath $live ('tools/' + $file))
    }
    Write-Fixture 'CMakeLists.txt' @'
cmake_minimum_required(VERSION 3.25)
project(CurvedWorkflowFixture LANGUAGES C CXX RC)
option(CURVED_BUILD_CLIENT "Fixture option" ON)
include(cmake/options.cmake)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/cmake/version.txt")
file(APPEND "${CMAKE_BINARY_DIR}/configure-events.txt" "configured\n")
add_executable(curved_world src/main.cpp src/other.cpp src/fixture.rc)
add_executable(workflow_interface_contract EXCLUDE_FROM_ALL
  experiments/interface-workshop/src/tests.cpp experiments/interface-workshop/src/fixture_host.cpp)
set_property(TARGET curved_world PROPERTY LINK_DEPENDS "${CMAKE_SOURCE_DIR}/cmake/link-input.txt")
add_custom_command(OUTPUT "${CMAKE_BINARY_DIR}/workflow-content.stamp"
  COMMAND "${CMAKE_COMMAND}" -E touch "${CMAKE_BINARY_DIR}/workflow-content.stamp"
  DEPENDS "${CMAKE_SOURCE_DIR}/cmake/custom-input.txt" COMMENT "Refreshing fixture stamp")
add_custom_target(workflow_content DEPENDS "${CMAKE_BINARY_DIR}/workflow-content.stamp")
add_dependencies(curved_world workflow_content)
install(TARGETS curved_world RUNTIME DESTINATION . COMPONENT Runtime)
install(FILES README.md THIRD_PARTY_NOTICES.md DESTINATION . COMPONENT Runtime)
install(DIRECTORY assets docs notices user DESTINATION . COMPONENT Runtime)
install(DIRECTORY src/modes/fixture/content/ DESTINATION assets/mode-fixture COMPONENT Runtime)
'@
    Write-Fixture 'src/main.cpp' "#include <cstdio>`n#include `"value.hpp`"`nint other();`nint main() { std::printf(`"%d\n`", BASE_VALUE + other()); }`n"
    Write-Fixture 'src/other.cpp' "int other() { return 3; }`n"
    Write-Fixture 'src/value.hpp' "#define BASE_VALUE 7`n"
    Write-Fixture 'src/fixture.rc' '1 RCDATA { 1, 2, 3 }'
    Write-Fixture 'experiments/interface-workshop/src/tests.cpp' 'int main() { return 0; }'
    Write-Fixture 'experiments/interface-workshop/src/fixture_host.cpp' 'void fixture_host() {}'
    Write-Fixture 'experiments/interface-workshop/src/fixture_host.hpp' '// Fixture host header.'
    Write-Fixture 'experiments/interface-workshop/fixtures/battle.json' '{"battle":1}'
    Write-Fixture 'experiments/interface-workshop/packages/field/interface.json' '{"schema":1}'
    Write-Fixture 'experiments/interface-workshop/packages/field/retired.txt' 'Retired fixture.'
    Write-Fixture 'src/modes/fixture/content/pack.json' '{"schema":1,"api":1,"id":"fixture_mode"}'
    Write-Fixture 'src/modes/fixture/content/values.json' '{"value":1}'
    Write-Fixture 'src/modes/fixture/content/retired.json' '{"retired":true}'
    Write-Fixture 'cmake/options.cmake' "set(FIXTURE_OPTION 1)`n"
    Write-Fixture 'cmake/version.txt' "1`n"
    Write-Fixture 'cmake/link-input.txt' 'Link-only dependency, version 1.'
    Write-Fixture 'cmake/custom-input.txt' 'Custom-step dependency, version 1.'
    Write-Fixture 'cmake/dependencies.lock.json' '{"schema":1,"dependencies":[]}'
    Write-Fixture 'README.md' 'Incremental build fixture.'
    Write-Fixture 'THIRD_PARTY_NOTICES.md' 'Fixture; bundled toolchain notices still apply.'
    Write-Fixture 'docs/fixture.md' 'Documentation is a source input.'
    Write-Fixture 'notices/fixture.txt' 'Fixture notice.'
    Write-Fixture 'assets/current.json' '{"value":1}'
    Write-Fixture 'assets/retired.json' '{"value":"retire me"}'
    Write-Fixture 'assets/valley/pack.json' '{"schema":1,"id":"valley"}'
    Write-Fixture 'user/enabled-mods.json' '{"schema":1,"enabled":["fixture"]}'
    Write-Fixture 'user/mods/fixture/pack.json' '{"schema":1,"id":"fixture"}'

    $linkTarget = Join-CurvedOwnedPath $fixture 'link-target'
    $null = [IO.Directory]::CreateDirectory($linkTarget)
    $junction = Join-CurvedOwnedPath $live 'assets/linked'
    $null = New-Item -Path $junction -ItemType Junction -Target $linkTarget
    try {
        $rejected = $false
        try { $null = @(Get-CurvedSourceManifest $live) }
        catch { $rejected = $_.Exception.Message -like 'Cannot snapshot a linked path:*' }
        Assert-Workflow $rejected 'source manifests reject directory junctions'
        $rejected = $false
        try { $null = Join-CurvedOwnedPath $live 'assets/linked/missing.json' }
        catch { $rejected = $_.Exception.Message -like 'Cannot snapshot a linked path:*' }
        Assert-Workflow $rejected 'owned paths reject a junction before probing its children'
        $tag = { param([string]$Hex) [Convert]::ToUInt32($Hex, 16) }
        Assert-Workflow ([Curved.Build.ReparsePoints]::IsCloudPlaceholder((& $tag '9000001A')) -and
            [Curved.Build.ReparsePoints]::IsCloudPlaceholder((& $tag '9000F01A')) -and
            [Curved.Build.ReparsePoints]::IsCloudPlaceholder((& $tag '80000021')) -and
            [Curved.Build.ReparsePoints]::IsCloudPlaceholder((& $tag '80000015')) -and
            ![Curved.Build.ReparsePoints]::IsCloudPlaceholder((& $tag 'A000000C')) -and
            ![Curved.Build.ReparsePoints]::IsCloudPlaceholder((& $tag '8000001B'))) 'only cloud placeholder tags bypass the link rejection'
    } finally { [IO.Directory]::Delete($junction) }

    $null = Run-Build '01-first'
    Assert-CompileWork '01-first.build.json' 2 '' 'first build counts two native compiler inputs'
    $work = (Read-CurvedJson (Join-Path $fixture '01-first.build.json')).native_work
    Assert-Workflow ($work.link_count -eq 1 -and $work.resource_count -eq 1 -and $work.other_step_count -eq 1) 'links, resources and custom steps are separate from C++ compilation'
    Assert-Workflow ((Read-CurvedJson (Join-Path $build 'last-build.json')).configure_ran) 'first build explicitly configures'
    Assert-Result (Join-Path $build 'curved_world.exe') 10 'first compiled behavior'
    $first = Object-Times $build
    $log = Run-Build '02-unchanged'
    $second = Object-Times $build
    Assert-CompileWork '02-unchanged.build.json' 0 '' 'unchanged native build reports zero compiler inputs'
    Assert-Workflow ((Read-CurvedJson (Join-Path $fixture '02-unchanged.build.json')).native_work.total_steps -eq 0) 'unchanged native build reports zero Ninja steps'
    Assert-Workflow (!(Read-CurvedJson (Join-Path $build 'last-build.json')).configure_ran) 'compatible build skips explicit configure'
    Assert-Workflow ($first.main -eq $second.main -and $first.other -eq $second.other -and (Get-Content -LiteralPath $log -Raw) -match 'ninja: no work to do') 'unchanged build preserves both object timestamps'

    Write-Fixture 'src/other.cpp' "int other() { return 4; }`n"
    $null = Run-Build '03-cpp-edit'
    $third = Object-Times $build
    Assert-CompileWork '03-cpp-edit.build.json' 1 'src/other.cpp.obj' 'CPP edit reports one compiler input'
    Assert-Workflow ($third.main -eq $second.main -and $third.other -gt $second.other) 'CPP edit rebuilds only its translation unit'
    Assert-Result (Join-Path $build 'curved_world.exe') 11 'CPP edit reaches executable'
    Write-Fixture 'src/value.hpp' "#define BASE_VALUE 9`n"
    $null = Run-Build '04-header-edit'
    $fourth = Object-Times $build
    Assert-CompileWork '04-header-edit.build.json' 1 'src/main.cpp.obj' 'header edit reports its one native consumer'
    Assert-Workflow ($fourth.main -gt $third.main -and $fourth.other -eq $third.other) 'header edit rebuilds only its consumer'
    Assert-Result (Join-Path $build 'curved_world.exe') 13 'header edit reaches executable'
    $configureCount = @(Get-Content -LiteralPath (Join-Path $build 'configure-events.txt')).Count
    Write-Fixture 'cmake/options.cmake' "set(FIXTURE_OPTION 2)`n"
    $null = Run-Build '05-cmake-include'
    Assert-Workflow (@(Get-Content -LiteralPath (Join-Path $build 'configure-events.txt')).Count -gt $configureCount -and !(Read-CurvedJson (Join-Path $build 'last-build.json')).configure_ran) 'Ninja regenerates a changed CMake include'
    $configureCount = @(Get-Content -LiteralPath (Join-Path $build 'configure-events.txt')).Count
    Write-Fixture 'cmake/version.txt' "2`n"
    $null = Run-Build '06-configure-dependency'
    Assert-Workflow (@(Get-Content -LiteralPath (Join-Path $build 'configure-events.txt')).Count -gt $configureCount) 'registered data input triggers CMake regeneration'
    Write-Fixture 'cmake/custom-input.txt' 'Custom-step dependency, version 2.'
    $null = Run-Build '06a-custom-only'
    Assert-CompileWork '06a-custom-only.build.json' 0 '' 'custom work reports zero compiler inputs'
    $work = (Read-CurvedJson (Join-Path $fixture '06a-custom-only.build.json')).native_work
    Assert-Workflow ($work.other_step_count -eq 1 -and $work.total_steps -eq 1) 'one real custom step is counted independently'
    Write-Fixture 'cmake/link-input.txt' 'Link-only dependency, version 2.'
    $null = Run-Build '06b-link-only'
    Assert-CompileWork '06b-link-only.build.json' 0 '' 'link-only work reports zero compiler inputs'
    $work = (Read-CurvedJson (Join-Path $fixture '06b-link-only.build.json')).native_work
    Assert-Workflow ($work.link_count -eq 1 -and $work.total_steps -eq 1) 'one real link step is counted independently'
    $null = Run-Build '07-debug' @('-Configuration','Debug')
    Assert-Workflow ((Read-CurvedJson (Join-Path $build 'last-build.json')).configure_ran) 'changed configuration explicitly reconfigures'
    $null = Run-Build '08-core' @('-CoreOnly')
    Assert-Workflow ((Read-CurvedJson (Join-Path $build 'last-build.json')).configure_ran) 'changed client option explicitly reconfigures'
    $null = Run-Build '09-client'
    $null = Run-Build '10-forced' @('-Configure')
    Assert-Workflow ((Read-CurvedJson (Join-Path $build 'last-build.json')).configure_ran) 'forced configure remains available'
    $lock = Enter-CurvedLock (Join-Path $build '.curved-build.lock')
    try { $log = Run-Build '11-locked' @() -Fails }
    finally { $lock.Dispose() }
    Assert-Workflow ((Get-Content -LiteralPath $log -Raw) -match 'Another writer owns') 'concurrent writer is refused'
    Write-Fixture 'src/other.cpp' "this is a deliberate compiler error`n"
    $null = Run-Build '12-compiler-failure' @() -Fails
    Write-Fixture 'src/other.cpp' "int other() { return 4; }`n"
    $null = Run-Build '13-recovery'
    Assert-Result (Join-Path $build 'curved_world.exe') 13 'failed compile releases lock and recovery succeeds'

    $null = Run-Playtest '14-first-source-copy'
    $current = Read-CurvedJson (Join-Path $playtest 'current.json')
    $privateBuild = Join-Path $current.owner 'build'
    $beforeTimes = Object-Times $privateBuild
    $beforeHash = Get-CurvedHash (Join-Path $privateBuild 'curved_world.exe')
    $beforeBundle = Join-Path $playtest ('bundles/' + $current.build_id)
    $settings = Join-CurvedOwnedPath $playtest 'profile/settings.json'
    [IO.File]::WriteAllText($settings, '{"volume":0.37}')
    [IO.File]::SetLastWriteTimeUtc((Join-Path $live 'src/main.cpp'), [DateTime]::new(2000,1,1))
    $null = Run-Playtest '15-source-cache-hit'
    Assert-CompileWork '15-source-cache-hit.preparation.json' 0 '' 'verified playtest cache reports zero compiler inputs'
    $preparation = Read-CurvedJson (Join-Path $fixture '15-source-cache-hit.preparation.json')
    Assert-Workflow (!$preparation.native_work.ninja_invoked -and $preparation.installed_content_files -eq 0 -and $preparation.copied_content_files -eq 0) 'verified cache neither invokes Ninja nor copies or installs content'
    $last = Read-CurvedJson (Join-Path $playtest 'last-preparation.json')
    $afterTimes = Object-Times $privateBuild
    Assert-Workflow ($last.mode -ceq 'verified-cache' -and $beforeTimes.main -eq $afterTimes.main -and $beforeTimes.other -eq $afterTimes.other) 'timestamp-only source changes reuse the verified bundle without invoking the compiler'
    $null = Run-Playtest '15a-desktop-launcher' @() -DesktopLauncher
    Assert-CompileWork '15a-desktop-launcher.preparation.json' 0 '' 'real desktop batch path reports zero compiler inputs on an unchanged warm run'
    $last = Read-CurvedJson (Join-Path $playtest 'last-preparation.json')
    $launch = Read-CurvedJson (Join-Path $last.report 'launch.json')
    Assert-Workflow ($last.mode -ceq 'verified-cache' -and $launch.prepared_only -and
        $launch.user_directory -ieq (Join-Path $playtest 'profile')) 'desktop batch forwards Agent, isolated output and PrepareOnly without starting the player'
    $privateSource = Join-Path $current.owner 'source'
    $workshopSource = Join-Path $privateSource 'experiments/interface-workshop/src/fixture_host.cpp'
    $workshopTimestamp = [IO.File]::GetLastWriteTimeUtc($workshopSource).Ticks
    Assert-Workflow ((Test-Path -LiteralPath $workshopSource) -and
        (Test-Path -LiteralPath (Join-Path $privateSource 'experiments/interface-workshop/fixtures/battle.json')) -and
        (Test-Path -LiteralPath (Join-Path $privateSource 'experiments/interface-workshop/packages/field/interface.json'))) 'private CMake source includes interface test sources and package fixtures'
    Write-Fixture 'experiments/interface-workshop/src/tests.cpp' "int main() { return 0; } // Edited test source.`n"
    Write-Fixture 'experiments/interface-workshop/packages/field/interface.json' '{"schema":1,"edited":true}'
    Remove-Item -LiteralPath (Join-CurvedOwnedPath $live 'experiments/interface-workshop/packages/field/retired.txt')
    $null = Run-Playtest '15b-interface-workshop-only'
    Assert-CompileWork '15b-interface-workshop-only.preparation.json' 0 '' 'workshop-only edits do not compile the game'
    $workshopCurrent = Read-CurvedJson (Join-Path $playtest 'current.json')
    Assert-Workflow ($workshopCurrent.source_sha256 -cne $current.source_sha256 -and
        (Get-Content -LiteralPath (Join-Path $privateSource 'experiments/interface-workshop/src/tests.cpp') -Raw) -match 'Edited test source' -and
        (Get-Content -LiteralPath (Join-Path $privateSource 'experiments/interface-workshop/packages/field/interface.json') -Raw) -ceq '{"schema":1,"edited":true}' -and
        !(Test-Path -LiteralPath (Join-Path $privateSource 'experiments/interface-workshop/packages/field/retired.txt')) -and
        [IO.File]::GetLastWriteTimeUtc($workshopSource).Ticks -eq $workshopTimestamp) 'workshop changes refresh the manifest and private copy while unchanged sources retain their timestamps'
    Write-Fixture 'assets/current.json' '{"value":2}'
    Write-Fixture 'assets/added.json' '{"value":"new"}'
    Write-Fixture 'user/mods/fixture/pack.json' '{"schema":1,"id":"fixture","value":2}'
    Remove-Item -LiteralPath (Join-CurvedOwnedPath $live 'assets/retired.json')
    $null = Run-Playtest '16-assets-only'
    Assert-CompileWork '16-assets-only.preparation.json' 0 '' 'asset edit reports zero compiler inputs'
    $preparation = Read-CurvedJson (Join-Path $fixture '16-assets-only.preparation.json')
    Assert-Workflow ($preparation.native_work.ninja_invoked -and $preparation.native_work.total_steps -eq 0 -and
        $preparation.copied_content_files -eq 3 -and $preparation.removed_content_files -eq 1 -and $preparation.installed_content_files -gt 0) 'content copy, removal and fresh install counts are separate from native work'
    $current = Read-CurvedJson (Join-Path $playtest 'current.json')
    $bundle = Join-Path $playtest ('bundles/' + $current.build_id)
    $afterTimes = Object-Times $privateBuild
    $last = Read-CurvedJson (Join-Path $playtest 'last-preparation.json')
    Assert-Workflow ($beforeHash -ceq (Get-CurvedHash (Join-Path $privateBuild 'curved_world.exe')) -and $beforeTimes.main -eq $afterTimes.main -and $beforeTimes.other -eq $afterTimes.other) 'content-only copy preserves native objects and executable'
    Assert-Workflow ((Get-Content -LiteralPath (Join-Path $last.report 'build.log') -Raw) -match 'ninja: no work to do') 'content-only private build reports no native work'
    Assert-Workflow ((Test-Path -LiteralPath (Join-Path $bundle 'assets/added.json')) -and !(Test-Path -LiteralPath (Join-Path $bundle 'assets/retired.json')) -and (Test-Path -LiteralPath (Join-Path $beforeBundle 'assets/retired.json'))) 'new bundle removes retired assets and preserves previous bundle'
    Assert-Workflow ((Get-Content -LiteralPath (Join-Path $playtest 'profile/mods/fixture/pack.json') -Raw) -ceq '{"schema":1,"id":"fixture","value":2}' -and (Get-Content -LiteralPath $settings -Raw) -ceq '{"volume":0.37}') 'authored mod edits refresh while playtest settings persist'
    Write-Fixture 'src/modes/fixture/content/values.json' '{"value":2}'
    Write-Fixture 'src/modes/fixture/content/added.lua' 'return { value = 3 }'
    Remove-Item -LiteralPath (Join-CurvedOwnedPath $live 'src/modes/fixture/content/retired.json')
    $modeBeforeBundle = $bundle
    $null = Run-Playtest '16a-mode-pack-only'
    Assert-CompileWork '16a-mode-pack-only.preparation.json' 0 '' 'mode-local JSON/Lua pack edit reports zero compiler inputs'
    $preparation = Read-CurvedJson (Join-Path $fixture '16a-mode-pack-only.preparation.json')
    $current = Read-CurvedJson (Join-Path $playtest 'current.json')
    $bundle = Join-Path $playtest ('bundles/' + $current.build_id)
    $modeTimes = Object-Times $privateBuild
    Assert-Workflow ($modeTimes.main -eq $afterTimes.main -and $modeTimes.other -eq $afterTimes.other -and
        (Get-CurvedHash (Join-Path $privateBuild 'curved_world.exe')) -ceq $beforeHash -and
        $preparation.copied_content_files -eq 2 -and $preparation.removed_content_files -eq 1 -and $preparation.native_work.total_steps -eq 0) 'mode-local pack update preserves native objects and executable with exact copy/removal counts'
    Assert-Workflow ((Get-Content -LiteralPath (Join-Path $bundle 'assets/mode-fixture/values.json') -Raw) -ceq '{"value":2}' -and
        (Test-Path -LiteralPath (Join-Path $bundle 'assets/mode-fixture/added.lua')) -and
        !(Test-Path -LiteralPath (Join-Path $bundle 'assets/mode-fixture/retired.json')) -and
        (Test-Path -LiteralPath (Join-Path $modeBeforeBundle 'assets/mode-fixture/retired.json'))) 'fresh install picks up mode-local pack bytes and deletion while the previous bundle stays frozen'
    Write-Fixture 'src/other.cpp' "int other() { return 6; }`n"
    [IO.File]::SetLastWriteTimeUtc((Join-Path $live 'src/other.cpp'), [DateTime]::new(2000,1,1))
    $null = Run-Playtest '17-backdated-edit'
    Assert-CompileWork '17-backdated-edit.preparation.json' 1 'src/other.cpp.obj' 'private CPP edit reports its actual compiler input'
    $editedTimes = Object-Times $privateBuild
    Assert-Workflow ($editedTimes.main -eq $afterTimes.main -and $editedTimes.other -gt $afterTimes.other) 'private build recompiles only the edited CPP'
    Assert-Result (Join-Path $privateBuild 'curved_world.exe') 15 'backdated changed source still recompiles'
    Write-Fixture 'src/value.hpp' "#define BASE_VALUE 11`n"
    $null = Run-Playtest '17a-header-edit'
    Assert-CompileWork '17a-header-edit.preparation.json' 1 'src/main.cpp.obj' 'private header edit reports its actual native consumer'
    Assert-Result (Join-Path $privateBuild 'curved_world.exe') 17 'private header edit reaches the real executable'
    Write-Fixture 'src/value.hpp' "#define BASE_VALUE 9`n"
    $null = Run-Playtest '17b-header-restored'
    Assert-Result (Join-Path $privateBuild 'curved_world.exe') 15 'private header restore rebuilds the correct executable'
    $goodPointer = Get-CurvedHash (Join-Path $playtest 'current.json')
    Write-Fixture 'src/value.hpp' "#define BASE_VALUE 11`n"
    Write-Fixture 'src/other.cpp' "deliberate partial-build failure`n"
    $null = Run-Playtest '18-failed-private-build' @() -Fails
    Assert-Workflow ((Get-CurvedHash (Join-Path $playtest 'current.json')) -ceq $goodPointer) 'failed private build preserves selected version'
    Write-Fixture 'src/value.hpp' "#define BASE_VALUE 9`n"
    Write-Fixture 'src/other.cpp' "int other() { return 4; }`n"
    foreach ($path in @('src/value.hpp','src/other.cpp')) { [IO.File]::SetLastWriteTimeUtc((Join-Path $live $path), [DateTime]::new(2000,1,1)) }
    # A restored copy can already match the desired bytes while the Ninja
    # objects still reflect the most recent build attempt.
    $privateHeader = Join-Path $current.owner 'source/src/value.hpp'
    [IO.File]::Copy((Join-Path $live 'src/value.hpp'), $privateHeader, $true)
    [IO.File]::SetLastWriteTimeUtc($privateHeader, [DateTime]::new(2000,1,1))
    $null = Run-Playtest '19-failed-edit-reverted'
    Assert-Result (Join-Path $privateBuild 'curved_world.exe') 13 'backdated revert after partial failure rebuilds correct behavior'
    $current = Read-CurvedJson (Join-Path $playtest 'current.json')
    $bundle = Join-Path $playtest ('bundles/' + $current.build_id)
    $tampered = Join-CurvedOwnedPath $bundle 'assets/current.json'
    [IO.File]::SetAttributes($tampered, [IO.FileAttributes]::Normal)
    [IO.File]::WriteAllText($tampered, 'changed cached bytes')
    $log = Run-Playtest '20-tampered-runtime' @() -Fails
    Assert-Workflow ((Get-Content -LiteralPath $log -Raw) -match 'Frozen playtest files changed') 'cached runtime byte changes are rejected'
    $null = Run-Playtest '21-clean-rebuild' @('-Rebuild')
    $current = Read-CurvedJson (Join-Path $playtest 'current.json')
    $cleanOwner = $current.owner
    $cleanTimes = Object-Times (Join-Path $cleanOwner 'build')
    $bundle = Join-Path $playtest ('bundles/' + $current.build_id)
    Assert-Workflow ((Get-Content -LiteralPath (Join-Path $bundle 'assets/current.json') -Raw) -ceq '{"value":2}') 'explicit clean rebuild recovers a verified bundle'
    Assert-Result (Join-Path $bundle 'curved_world.exe') 13 'source-copy executable runs with bundled runtimes'

    # New work-count fields are additive to schema 1. Older selections may
    # omit the optional executable field; unsupported selection/bundle schemas
    # must fail without silently changing the selected version.
    $pointerBytes = [IO.File]::ReadAllBytes((Join-Path $playtest 'current.json'))
    $legacy = Read-CurvedJson (Join-Path $playtest 'current.json')
    $legacy.PSObject.Properties.Remove('executable')
    Write-CurvedJson (Join-Path $playtest 'current.json') $legacy
    $null = Run-Playtest '21a-legacy-schema-one'
    Assert-CompileWork '21a-legacy-schema-one.preparation.json' 0 '' 'older schema-one selections retain verified zero-compile reuse'
    [IO.File]::WriteAllBytes((Join-Path $playtest 'current.json'), $pointerBytes)
    $future = Read-CurvedJson (Join-Path $playtest 'current.json')
    $future.schema = 2
    Write-CurvedJson (Join-Path $playtest 'current.json') $future
    $futurePointer = Get-CurvedHash (Join-Path $playtest 'current.json')
    $log = Run-Playtest '21b-selection-schema-rejected' @() -Fails
    Assert-Workflow ((Get-Content -LiteralPath $log -Raw) -match 'Unsupported playtest selection schema' -and
        (Get-CurvedHash (Join-Path $playtest 'current.json')) -ceq $futurePointer) 'unsupported selection schema preserves the current selection bytes'
    [IO.File]::WriteAllBytes((Join-Path $playtest 'current.json'), $pointerBytes)
    $goodPointer = Get-CurvedHash (Join-Path $playtest 'current.json')
    $manifestPath = Join-CurvedOwnedPath $bundle 'manifest.json'
    $manifestBytes = [IO.File]::ReadAllBytes($manifestPath)
    $futureManifest = Read-CurvedJson $manifestPath
    $futureManifest.schema = 2
    Write-CurvedJson $manifestPath $futureManifest
    $log = Run-Playtest '21c-bundle-schema-rejected' @() -Fails
    Assert-Workflow ((Get-Content -LiteralPath $log -Raw) -match 'Unsupported playtest bundle schema' -and
        (Get-CurvedHash (Join-Path $playtest 'current.json')) -ceq $goodPointer) 'unsupported frozen-bundle schema preserves the current selection'
    [IO.File]::WriteAllBytes($manifestPath, $manifestBytes)

    $fixturePlayer = Join-CurvedOwnedPath $live 'out/playtest'
    $log = Invoke-Wrapper '22-player-path-protected' (Join-Path $live 'tools/playtest.ps1') `
        @('-Agent','-PlaytestDirectory',$fixturePlayer,'-PrepareOnly') -Fails
    Assert-Workflow ((Get-Content -LiteralPath $log -Raw) -match 'player-owned out/playtest' -and
        !(Test-Path -LiteralPath $fixturePlayer)) 'agent mode rejects player-owned output before writing'

    # The real wrapper still owns installation and post-build verification
    # while this hook deterministically changes the fixture's live checkout.
    Write-Fixture 'assets/current.json' '{"value":3}'
    $liveOther = (Join-CurvedOwnedPath $live 'src/other.cpp').Replace('\','/')
    Write-Fixture 'cmake/concurrent-edit.cmake' ('file(WRITE [==[' + $liveOther + ']==] "int other() { return 8; }\n")')
    [IO.File]::AppendAllText((Join-CurvedOwnedPath $live 'CMakeLists.txt'),
        "`n" + 'install(SCRIPT "${CMAKE_SOURCE_DIR}/cmake/concurrent-edit.cmake")' + "`n")
    $expectedSource = Get-CurvedManifestHash @(Get-CurvedSourceManifest $live)
    $null = Run-Playtest '23-live-change-during-build'
    $current = Read-CurvedJson (Join-Path $playtest 'current.json')
    $bundle = Join-Path $playtest ('bundles/' + $current.build_id)
    $times = Object-Times (Join-Path $current.owner 'build')
    Assert-Workflow ($current.owner -ieq $cleanOwner -and $times.main -eq $cleanTimes.main -and
        $times.other -eq $cleanTimes.other) 'later launches reuse the clean rebuild cache and preserve both objects'
    Assert-Workflow ($current.source_sha256 -ceq $expectedSource -and
        (Get-CurvedManifestHash @(Get-CurvedSourceManifest $live)) -cne $expectedSource) 'concurrent checkout edit leaves the selected source manifest pinned to the verified copy'
    Assert-Result (Join-Path $bundle 'curved_world.exe') 13 'playtest runs the copied bytes during live edits'
    $null = Run-Playtest '24-next-launch-picks-up-edit'
    $current = Read-CurvedJson (Join-Path $playtest 'current.json')
    $bundle = Join-Path $playtest ('bundles/' + $current.build_id)
    Assert-Result (Join-Path $bundle 'curved_world.exe') 17 'next playtest picks up the concurrent checkout edit'

    $goodPointer = Get-CurvedHash (Join-Path $playtest 'current.json')
    Write-Fixture 'cmake/concurrent-edit.cmake' 'file(WRITE "${CMAKE_CURRENT_LIST_DIR}/../src/other.cpp" "int other() { return 99; }\n")'
    $log = Run-Playtest '25-private-copy-changed' @() -Fails
    Assert-Workflow ((Get-Content -LiteralPath $log -Raw) -match 'Private source copy changed during compilation' -and
        (Get-CurvedHash (Join-Path $playtest 'current.json')) -ceq $goodPointer) 'changing actual compile inputs still preserves the previous verified selection'
    Write-CurvedJson (Join-Path $fixture 'result.json') ([ordered]@{success=$true; checks=$script:checks; runs=$script:runs; fixture=$fixture})
    Write-Host "Build/playtest workflow passed: $fixture"
} catch {
    Write-CurvedJson (Join-Path $fixture 'result.json') ([ordered]@{success=$false; checks=$script:checks; message=$_.Exception.Message; at=$_.ScriptStackTrace})
    throw
}
