param(
    [switch]$Render,
    [switch]$Flat,
    [ValidateRange(20, 128)][int]$SphereRadius
)
$ErrorActionPreference = 'Stop'
if ($Flat -and $SphereRadius) { throw 'Choose flat or spherical renders.' }
$root = Split-Path -Parent $PSScriptRoot
. (Join-Path $PSScriptRoot 'build-common.ps1')
$stamp = Get-Date -Format 'yyyyMMdd-HHmmss-fff'
$evidence = Join-CurvedOwnedPath $root "out/architecture-audit/$stamp"
New-Item -ItemType Directory -Force -Path $evidence | Out-Null

& (Join-Path $PSScriptRoot 'build.ps1') -Target curved_architecture_audit -NoInstall -Jobs 4
$build = Join-Path $root 'out/build'
$ctest = Join-Path $root '.tools/cmake-4.1.0-windows-x86_64/bin/ctest.exe'
$oldPath = $env:PATH
$oldAudio = $env:SDL_AUDIO_DRIVER
try {
    $env:PATH = "$(Join-Path $root '.tools/llvm-mingw-20260616-ucrt-x86_64/bin');$oldPath"
    $receipt = Join-Path $evidence 'junit.xml'
    $checks = '^(spooky|closed_world|structures|structure_gameplay|building_routes|jumping)$'
    & $ctest --test-dir $build -R $checks --output-on-failure --no-tests=error --timeout 120 --output-junit $receipt
    $testsPassed = $LASTEXITCODE -eq 0
    if ($Render -or $Flat -or $SphereRadius) {
        $profile = Join-Path $evidence 'profile'
        $frames = Join-Path $evidence 'frames'
        New-Item -ItemType Directory -Force -Path $profile, $frames | Out-Null
        $settings = @{schema = 1}
        if ($Flat) { $settings.flat_world = $true }
        if ($SphereRadius) {
            $settings.curvature_sign = 1
            $settings.curvature = $SphereRadius
        }
        $settings | ConvertTo-Json -Compress | Set-Content -LiteralPath (Join-Path $profile 'settings.json') -Encoding ascii
        $env:SDL_AUDIO_DRIVER = 'dummy'
        $arguments = @('--spooky-diagnostic', '--hidden', '--mute', '--no-vsync', '--width', '1280', '--height', '800',
            '--assets', ('"' + (Join-Path $root 'assets') + '"'), '--user', ('"' + $profile + '"'),
            '--output', ('"' + $frames + '"'))
        $client = Start-Process -FilePath (Join-Path $build 'curved_world.exe') -ArgumentList $arguments -WorkingDirectory $root `
            -WindowStyle Hidden -PassThru -Wait -RedirectStandardOutput (Join-Path $evidence 'render.stdout.log') `
            -RedirectStandardError (Join-Path $evidence 'render.stderr.log')
        if ($client.ExitCode -ne 0) { throw "Architecture render exited $($client.ExitCode). See $evidence." }
        $report = Read-CurvedJson (Join-Path $frames 'report.json')
        if (!$report.success -or $report.map -ne 'core:hollow_moor') { throw "Unexpected render receipt in $frames." }
        foreach ($name in $report.captures) {
            if (!(Test-Path -LiteralPath (Join-Path $frames ($name + '.bmp')))) { throw "Missing rendered view $name." }
        }
        Write-Host "Rendered $($report.captures.Count) views in $frames"
    }
    if (!$testsPassed) { throw "Architecture checks failed. See $receipt." }
    Write-Host "Architecture checks passed. See $receipt"
} finally {
    $env:PATH = $oldPath
    $env:SDL_AUDIO_DRIVER = $oldAudio
}
