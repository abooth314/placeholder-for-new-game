param([ValidateRange(1,4)][int]$Jobs = 2, [switch]$Configure, [switch]$Preview, [switch]$Replacement)
$ErrorActionPreference = 'Stop'
$workshopRoot = [IO.Path]::GetFullPath($PSScriptRoot)
$prototypeRoot = [IO.Path]::GetFullPath((Join-Path $workshopRoot '../..'))
. (Join-Path $prototypeRoot 'tools/build-common.ps1')
$buildRoot = Join-CurvedOwnedPath $prototypeRoot 'out/interface-workshop/build'
$tools = Get-CurvedTools (Join-Path $prototypeRoot '.tools') (Join-Path $prototypeRoot 'tools/setup-toolchain.ps1')
$ctest = Join-Path (Split-Path -Parent $tools.cmake) 'ctest.exe'
[IO.Directory]::CreateDirectory($buildRoot) | Out-Null
$writer = Enter-CurvedLock (Join-Path $prototypeRoot 'out/native-compiler.lock')
$buildWriter = $null
$savedPath = $env:PATH
$savedStatus = $env:NINJA_STATUS
$started = [DateTime]::UtcNow
$logRoot = Join-Path $buildRoot ('logs/' + $started.ToString('yyyyMMdd-HHmmss-fff'))
$receipt = [ordered]@{schema=1;source=$workshopRoot;build=$buildRoot;jobs=$Jobs;success=$false;configure_ran=$false;native_work=(Get-CurvedBuildWork)}
try {
    $buildWriter = Enter-CurvedLock (Join-Path $buildRoot 'workshop.lock')
    Write-CurvedJson (Join-Path $prototypeRoot 'out/interface-workshop/compiler-owner.json') @{owner='interface-workshop';state='compiling';jobs=$Jobs;global_lock='out/native-compiler.lock'}
    $env:PATH = "$($tools.bin);$(Split-Path -Parent $tools.ninja);$savedPath"
    $env:NINJA_STATUS = '[Ninja %f/%t steps] '
    $cache = @{}
    $cachePath = Join-Path $buildRoot 'CMakeCache.txt'
    if (Test-Path -LiteralPath $cachePath) {
        foreach ($line in [IO.File]::ReadLines($cachePath)) {
            if ($line -match '^([^#/:][^:]*):[^=]+=(.*)$') { $cache[$Matches[1]] = $Matches[2] }
        }
    }
    $expected = @{CMAKE_HOME_DIRECTORY=$workshopRoot;CMAKE_COMMAND=$tools.cmake;CMAKE_C_COMPILER=$tools.cc;CMAKE_CXX_COMPILER=$tools.cxx;CMAKE_MAKE_PROGRAM=$tools.ninja;CMAKE_BUILD_TYPE='Release';CMAKE_GENERATOR='Ninja'}
    $needsConfigure = $Configure -or !(Test-Path -LiteralPath (Join-Path $buildRoot 'build.ninja'))
    foreach ($key in $expected.Keys) {
        if (!$cache.ContainsKey($key) -or ![string]::Equals($cache[$key].Replace('\','/'),$expected[$key].Replace('\','/'),[StringComparison]::OrdinalIgnoreCase)) { $needsConfigure=$true }
    }
    if ($needsConfigure) {
        $receipt.configure_ran=$true
        $code = Invoke-CurvedNative $tools.cmake @('-S',$workshopRoot,'-B',$buildRoot,'-G','Ninja',"-DCMAKE_MAKE_PROGRAM=$($tools.ninja)","-DCMAKE_C_COMPILER=$($tools.cc)","-DCMAKE_CXX_COMPILER=$($tools.cxx)",'-DCMAKE_BUILD_TYPE=Release') $workshopRoot (Join-Path $logRoot 'configure')
        if ($code) { throw "Interface configure failed; see $logRoot" }
    }
    try { $code = Invoke-CurvedNative $tools.cmake @('--build',$buildRoot,'--parallel',"$Jobs",'--target','interface_workshop','interface_contract_tests') $workshopRoot (Join-Path $logRoot 'build') }
    finally { $receipt.native_work=Get-CurvedBuildWork (Join-Path $logRoot 'build.stdout.log') }
    if ($code) { throw "Interface build failed; see $logRoot" }
    foreach ($dll in @('libc++.dll','libunwind.dll','libwinpthread-1.dll')) {
        $source = Join-Path $tools.bin $dll
        if (Test-Path -LiteralPath $source) { Copy-CurvedRuntimeFile $source (Join-Path $buildRoot $dll) }
    }
    $code = Invoke-CurvedNative $ctest @('--test-dir',$buildRoot,'--output-on-failure') $workshopRoot (Join-Path $logRoot 'tests')
    if ($code) { throw "Interface tests failed; see $logRoot" }
    $receipt.success=$true
} finally {
    $receipt.logs=$logRoot; $receipt.elapsed_seconds=([DateTime]::UtcNow-$started).TotalSeconds
    Write-CurvedJson (Join-Path $buildRoot 'last-build.json') $receipt
    Write-CurvedJson (Join-Path $prototypeRoot 'out/interface-workshop/compiler-owner.json') @{owner='interface-workshop';state='idle';compiling=$false;global_lock='out/native-compiler.lock'}
    $env:PATH=$savedPath; $env:NINJA_STATUS=$savedStatus
    if ($buildWriter) { $buildWriter.Dispose() }; $writer.Dispose()
}
Write-Host "Interface ready. Compiler inputs: $($receipt.native_work.compile_count). Logs: $logRoot"
if ($Preview) {
    $package = if ($Replacement) { 'replacement' } else { 'field' }
    & (Join-Path $buildRoot 'interface_workshop.exe') --package (Join-Path $workshopRoot "packages/$package") --fixture (Join-Path $workshopRoot 'fixtures/battle.json')
    if ($LASTEXITCODE) { throw 'Interface preview failed' }
}
