# Run the frozen Field roster in a separate profile and verified runtime.
[CmdletBinding()]
param(
    [ValidateSet('Archers','Longbow','Mixed','Live','Abilities','Duels','Arena','Posts','Coppermere','Timberline')]
    [string]$Mode = 'Archers',
    [string]$Models,
    [ValidateRange(1,4)][int]$Jobs = 4,
    [uint32]$Seed,
    [switch]$VerifyOnly,
    [switch]$Agent,
    [ValidateRange(1,5000)][int]$Frames = 180,
    [ValidateRange(1,3600)][int]$ProfileSeconds = 8,
    [switch]$PrepareOnly
)
$ErrorActionPreference = 'Stop'
$tools = Split-Path -Parent $PSScriptRoot
$repo = Split-Path -Parent $tools
. (Join-Path $tools 'output-storage.ps1')
Initialize-ProjectOutputStorage -RepositoryRoot $repo
$runtime = Get-ProjectOutputStorageRuntime
$project = $null
if ($runtime) {
    $registry = Get-Content -LiteralPath $runtime.Config -Raw | ConvertFrom-Json
    $owners = @($registry.projects | Where-Object { [IO.Path]::GetFullPath($_.repo) -ieq [IO.Path]::GetFullPath($repo) })
    if ($owners.Count -gt 1) { throw 'More than one storage owner for this checkout.' }
    if ($owners.Count) { $project = $owners[0] }
}
$selection = $null
$bundled = Join-Path $repo 'assets/core/combat-models/field'
if (!$Models) {
    $Models = $bundled
}
$manifest = Join-Path $Models 'roster.json'
if (Test-Path -LiteralPath $manifest -PathType Leaf) {
    $selection = Get-Content -LiteralPath $manifest -Raw | ConvertFrom-Json
} elseif (!$PSBoundParameters.ContainsKey('Models')) {
    throw 'The bundled Field roster manifest is missing.'
}
$folder = (Get-Item -LiteralPath $Models).FullName
# External banks must match the shipped graph, including when they have
# no manifest of their own. The native reader validates it again at load.
$graph = Get-Content -LiteralPath (Join-Path $bundled 'roster.json') -Raw | ConvertFrom-Json
$format = [uint32]$graph.format
$floats = [uint32]$graph.parameters_per_role
if (!$format -or !$floats) { throw 'Invalid bundled Field graph.' }
if ($selection -and ($selection.format -ne $format -or $selection.parameters_per_role -ne $floats)) {
    throw 'This Field roster requires a different model layout.'
}
foreach ($role in 0,1,2,3,5,6) {
    $name = "role-$role.field"
    $file = Join-Path $folder $name
    $payload = [IO.File]::ReadAllBytes($file)
    if ($payload.Length -lt 32 -or [Text.Encoding]::ASCII.GetString($payload,0,8) -cne 'AHFIELD1' -or
        [BitConverter]::ToUInt32($payload,8) -ne $format -or
        [BitConverter]::ToUInt32($payload,12) -ne $role -or
        [BitConverter]::ToUInt32($payload,20) -ne $floats -or
        $payload.Length -ne (32 + 4 * [BitConverter]::ToUInt32($payload,20))) {
        throw "Missing or incorrect Field bank $file."
    }
    $sha = (Get-FileHash -LiteralPath $file -Algorithm SHA256).Hash
    if ($selection -and $sha -ine $selection.sha256.$name) { throw "Selected bank differs from the evaluated file $name." }
    Write-Host "[Field] $name  $sha"
}
if ($VerifyOnly) { return }
if ($Agent -and !$PrepareOnly) {
    if (Get-Process -Name 'curved_world' -ErrorAction SilentlyContinue) { throw 'Already playing. Leaving the active game alone.' }
    $active = @(Get-Process -Name 'curved*','field_*' -ErrorAction SilentlyContinue)
    if ($active.Count -ge 2) { throw 'Both native experiment slots are active.' }
}
$play = 'out/field-spectator'
if ($project -and $project.pins -notcontains "$play/profile") {
    $null = Register-ProjectLocalState -Project $project.name -RelativePath "$play/profile"
}
$arguments = @('--field-policy',$folder)
$matchesByName = @{
    Arena='core:fieldarena'
    Posts='core:fieldposts'
    Coppermere='core:fieldmere'
    Timberline='core:fieldgulch'
}
if ($matchesByName.ContainsKey($Mode)) {
    $arguments += @('--session',$matchesByName[$Mode])
} elseif ($Mode -eq 'Longbow') {
    $arguments += @('--session','core:fieldlong')
    if ($PSBoundParameters.ContainsKey('Seed')) { $arguments += @('--ai-test-seed',[string]$Seed) }
} else {
    $arguments += @('--session','core:aitest','--ai-test-targets','moving','--ai-test-setup','mixed','--ai-test-unshaped')
    if ($PSBoundParameters.ContainsKey('Seed')) { $arguments += @('--ai-test-seed',[string]$Seed) }
    switch ($Mode) {
        Archers   { $arguments += @('--ai-test-classes','archer','--ai-test-copies','1','--ai-test-distractions','contacts','--field-lesson','4') }
        Mixed     { $arguments += @('--ai-test-copies','1','--ai-test-distractions','contacts','--field-lesson','4') }
        Live      { $arguments += @('--ai-test-copies','1','--ai-test-distractions','live-fire') }
        Abilities { $arguments += @('--ai-test-copies','1','--ai-test-distractions','abilities') }
        Duels     { $arguments += @('--ai-test-copies','1','--ai-test-distractions','mirror-duels') }
    }
}
if ($Agent) {
    if ($Mode -in 'Coppermere','Timberline') {
        $arguments += @('--profile-seconds',[string]$ProfileSeconds)
    } else {
        $arguments += @('--frames',[string]$Frames)
    }
}
$launch = @{
    PlaytestDirectory=(Join-Path $repo $play)
    Agent=[bool]$Agent
    PrepareOnly=[bool]$PrepareOnly
    GameArguments=$arguments
    Jobs=$Jobs
}
& (Join-Path $tools 'playtest.ps1') @launch
