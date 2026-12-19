param(
    [switch]$CoreOnly,
    [ValidateRange(1,4)][int]$Jobs = 4,
    [ValidateSet('Release','Debug')][string]$Configuration = 'Release',
    [string]$SourceDirectory = '',
    [string]$BuildDirectory = '',
    [string]$InstallDirectory = '',
    [string]$ToolchainDirectory = '',
    [string]$Target = '',
    [switch]$Configure,
    [switch]$NoInstall,
    [ValidateSet('Runtime')][string[]]$InstallComponents = @(),
    [switch]$TypedGrowthLab
)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'build-common.ps1')
$repo = Split-Path -Parent $PSScriptRoot
if (Get-Command Initialize-ProjectOutputStorage -CommandType Function -ErrorAction SilentlyContinue) {
    Initialize-ProjectOutputStorage -RepositoryRoot $repo
}
$source = if ($SourceDirectory) { [IO.Path]::GetFullPath($SourceDirectory) } else { $repo }
$build = if ($BuildDirectory) { [IO.Path]::GetFullPath($BuildDirectory) } else { Join-Path $repo $(if ($CoreOnly) { 'out/core' } else { 'out/build' }) }
if ((Get-Command Ensure-ProjectOutputStoragePath -CommandType Function -ErrorAction SilentlyContinue) -and $build.StartsWith($repo.TrimEnd('\','/')+'\',[StringComparison]::OrdinalIgnoreCase)) {
    $relativeBuild=$build.Substring($repo.TrimEnd('\','/').Length+1).Replace('\','/')
    if($relativeBuild.StartsWith('out/') -or $relativeBuild.StartsWith('artifacts/')){$build=Ensure-ProjectOutputStoragePath -RepositoryRoot $repo -RelativePath $relativeBuild}
}
$install = if ($InstallDirectory) { [IO.Path]::GetFullPath($InstallDirectory) } else { Join-Path $repo 'dist' }
if (!$ToolchainDirectory) { $ToolchainDirectory = Join-Path $repo '.tools' }
$tools = Get-CurvedTools $ToolchainDirectory (Join-Path $PSScriptRoot 'setup-toolchain.ps1')
$client = if ($CoreOnly) { 'OFF' } else { 'ON' }
$typedGrowth = if ($TypedGrowthLab) { 'ON' } else { 'OFF' }

function Test-CompatibleCache {
    $cachePath = [IO.Path]::Combine($build, 'CMakeCache.txt')
    if ($Configure -or ![IO.File]::Exists([IO.Path]::Combine($build, 'build.ninja')) -or ![IO.File]::Exists($cachePath)) { return $false }
    $cache = @{}
    foreach ($line in [IO.File]::ReadLines($cachePath)) {
        if ($line -match '^([^#/:][^:]*):[^=]+=(.*)$') { $cache[$matches[1]] = $matches[2] }
    }
    $desired = [ordered]@{CMAKE_HOME_DIRECTORY=$source; CMAKE_COMMAND=$tools.cmake; CMAKE_C_COMPILER=$tools.cc; CMAKE_CXX_COMPILER=$tools.cxx;
        CMAKE_GENERATOR='Ninja'; CMAKE_MAKE_PROGRAM=$tools.ninja; CMAKE_BUILD_TYPE=$Configuration; CURVED_BUILD_CLIENT=$client; CURVED_BUILD_TYPED_GROWTH_LAB=$typedGrowth}
    foreach ($key in $desired.Keys) {
        if (!$cache.ContainsKey($key)) { return $false }
        if ($key -in @('CMAKE_HOME_DIRECTORY','CMAKE_COMMAND','CMAKE_C_COMPILER','CMAKE_CXX_COMPILER','CMAKE_MAKE_PROGRAM')) {
            if (![string]::Equals($cache[$key].Replace('\','/').TrimEnd('/'), $desired[$key].Replace('\','/').TrimEnd('/'), [StringComparison]::OrdinalIgnoreCase)) { return $false }
        } elseif ($cache[$key] -cne $desired[$key]) { return $false }
    }
    return $true
}

$writer = Enter-CurvedLock (Join-Path $build '.curved-build.lock')
$oldPath = $env:PATH
$oldNinjaStatus = $env:NINJA_STATUS
$started = [DateTime]::UtcNow
$logRoot = Join-Path $build ('logs/' + $started.ToString('yyyyMMdd-HHmmss-fff') + '-' + [guid]::NewGuid().ToString('N').Substring(0,8))
$receipt = [ordered]@{schema=1; source=$source; build=$build; configuration=$Configuration; client=[bool](!$CoreOnly); target=$Target;
    jobs=$Jobs; typed_growth_lab=[bool]$TypedGrowthLab; configure_ran=$false; success=$false; native_work=(Get-CurvedBuildWork); started_utc=$started.ToString('o')}
try {
    $env:PATH = "$($tools.bin);$(Split-Path -Parent $tools.ninja);$oldPath"
    $env:NINJA_STATUS = '[Ninja %f/%t steps] '
    if (!(Test-CompatibleCache)) {
        $receipt.configure_ran = $true
        $arguments = @('-S',$source,'-B',$build,'-G','Ninja',"-DCMAKE_MAKE_PROGRAM=$($tools.ninja)","-DCMAKE_C_COMPILER=$($tools.cc)","-DCMAKE_CXX_COMPILER=$($tools.cxx)","-DCMAKE_BUILD_TYPE=$Configuration","-DCURVED_BUILD_CLIENT=$client","-DCURVED_BUILD_TYPED_GROWTH_LAB=$typedGrowth")
        $code = Invoke-CurvedNative $tools.cmake $arguments $source (Join-Path $logRoot 'configure')
        if ($code -ne 0) { throw "CMake configure failed ($code); see $logRoot" }
    } else { Write-Host '[Build] Reusing compatible Ninja configuration; checking dependencies.' }
    $arguments = @('--build', $build, '--parallel', "$Jobs")
    if ($Target) { $arguments += @('--target', $Target) }
    Write-Host '[Build] Ninja progress includes compilation, links and custom steps; it is not a compiler-input count.'
    try { $code = Invoke-CurvedNative $tools.cmake $arguments $source (Join-Path $logRoot 'build') }
    finally {
        $receipt.native_work = Get-CurvedBuildWork (Join-Path $logRoot 'build.stdout.log')
        $work = $receipt.native_work
        Write-Host "[Build] Native compiler inputs: $($work.compile_count); link steps: $($work.link_count); resource steps: $($work.resource_count); other Ninja steps: $($work.other_step_count)."
    }
    if ($code -ne 0) { throw "Build failed ($code); see $logRoot" }
    if (!$CoreOnly -and !$NoInstall) {
        $components = if ($InstallComponents) { $InstallComponents } else { '' }
        foreach ($component in $components) {
            $arguments = @('--install',$build,'--prefix',$install)
            $installLog = 'install'
            if ($component) {
                $arguments += @('--component', $component)
                $installLog += '-' + $component
            }
            $code = Invoke-CurvedNative $tools.cmake $arguments $source (Join-Path $logRoot $installLog)
            if ($code -ne 0) { throw "Install failed ($code); see $logRoot" }
        }
        foreach ($dll in @('libc++.dll','libunwind.dll')) { Copy-CurvedRuntimeFile (Join-Path $tools.bin $dll) (Join-Path $install $dll) }
        $notices = Join-Path $install 'notices/toolchain'
        Copy-CurvedRuntimeFile (Join-Path $tools.directory 'llvm-mingw-20260616-ucrt-x86_64/LICENSE.TXT') (Join-Path $notices 'LLVM-LICENSE.txt')
        foreach ($notice in Get-ChildItem -LiteralPath (Join-Path $tools.directory 'llvm-mingw-20260616-ucrt-x86_64/x86_64-w64-mingw32/share/mingw32') -File -Filter 'COPYING*') { Copy-CurvedRuntimeFile $notice.FullName (Join-Path $notices $notice.Name) }
    }
    $receipt.success = $true
} finally {
    $receipt.elapsed_seconds = ([DateTime]::UtcNow - $started).TotalSeconds
    $receipt.logs = $logRoot
    try { Write-CurvedJson (Join-Path $build 'last-build.json') $receipt }
    finally { $env:PATH = $oldPath; $env:NINJA_STATUS = $oldNinjaStatus; $writer.Dispose() }
}
