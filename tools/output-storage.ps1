# Per-user storage adapter. Unregistered checkouts keep their ordinary local layout.
function Get-ProjectOutputStorageRuntime {
    $control = Join-Path $env:USERPROFILE '.codex\project-storage'
    $config = Join-Path $control 'config.json'
    if (!(Test-Path -LiteralPath $config -PathType Leaf)) { return $null }
    $manager = Join-Path $control 'project-storage.py'
    if (!(Test-Path -LiteralPath $manager -PathType Leaf)) { throw "Registered output storage manager is missing: $manager" }
    $settings = Get-Content -LiteralPath $config -Raw | ConvertFrom-Json
    if (!(Test-Path -LiteralPath $settings.python -PathType Leaf)) { throw 'Registered storage Python runtime is missing.' }
    return @{ Python = [string]$settings.python; Manager = $manager; Config = $config }
}

function Invoke-ProjectStorageMutation($Runtime, [string[]]$Arguments) {
    # The coordinator reports RegistryBusyError before entering its mutation.
    # Retrying that response is safe even for publication. Never replay an
    # operation that failed after acquiring the lock.
    for ($attempt = 1; ; $attempt++) {
        $reply = & {
            $ErrorActionPreference = 'Continue'  # Windows PowerShell 5 wraps redirected native stderr.
            $PSNativeCommandUseErrorActionPreference = $false
            & $Runtime.Python -B $Runtime.Manager --config $Runtime.Config @Arguments 2>&1
        }
        if ($LASTEXITCODE -eq 0) { return $reply }
        $detail = ($reply | ForEach-Object { $_.ToString() }) -join "`n"
        $failure = $null
        try { $failure = $detail | ConvertFrom-Json -ErrorAction Stop } catch {}
        if ($null -eq $failure -or !$failure.PSObject.Properties['type'] -or
            $failure.type -cne 'RegistryBusyError') {
            throw "Storage operation '$($Arguments[0])' failed: $detail"
        }
        if ($attempt % 5 -eq 1) {
            Write-Host "[Storage] Waiting for another storage operation to finish before '$($Arguments[0])'. Press Ctrl+C to cancel."
        }
        Start-Sleep -Seconds 2
    }
}

function Initialize-ProjectOutputStorage([Parameter(Mandatory=$true)][string]$RepositoryRoot) {
    $runtime = Get-ProjectOutputStorageRuntime
    if (!$runtime) { return }
    $result = Invoke-ProjectStorageMutation $runtime @('prepare', '--repo', $RepositoryRoot)
    # Keep native tool stdout clean; durable events and pending deltas are in status.
    $null = $result
}

function Test-ProjectOutputStorageAlias([Parameter(Mandatory=$true)][string]$Path) {
    $runtime = Get-ProjectOutputStorageRuntime
    if (!$runtime) { return $false }
    $result = & $runtime.Python -B $runtime.Manager --config $runtime.Config check-alias --path $Path 2>$null
    if ($LASTEXITCODE -ne 0) { return $false }
    try { return [bool](($result -join "`n" | ConvertFrom-Json).valid) } catch { return $false }
}

function New-ProjectOutputStoragePath([Parameter(Mandatory=$true)][string]$Project, [Parameter(Mandatory=$true)][string]$RelativePath) {
    $runtime = Get-ProjectOutputStorageRuntime
    if (!$runtime) { throw 'New-ProjectOutputStoragePath requires local storage enrollment.' }
    $result = Invoke-ProjectStorageMutation $runtime @('path', '--project', $Project, '--relative', $RelativePath)
    return [string](($result -join "`n") | ConvertFrom-Json)
}

function Register-ProjectLocalState([Parameter(Mandatory=$true)][string]$Project, [Parameter(Mandatory=$true)][string]$RelativePath) {
    $runtime = Get-ProjectOutputStorageRuntime
    if (!$runtime) { throw 'Register-ProjectLocalState requires local storage enrollment.' }
    $result = Invoke-ProjectStorageMutation $runtime @('pin', '--project', $Project, '--relative', $RelativePath)
    return [string](($result -join "`n") | ConvertFrom-Json)
}

function Get-ProjectOutputStorageAliases([Parameter(Mandatory=$true)][string]$RepositoryRoot) {
    $runtime = Get-ProjectOutputStorageRuntime
    if (!$runtime) { return }
    $result = & $runtime.Python -B $runtime.Manager --config $runtime.Config valid-aliases --repo $RepositoryRoot
    if ($LASTEXITCODE -ne 0) { throw 'Could not attest registered output aliases.' }
    return (($result -join "`n") | ConvertFrom-Json)
}

function Get-ProjectLocalStatePath([Parameter(Mandatory=$true)][string]$RepositoryRoot, [Parameter(Mandatory=$true)][string]$RelativePath) {
    $runtime = Get-ProjectOutputStorageRuntime
    if (!$runtime) { return Join-Path $RepositoryRoot $RelativePath }
    $result = & $runtime.Python -B $runtime.Manager --config $runtime.Config state-path --repo $RepositoryRoot --relative $RelativePath
    if ($LASTEXITCODE -ne 0) { throw 'Could not resolve protected C state.' }
    return [string](($result -join "`n") | ConvertFrom-Json)
}

function Ensure-ProjectOutputStoragePath([Parameter(Mandatory=$true)][string]$RepositoryRoot, [Parameter(Mandatory=$true)][string]$RelativePath,[switch]$NoEmptyFallback) {
    $runtime = Get-ProjectOutputStorageRuntime
    if (!$runtime) { return Join-Path $RepositoryRoot $RelativePath }
    $settings=Get-Content -LiteralPath $runtime.Config -Raw | ConvertFrom-Json
    $registered=@($settings.projects | Where-Object { [IO.Path]::GetFullPath($_.repo).TrimEnd('\','/') -ieq [IO.Path]::GetFullPath($RepositoryRoot).TrimEnd('\','/') })
    if(!$registered.Count){return Join-Path $RepositoryRoot $RelativePath}
    if($NoEmptyFallback){
        $result=Invoke-ProjectStorageMutation $runtime @('path', '--project', $registered[0].name, '--relative', $RelativePath, '--lazy-fallback')
        return [string](($result -join "`n")|ConvertFrom-Json)
    }
    return New-ProjectOutputStoragePath -Project $registered[0].name -RelativePath $RelativePath
}

function Move-ProjectOutputStorageDirectory([Parameter(Mandatory=$true)][string]$RepositoryRoot,[Parameter(Mandatory=$true)][string]$SourceRelativePath,[Parameter(Mandatory=$true)][string]$DestinationRelativePath){
    $runtime=Get-ProjectOutputStorageRuntime
    $registered=@()
    if($runtime){$settings=Get-Content -LiteralPath $runtime.Config -Raw|ConvertFrom-Json;$registered=@($settings.projects|Where-Object{[IO.Path]::GetFullPath($_.repo).TrimEnd('\','/') -ieq [IO.Path]::GetFullPath($RepositoryRoot).TrimEnd('\','/')})}
    if(!$registered.Count){[IO.Directory]::Move((Join-Path $RepositoryRoot $SourceRelativePath),(Join-Path $RepositoryRoot $DestinationRelativePath));return Join-Path $RepositoryRoot $DestinationRelativePath}
    $result=Invoke-ProjectStorageMutation $runtime @('publish', '--project', $registered[0].name, '--source', $SourceRelativePath, '--destination', $DestinationRelativePath)
    return [string](($result -join "`n")|ConvertFrom-Json)
}
