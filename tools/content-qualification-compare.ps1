$ErrorActionPreference='Stop'
$root=Split-Path -Parent $PSScriptRoot
$q=Join-Path $root 'out/content-migration-20261118/qualification'
$baseline=Join-Path $q 'baseline'
$after=Join-Path $q 'native-samples'
New-Item -ItemType Directory -Force -Path $after | Out-Null
$oldPath=$env:PATH
$receipts=@()
try {
    $env:PATH=(Join-Path $root '.tools/llvm-mingw-20260616-ucrt-x86_64/bin')+';'+$env:PATH
    $cases=@(
        @{name='tideglass-survey';exe='out/build/src/modes/tideglass/curved_tideglass_tests.exe';args=@($root,'--survey',(Join-Path $after 'tideglass-survey'))},
        @{name='cinderlock-probe';exe='out/build/src/modes/cinderlock/curved_cinderlock_tests.exe';args=@($root,'--probe')},
        @{name='kilnwater-placement';exe='out/build/src/modes/kilnwater/curved_kilnwater_tests.exe';args=@($root,'--placement-audit')},
        @{name='saltwake-layout';exe='out/build/src/modes/saltwake/curved_saltwake_tests.exe';args=@($root,'--layout-report',(Join-Path $after 'saltwake-layout.json'))}
    )
    foreach($case in $cases) {
        $program=Join-Path $root $case.exe
        $programBefore=(Get-FileHash -LiteralPath $program -Algorithm SHA256).Hash.ToLowerInvariant()
        $log=Join-Path $after ($case.name+'.log')
        $watch=[Diagnostics.Stopwatch]::StartNew()
        & $program @($case.args) > $log 2>&1
        $code=$LASTEXITCODE
        $files=@($case.name+'.log')
        if($case.name -eq 'tideglass-survey') {
            $files+=@('tideglass-survey/native-metrics.json','tideglass-survey/terrain-comparison.csv')
        }
        if($case.name -eq 'saltwake-layout') { $files+='saltwake-layout.json' }
        $checks=foreach($relative in $files) {
            $beforeFile=Join-Path $baseline $relative
            $afterFile=Join-Path $after $relative
            $beforeHash=(Get-FileHash -LiteralPath $beforeFile -Algorithm SHA256).Hash.ToLowerInvariant()
            $afterHash=if(Test-Path -LiteralPath $afterFile){(Get-FileHash -LiteralPath $afterFile -Algorithm SHA256).Hash.ToLowerInvariant()}else{''}
            [ordered]@{path=$relative;unchanged=($beforeHash -ceq $afterHash);baseline_sha256=$beforeHash;current_sha256=$afterHash}
        }
        $programAfter=(Get-FileHash -LiteralPath $program -Algorithm SHA256).Hash.ToLowerInvariant()
        $receipts+=[ordered]@{name=$case.name;program=$program;executable_sha256=$programBefore;executable_unchanged=($programBefore -ceq $programAfter);exit_code=$code;seconds=$watch.Elapsed.TotalSeconds;files=@($checks)}
        Write-Output "$($case.name): exit=$code; identical=$(@($checks | Where-Object {!$_.unchanged}).Count -eq 0)"
    }
    [ordered]@{schema=1;utc=[DateTime]::UtcNow.ToString('o');samples=$receipts} |
        ConvertTo-Json -Depth 8 | Set-Content -LiteralPath (Join-Path $q 'sample-comparison.json')
    if(@($receipts | Where-Object {$_.exit_code -ne 0}).Count) { throw 'A native sample failed; see preserved sample logs' }
    if(@($receipts | Where-Object {!$_.executable_unchanged}).Count) { throw 'A sample executable changed during qualification' }
    if(@($receipts.files | Where-Object {!$_.unchanged}).Count) { throw 'A measured native sample changed; see preserved before/after evidence' }
} finally { $env:PATH=$oldPath }
