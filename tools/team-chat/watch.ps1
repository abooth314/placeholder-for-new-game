param(
    [Parameter(Mandatory = $true, Position = 0)]
    [string]$Run,

    [ValidateRange(1, 60)]
    [int]$Seconds = 2
)

$ErrorActionPreference = 'Stop'
$statusFile = Join-Path $Run 'progress.json'
if (-not (Test-Path -LiteralPath $statusFile -PathType Leaf)) {
    throw "No training status file at $statusFile"
}

function Format-Duration($Value) {
    if ($null -eq $Value) {
        return 'estimating'
    }
    $span = [TimeSpan]::FromSeconds($Value)
    return '{0}:{1:00}:{2:00}' -f [Math]::Floor($span.TotalHours), $span.Minutes, $span.Seconds
}

while ($true) {
    try {
        $status = Get-Content -LiteralPath $statusFile -Raw | ConvertFrom-Json
    } catch [System.IO.IOException] {
        Start-Sleep -Milliseconds 200
        continue
    }

    $line = $status.phase
    if ($status.phase_total) {
        $percent = 100.0 * $status.phase_completed / $status.phase_total
        $filled = [Math]::Floor([Math]::Min($percent, 100) / 5)
        $bar = ('#' * $filled) + ('-' * (20 - $filled))
        $line += ' [{0}] {1,5:F1}%  {2:N0}/{3:N0} {4}' -f $bar, $percent,
            $status.phase_completed, $status.phase_total, $status.phase_unit
    }
    if ($status.rate_per_second) {
        $line += '  {0:N1}/s  ETA {1}' -f $status.rate_per_second, (Format-Duration $status.eta_seconds)
    }
    if ($null -ne $status.loss) {
        $line += '  loss {0:F4}' -f $status.loss
    }
    $line += '  elapsed {0}' -f (Format-Duration $status.elapsed_seconds)
    if ($status.state -eq 'running' -and -not (Get-Process -Id $status.pid -ErrorAction SilentlyContinue)) {
        [Console]::WriteLine("`nTraining process exited. Last update: $line")
        exit 1
    }
    $width = 0
    if (-not [Console]::IsOutputRedirected) {
        try { $width = [Console]::BufferWidth - 1 } catch [System.IO.IOException] {}
    }
    if ($width -gt 0) {
        [Console]::Write("`r" + $line.Substring(0, [Math]::Min($line.Length, $width)).PadRight($width))
    } else {
        Write-Output $line
    }
    if ($status.state -ne 'running') {
        [Console]::WriteLine()
        if ($status.error) {
            [Console]::WriteLine($status.error)
        }
        if ($status.state -eq 'complete') {
            break
        }
        exit 1
    }
    Start-Sleep -Seconds $Seconds
}
