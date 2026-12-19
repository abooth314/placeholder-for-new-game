param([string]$OutputRoot = 'out/content-migration-20261118/matches/acceptance')
$ErrorActionPreference = 'Stop'
$repo = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../..'))
$destination = if ([IO.Path]::IsPathRooted($OutputRoot)) { [IO.Path]::GetFullPath($OutputRoot) } else { [IO.Path]::GetFullPath((Join-Path $repo $OutputRoot)) }
$prefix = $repo.TrimEnd([IO.Path]::DirectorySeparatorChar) + [IO.Path]::DirectorySeparatorChar
if (-not $destination.StartsWith($prefix, [StringComparison]::OrdinalIgnoreCase)) { throw 'Acceptance output must stay under the repository root.' }
if (Test-Path -LiteralPath $destination) { throw 'Use a new test-owned output directory; existing acceptance evidence is preserved.' }
New-Item -ItemType Directory -Path $destination | Out-Null
$encoding = [Text.UTF8Encoding]::new($false)
$cases = @()
foreach ($case in @(
    @{name='beacon'; fixture='beacon'; folder='beacon'; sessions='relay:beacon'},
    @{name='same-field'; fixture='same-field'; folder='rules'; sessions='relay_rules:first,relay_rules:second'}
)) {
    $caseRoot = Join-Path $destination $case.name
    $userRoot = Join-Path $caseRoot 'user'
    $mods = Join-Path $userRoot 'mods'
    New-Item -ItemType Directory -Path $mods -Force | Out-Null
    $source = [IO.Path]::GetFullPath((Join-Path $repo ('tests/fixtures/content-matches/' + $case.fixture)))
    $packTarget = [IO.Path]::GetFullPath((Join-Path $mods $case.folder))
    if (-not $source.StartsWith($prefix, [StringComparison]::OrdinalIgnoreCase) -or -not $packTarget.StartsWith($prefix, [StringComparison]::OrdinalIgnoreCase)) { throw 'Invalid acceptance fixture containment.' }
    Copy-Item -LiteralPath $source -Destination $packTarget -Recurse
    $enabled = @{schema=1; enabled=@($case.folder)} | ConvertTo-Json
    [IO.File]::WriteAllText((Join-Path $userRoot 'enabled-mods.json'), $enabled, $encoding)
    $cases += @{name=$case.name; user=$userRoot; sessions=$case.sessions; output=(Join-Path $caseRoot 'evidence');
        arguments=@('--user',$userRoot,'--pack-match-diagnostic',$case.sessions,'--output',(Join-Path $caseRoot 'evidence'))}
}
$receipt = @{state='prepared'; scope='Fresh isolated user directories; no native executable run'; cases=$cases}
[IO.File]::WriteAllText((Join-Path $destination 'cases.json'), ($receipt | ConvertTo-Json -Depth 6), $encoding)
Write-Output "Prepared two native acceptance cases at $destination"
