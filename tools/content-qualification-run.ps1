param(
    [Parameter(Mandatory=$true)][string]$Label,
    [Parameter(Mandatory=$true)][string]$OutputDirectory,
    [string]$Executable = 'out/build/curved_world.exe',
    [switch]$Standalone,
    [ValidateRange(5,600)][int]$TimeoutSeconds = 120,
    [string[]]$GameArguments = @()
)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$boundary = $root.TrimEnd('\','/') + [IO.Path]::DirectorySeparatorChar
function Resolve-Owned([string]$path) {
    $full = [IO.Path]::GetFullPath($(if([IO.Path]::IsPathRooted($path)){$path}else{Join-Path $root $path}))
    if (!$full.StartsWith($boundary,[StringComparison]::OrdinalIgnoreCase)) { throw "Path leaves repository: $full" }
    if ($full.StartsWith((Join-Path $root 'out/playtest') + [IO.Path]::DirectorySeparatorChar,[StringComparison]::OrdinalIgnoreCase)) {
        throw 'Qualification cannot write or launch the player-owned playtest tree'
    }
    return $full
}
$program = Resolve-Owned $Executable
$output = Resolve-Owned $OutputDirectory
New-Item -ItemType Directory -Force -Path $output | Out-Null
$before = (Get-FileHash -LiteralPath $program -Algorithm SHA256).Hash.ToLowerInvariant()
$started = [DateTime]::UtcNow
$arguments = @('--hidden','--output',$output) + $GameArguments
# Start-Process joins its argument array on Windows. Escape once for the native
# command line, including a possible trailing backslash before a closing quote.
function Quote-Native([string]$value) {
    if ($value -notmatch '[\s"]') { return $value }
    return '"' + [regex]::Replace([regex]::Replace($value,'(\\*)"','$1$1\"'),'(\\+)$','$1$1') + '"'
}
$oldPath = $env:PATH
$oldAudio = $env:SDL_AUDIO_DRIVER
$process = $null
try {
    $env:PATH = if($Standalone) { "$env:SystemRoot\System32;$env:SystemRoot" } else {
        (Join-Path $root '.tools/llvm-mingw-20260616-ucrt-x86_64/bin') + ';' + $env:PATH
    }
    $env:SDL_AUDIO_DRIVER = 'dummy'
    $process = Start-Process -FilePath $program -ArgumentList @($arguments | ForEach-Object { Quote-Native $_ }) `
        -WorkingDirectory $root -WindowStyle Hidden -PassThru `
        -RedirectStandardOutput (Join-Path $output 'stdout.log') -RedirectStandardError (Join-Path $output 'stderr.log')
    $null = $process.Handle
    while (!$process.WaitForExit(1000)) {
        if (([DateTime]::UtcNow-$started).TotalSeconds -gt $TimeoutSeconds) {
            Stop-Process -Id $process.Id
            throw "$Label timed out; task-owned process stopped and logs retained at $output"
        }
    }
    $process.WaitForExit()
    $process.Refresh()
    $after = (Get-FileHash -LiteralPath $program -Algorithm SHA256).Hash.ToLowerInvariant()
    [ordered]@{schema=1;label=$Label;utc=$started.ToString('o');program=$program;arguments=$arguments;
        executable_sha256=$before;executable_unchanged=($before -ceq $after);exit_code=$process.ExitCode;
        wall_seconds=([DateTime]::UtcNow-$started).TotalSeconds;audio_driver='dummy';listened_to=$false;standalone=[bool]$Standalone} |
        ConvertTo-Json -Depth 5 | Set-Content -LiteralPath (Join-Path $output 'invocation.json')
    if ($before -cne $after) { throw "Executable changed during $Label" }
    if ($process.ExitCode -ne 0) {
        Get-Content -LiteralPath (Join-Path $output 'stderr.log') -Tail 20
        throw "$Label exited $($process.ExitCode); logs retained at $output"
    }
    Write-Output "PASS $Label (exit $($process.ExitCode), executable $before)"
} finally {
    $env:PATH = $oldPath
    $env:SDL_AUDIO_DRIVER = $oldAudio
}
