param([switch]$SkipBuild)
$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
$prototypeRoot = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..'))
$workshopOut = Join-Path $prototypeRoot 'out\water-workshop'
$buildRoot = Join-Path $workshopOut 'build'
if (!$SkipBuild) { & (Join-Path $PSScriptRoot 'Build.ps1') }
if (!(Test-Path -LiteralPath (Join-Path $buildRoot 'water_workshop.exe'))) { throw 'Build the workshop first' }
$evidence = Join-Path $workshopOut 'evidence'
[IO.Directory]::CreateDirectory($evidence) | Out-Null
$cases = @(
    @{Name='01-shallows'; Scenario=1; Frames=120},
    @{Name='02-surface'; Scenario=2; Frames=120},
    @{Name='03-underwater'; Scenario=3; Frames=120},
    @{Name='03-detached-camera'; Scenario=3; Frames=120; Extra=@('--dry-camera')},
    @{Name='03-reduced-motion'; Scenario=3; Frames=120; Extra=@('--reduced-motion')},
    @{Name='04-critical-air'; Scenario=4; Frames=90},
    @{Name='04-drowning'; Scenario=4; Frames=210},
    @{Name='05-deep-fall'; Scenario=5; Frames=120},
    @{Name='06-shallow-fall'; Scenario=6; Frames=120},
    @{Name='07-water-walking'; Scenario=7; Frames=120},
    @{Name='08-air-pocket'; Scenario=8; Frames=120},
    @{Name='09-ai-resurface'; Scenario=9; Frames=120},
    @{Name='10-fatigue'; Scenario=10; Frames=210}
)
$reports = @{}
foreach ($case in $cases) {
    $frame = Join-Path $evidence ($case.Name + '.bmp')
    $arguments = @('--scenario', $case.Scenario, '--frames', $case.Frames, '--capture', $frame)
    if ($case.ContainsKey('Extra')) { $arguments += $case.Extra }
    & (Join-Path $buildRoot 'water_workshop.exe') @arguments
    if ($LASTEXITCODE) { throw "Preview failed: $($case.Name)" }
    $report = Get-Content -LiteralPath ($frame + '.json') -Raw | ConvertFrom-Json
    if ($report.gl_error -ne 0 -or !$report.shader_compiled) { throw "Rendering failed: $($case.Name)" }
    $reports[$case.Name] = $report
}
function Assert-Workshop([bool]$Condition, [string]$Message) { if (!$Condition) { throw $Message } }
Assert-Workshop ($reports['01-shallows'].mode -eq 'Wading') 'Shallows did not select wading'
Assert-Workshop ($reports['02-surface'].breath_seconds -eq 180) 'Surface swimming consumed breath'
Assert-Workshop ($reports['03-underwater'].breath_seconds -eq 176) 'Underwater breath timing mismatch'
Assert-Workshop ($reports['03-detached-camera'].mouth_wet -and $reports['03-detached-camera'].camera_water_blend -eq 0) 'Camera/mouth separation failed'
Assert-Workshop ($reports['03-reduced-motion'].refraction -eq 0 -and $reports['03-reduced-motion'].bubble_rate -eq 0) 'Reduced motion retained moving effects'
Assert-Workshop ($reports['04-critical-air'].health -eq 100 -and $reports['04-critical-air'].breath_seconds -eq 2) 'Critical air ticked damage early'
Assert-Workshop ($reports['04-drowning'].health -eq 80) 'Drowning did not apply two elapsed damage ticks'
Assert-Workshop ($reports['05-deep-fall'].fall_damage -eq 0 -and $reports['05-deep-fall'].health -eq 100) 'Deep water did not cancel the fall'
Assert-Workshop ($reports['06-shallow-fall'].fall_damage -gt 60) 'Shallow water incorrectly cancelled the fall'
Assert-Workshop ($reports['07-water-walking'].fall_damage -gt 50 -and $reports['07-water-walking'].mode -eq 'Water walking') 'Water walking incorrectly cushioned the fall'
Assert-Workshop ($reports['08-air-pocket'].air_pocket -and $reports['08-air-pocket'].breath_seconds -eq 40) 'Air pocket did not refill breath'
Assert-Workshop (!$reports['09-ai-resurface'].mouth_wet -and $reports['09-ai-resurface'].health -eq 100 -and $reports['09-ai-resurface'].breath_seconds -gt 15) 'AI advice did not reach air'
Assert-Workshop ($reports['10-fatigue'].health -eq 70 -and $reports['10-fatigue'].breath_seconds -eq 180) 'Fatigue was not independent of breathing'
& (Join-Path $buildRoot 'water_tests.exe') | Tee-Object -FilePath (Join-Path $workshopOut 'tests.txt')
if ($LASTEXITCODE) { throw 'Domain verification failed' }
$receipt = [ordered]@{ status='passed'; domain_cases=29; rendered_cases=$cases.Count; opengl_errors=0; live_game_integrated=$false; reports=$reports }
$receipt | ConvertTo-Json -Depth 8 | Set-Content -LiteralPath (Join-Path $workshopOut 'verification.json') -Encoding UTF8
Write-Output "Verified 29 domain cases and $($cases.Count) native rendered cases."
