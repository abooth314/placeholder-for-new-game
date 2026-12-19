param(
    [switch]$LearnVsLearn,
    [string[]]$Teams,
    [string]$ProfileDirectory = ''
)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$profile = if ($ProfileDirectory) { [IO.Path]::GetFullPath($ProfileDirectory) } else {
    Join-Path $root 'out/playtest/profile'
}
$livePath = Join-Path $profile 'arena-live.json'
$requestPath = Join-Path $profile 'arena-request.json'

function Read-Arena {
    if (Test-Path -LiteralPath $livePath -PathType Leaf) {
        Get-Content -LiteralPath $livePath -Raw | ConvertFrom-Json
    }
}

$arena = Read-Arena
if (!$arena -or $arena.schema -ne 1 -or $arena.state -eq 'closed' -or
    [DateTimeOffset]::UtcNow.ToUnixTimeMilliseconds() - [int64]$arena.updated_unix_ms -gt 20000) {
    throw 'No live Arena status was found in this profile. Open an Arena in the updated game.'
}
$game = Get-Process -Id $arena.pid -ErrorAction SilentlyContinue
if (!$game -or $game.ProcessName -ne 'curved_world') {
    throw 'The Arena process has exited.'
}
if (!$LearnVsLearn) {
    $arena | ConvertTo-Json -Depth 10
    return
}
if (!$Teams) {
    $playing = @($arena.teams | Where-Object { $_.spawned -gt 0 })
    if ($playing.Count -lt 2) { $playing = $arena.teams }
    $Teams = @($playing | Select-Object -First 2 -ExpandProperty id)
}
if ($Teams.Count -ne 2 -or $Teams[0] -eq $Teams[1] -or
    $Teams[0] -cnotin $arena.teams.id -or $Teams[1] -cnotin $arena.teams.id) {
    throw 'Choose two distinct faction IDs from the live Arena status.'
}

$id = [guid]::NewGuid().ToString('N')
$request = [ordered]@{
    id = $id
    session_id = $arena.session_id
    epoch = $arena.epoch
    action = 'restart_learn_vs_learn'
    teams = $Teams
}
$pending = Join-Path $profile ('arena-request-' + $id + '.tmp')
try {
    [IO.File]::WriteAllText($pending, ($request | ConvertTo-Json -Compress), [Text.UTF8Encoding]::new($false))
    [IO.File]::Move($pending, $requestPath)
} finally {
    if (Test-Path -LiteralPath $pending -PathType Leaf) { Remove-Item -LiteralPath $pending }
}
$deadline = [DateTime]::UtcNow.AddSeconds(40)
do {
    Start-Sleep -Milliseconds 250
    $arena = Read-Arena
    if ($arena.last_request.id -eq $id) {
        if (!$arena.last_request.accepted) { throw $arena.last_request.message }
        $arena | ConvertTo-Json -Depth 10
        return
    }
} while (!$game.HasExited -and [DateTime]::UtcNow -lt $deadline)
throw 'The Arena did not acknowledge the restart. Read live status before sending another request.'
