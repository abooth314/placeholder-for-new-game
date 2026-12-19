param(
    [ValidateSet('Readiness','Build','Tests','Manifest')][string]$Stage = 'Readiness',
    [string]$Target = '',
    [string]$InstallDirectory = '',
    [ValidatePattern('^[a-zA-Z0-9_-]+\.json$')][string]$ReceiptName = 'build-receipt.json'
)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$evidence = Join-Path $root 'out/content-migration-20261118/qualification'
New-Item -ItemType Directory -Force -Path $evidence | Out-Null

function Write-QualificationManifest {
    $paths = @('CMakeLists.txt') + @(rg --files src tests assets cmake tools user -g '!tools/team-chat/**')
    if ($LASTEXITCODE -ne 0) { throw 'Source inventory failed' }
    $files = foreach ($path in ($paths | Sort-Object -Unique)) {
        $item = Get-Item -LiteralPath (Join-Path $root $path)
        [ordered]@{path=$path.Replace('\','/');bytes=$item.Length;sha256=(Get-FileHash -LiteralPath $item.FullName -Algorithm SHA256).Hash.ToLowerInvariant()}
    }
    $executable = Join-Path $root 'out/build/curved_world.exe'
    [ordered]@{schema=1;utc=[DateTime]::UtcNow.ToString('o');executable=$executable;executable_sha256=(Get-FileHash -LiteralPath $executable -Algorithm SHA256).Hash.ToLowerInvariant();files=@($files)} |
        ConvertTo-Json -Depth 5 | Set-Content -LiteralPath (Join-Path $evidence 'qualified-source.json')
}

Push-Location $root
try {
    switch ($Stage) {
        'Readiness' {
            $receipts = foreach ($owner in @('foundation','combat','matches','landscape','visuals','audio')) {
                $path = Join-Path $root "out/content-migration-20261118/$owner/ready.json"
                if (Test-Path -LiteralPath $path) {
                    $receipt = Get-Content -LiteralPath $path -Raw | ConvertFrom-Json
                    [ordered]@{owner=$owner;state=$receipt.state;receipt=$path;details=$receipt}
                } else { [ordered]@{owner=$owner;state='working';receipt=$path} }
            }
            $receipts | ConvertTo-Json -Depth 20 | Set-Content -LiteralPath (Join-Path $evidence 'readiness.json')
            $receipts | ForEach-Object { Write-Output "$($_.owner): $($_.state)" }
        }
        'Build' {
            if (!$Target) {
                foreach($lane in 'foundation','combat','matches','landscape','visuals','audio') {
                    $ready=Get-Content -Raw -LiteralPath (Join-Path $root "out/content-migration-20261118/$lane/ready.json") | ConvertFrom-Json
                    if($ready.state -ne 'ready') { throw "Final build needs the completed $lane source handoff" }
                }
            }
            $buildArgs=@{Jobs=4;Target=$Target}
            if($InstallDirectory) {
                $destination=[IO.Path]::GetFullPath($(if([IO.Path]::IsPathRooted($InstallDirectory)){$InstallDirectory}else{Join-Path $root $InstallDirectory}))
                if(!$destination.StartsWith($evidence.TrimEnd('\')+'\',[StringComparison]::OrdinalIgnoreCase)) {
                    throw 'Qualification installation must remain in its own evidence directory'
                }
                $buildArgs.InstallDirectory=$destination
                $buildArgs.InstallComponents=@('Runtime')
            } else { $buildArgs.NoInstall=$true }
            $started=[DateTime]::UtcNow
            try { & (Join-Path $PSScriptRoot 'build.ps1') @buildArgs }
            finally {
                $last=Get-Content -Raw -LiteralPath (Join-Path $root 'out/build/last-build.json') | ConvertFrom-Json
                $receipt=Join-Path $evidence $ReceiptName
                if($last.target -eq $Target -and [DateTime]$last.started_utc -ge $started) {
                    Copy-Item -LiteralPath (Join-Path $root 'out/build/last-build.json') -Destination $receipt
                } else {
                    [ordered]@{success=$false;state='writer_not_acquired';requested_target=$Target;attempt_utc=$started.ToString('o');previous_writer_receipt=$last} |
                        ConvertTo-Json -Depth 6 | Set-Content -LiteralPath $receipt
                }
            }
        }
        'Tests' {
            & (Join-Path $PSScriptRoot 'test.ps1') -BuildDirectory (Join-Path $root 'out/build') -ResultsDirectory (Join-Path $evidence 'tests') 2>&1 |
                Tee-Object -FilePath (Join-Path $evidence 'tests.log')
        }
        'Manifest' { Write-QualificationManifest }
    }
} finally { Pop-Location }
