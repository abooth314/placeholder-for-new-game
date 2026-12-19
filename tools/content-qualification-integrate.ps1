param()
$ErrorActionPreference='Stop'
$root=Split-Path -Parent $PSScriptRoot
$q=Join-Path $root 'out/content-migration-20261118/qualification'
$ledger=Join-Path $q 'integration/applied.jsonl'
$lanes='foundation','combat','matches','landscape','visuals','audio'
$patches=@()
foreach($lane in $lanes) {
    $ready=Get-Content -Raw -LiteralPath (Join-Path $root "out/content-migration-20261118/$lane/ready.json") | ConvertFrom-Json
    if($ready.state -ne 'ready') { throw "Source lane is not ready: $lane" }
    foreach($entry in $ready.integration_patches) {
        $patches+= $(if($entry -is [string]){$entry}else{$entry.path})
    }
}
$prior=@()
if(Test-Path -LiteralPath $ledger) { $prior=@(Get-Content -LiteralPath $ledger | ForEach-Object { $_ | ConvertFrom-Json }) }
Push-Location -LiteralPath $root
try {
    foreach($relative in $patches) {
        $path=[IO.Path]::GetFullPath((Join-Path $root $relative))
        if(!$path.StartsWith($root.TrimEnd('\')+'\',[StringComparison]::OrdinalIgnoreCase)) { throw 'Patch leaves repository' }
        $hash=(Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash.ToLowerInvariant()
        $record=@($prior | Where-Object {$_.patch -eq $relative -and $_.state -in @('applied','already_integrated')})
        if($record.Count) {
            if($record[-1].sha256 -cne $hash) { throw "Previously integrated patch changed: $relative" }
            Write-Output "Recorded already: $relative"
            continue
        }
        $check=& git apply --check --ignore-space-change $relative 2>&1
        if($LASTEXITCODE -eq 0) {
            & git apply --ignore-space-change $relative
            if($LASTEXITCODE -ne 0) { throw "Patch apply failed: $relative" }
            $state='applied'
        } else {
            $reverse=& git apply --reverse --check --ignore-space-change $relative 2>&1
            if($LASTEXITCODE -ne 0) {
                Write-Output $check
                Write-Output $reverse
                throw "Patch needs review against latest source: $relative"
            }
            $state='already_integrated'
        }
        [ordered]@{patch=$relative;sha256=$hash;state=$state;phase='final ready-source integration';utc=[DateTime]::UtcNow.ToString('o')} |
            ConvertTo-Json -Compress | Add-Content -LiteralPath $ledger
        Write-Output "$state`: $relative"
    }
} finally { Pop-Location }
