param(
    [switch]$PrepareOnly,
    [switch]$Capture,
    [ValidateRange(0,900)][int]$SimulateSeconds = 0,
    [ValidateRange(1,4)][int]$Jobs = 4
)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'build-common.ps1')
$repo = Split-Path -Parent $PSScriptRoot
$build = Join-CurvedOwnedPath $repo 'out/build'
& (Join-Path $PSScriptRoot 'build.ps1') -BuildDirectory $build -Target curved_world -NoInstall -Jobs $Jobs
if ($PrepareOnly) { return }
$toolchain = Get-CurvedTools (Join-Path $repo '.tools') (Join-Path $PSScriptRoot 'setup-toolchain.ps1')
$kind = if ($Capture) { 'captures' } elseif ($SimulateSeconds) { 'simulation' } else { 'session' }
$output = Join-CurvedOwnedPath $repo "out/valley/$kind"
$arguments = @('--valley-tool', '--assets', (Join-Path $repo 'assets'), '--output', $output)
if ($Capture) { $arguments += '--capture' }
if ($SimulateSeconds) { $arguments += @('--simulate', "$SimulateSeconds") }
$priorPath = $env:PATH
try {
    $env:PATH = "$($toolchain.bin);$priorPath"
    $code = Invoke-CurvedNative (Join-Path $build 'curved_world.exe') $arguments $repo (Join-Path $output 'valley')
    if ($code -ne 0) {
        $errorFile = Join-Path $output 'last-error.txt'
        $details = if (Test-Path -LiteralPath $errorFile) { Get-Content -LiteralPath $errorFile -Raw } else { '' }
        throw "Valley exited with code $code. $details"
    }
} finally {
    $env:PATH = $priorPath
}
