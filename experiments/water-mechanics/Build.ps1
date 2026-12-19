param([ValidateRange(1,4)][int]$Jobs = 4, [switch]$Preview, [switch]$Configure)
$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
$workshopRoot = [IO.Path]::GetFullPath($PSScriptRoot)
$prototypeRoot = [IO.Path]::GetFullPath((Join-Path $workshopRoot '..\..'))
$buildRoot = Join-Path $prototypeRoot 'out\water-workshop\build'
$toolsRoot = Join-Path $prototypeRoot '.tools'
$compilerRoot = Join-Path $toolsRoot 'llvm-mingw-20260616-ucrt-x86_64\bin'
$cmake = Join-Path $toolsRoot 'cmake-4.1.0-windows-x86_64\bin\cmake.exe'
$ctest = Join-Path $toolsRoot 'cmake-4.1.0-windows-x86_64\bin\ctest.exe'
$ninja = Join-Path $toolsRoot 'ninja-1.13.1\ninja.exe'
foreach ($required in @($cmake, $ctest, $ninja, (Join-Path $compilerRoot 'clang++.exe'))) {
    if (!(Test-Path -LiteralPath $required)) { throw "Missing pinned tool: $required. Run the repository toolchain setup first." }
}
[IO.Directory]::CreateDirectory($buildRoot) | Out-Null
$lock = [IO.File]::Open((Join-Path $buildRoot 'workshop.lock'), 'OpenOrCreate', 'ReadWrite', 'None')
$savedPath = $env:PATH
try {
    $env:PATH = "$compilerRoot;$env:PATH"
    $cachePath = Join-Path $buildRoot 'CMakeCache.txt'
    $needsConfigure = $Configure -or !(Test-Path -LiteralPath $cachePath)
    if (!$needsConfigure) {
        $cacheValues = @{}
        foreach ($line in Get-Content -LiteralPath $cachePath) {
            if ($line -match '^([^#/:=]+):[^=]+=(.*)$') { $cacheValues[$Matches[1]] = $Matches[2] }
        }
        $expected = @{
            CMAKE_HOME_DIRECTORY = $workshopRoot
            CMAKE_CXX_COMPILER = (Join-Path $compilerRoot 'clang++.exe')
            CMAKE_MAKE_PROGRAM = $ninja
            CMAKE_COMMAND = $cmake
            CMAKE_BUILD_TYPE = 'Release'
            CMAKE_GENERATOR = 'Ninja'
        }
        foreach ($key in $expected.Keys) {
            if (!$cacheValues.ContainsKey($key) -or $cacheValues[$key].Replace('\','/') -ne $expected[$key].Replace('\','/')) {
                $needsConfigure = $true
            }
        }
    }
    if ($needsConfigure) {
        & $cmake -S $workshopRoot -B $buildRoot -G Ninja "-DCMAKE_MAKE_PROGRAM=$ninja" `
            "-DCMAKE_CXX_COMPILER=$(Join-Path $compilerRoot 'clang++.exe')" -DCMAKE_BUILD_TYPE=Release
        if ($LASTEXITCODE) { throw 'Workshop configure failed' }
    }
    & $cmake --build $buildRoot --parallel $Jobs
    if ($LASTEXITCODE) { throw 'Workshop build failed' }
    & $ctest --test-dir $buildRoot --output-on-failure
    if ($LASTEXITCODE) { throw 'Workshop tests failed' }
    foreach ($dll in @('libc++.dll', 'libunwind.dll', 'libwinpthread-1.dll')) {
        $dllPath = Join-Path $compilerRoot $dll
        $destination = Join-Path $buildRoot $dll
        if ((Test-Path -LiteralPath $dllPath) -and
            (!(Test-Path -LiteralPath $destination) -or
             (Get-FileHash -LiteralPath $dllPath -Algorithm SHA256).Hash -ne (Get-FileHash -LiteralPath $destination -Algorithm SHA256).Hash)) {
            Copy-Item -LiteralPath $dllPath -Destination $destination -Force
        }
    }
} finally {
    $env:PATH = $savedPath
    $lock.Dispose()
}
if ($Preview) { & (Join-Path $buildRoot 'water_workshop.exe') }
