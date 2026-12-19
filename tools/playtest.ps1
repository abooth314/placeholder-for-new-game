param(
    [switch]$PrepareOnly,
    [switch]$Rebuild,
    [switch]$Agent,
    [ValidateRange(1,4)][int]$Jobs = 4,
    [string[]]$GameArguments = @(),
    [string]$SourceDirectory = '',
    [string]$PlaytestDirectory = '',
    [switch]$Valley
)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'build-common.ps1')
$repo = Split-Path -Parent $PSScriptRoot
if (Get-Command Initialize-ProjectOutputStorage -CommandType Function -ErrorAction SilentlyContinue) {
    Initialize-ProjectOutputStorage -RepositoryRoot $repo
}
$source = if ($SourceDirectory) { [IO.Path]::GetFullPath($SourceDirectory) } else { $repo }
$target = 'curved_world'
$executableName = $target + '.exe'
$playerRelative = if ($Valley) { 'out/valley-playtest' } else { 'out/playtest' }
$agentRelative = if ($Valley) { 'out/agent-valley-playtest' } else { 'out/agent-playtest' }
$playerPlaytest = [IO.Path]::GetFullPath((Join-Path $repo $playerRelative))
$playtest = if ($PlaytestDirectory) { [IO.Path]::GetFullPath($PlaytestDirectory) } elseif ($Agent) {
    Join-Path $repo $agentRelative
} else { $playerPlaytest }
$boundary = $repo.TrimEnd('\','/') + [IO.Path]::DirectorySeparatorChar
if (!$playtest.StartsWith($boundary, [StringComparison]::OrdinalIgnoreCase)) { throw 'Playtest outputs must be inside this repository' }
$playtest = (Join-CurvedOwnedPath $repo $playtest.Substring($boundary.Length)).TrimEnd('\','/')
$separator = [IO.Path]::DirectorySeparatorChar
foreach ($relative in @('out/playtest','out/valley-playtest','out/coppermere-playtest')) {
    if (!$Agent -and $relative -ceq $playerRelative) { continue }
    $reserved = [IO.Path]::GetFullPath((Join-Path $repo $relative))
    if ($playtest -ieq $reserved -or
        $playtest.StartsWith($reserved + $separator, [StringComparison]::OrdinalIgnoreCase) -or
        $reserved.StartsWith($playtest + $separator, [StringComparison]::OrdinalIgnoreCase)) {
        throw "Playtest outputs must be separate from the player-owned $relative directory"
    }
}
if ($source -ine $repo) {
    if (!$source.StartsWith($boundary, [StringComparison]::OrdinalIgnoreCase)) { throw 'Source copies must be inside this repository' }
    $source = Join-CurvedOwnedPath $repo $source.Substring($boundary.Length)
}
foreach ($argument in $GameArguments) {
    if ($argument -in @('--user','--assets','--output')) { throw 'Playtest owns --user, --assets and --output; edit the source tree or use the direct executable for custom paths' }
}
if(Get-Command Ensure-ProjectOutputStoragePath -CommandType Function -ErrorAction SilentlyContinue){
    $playtestRelative=$playtest.Substring($repo.TrimEnd('\','/').Length+1).Replace('\','/')
    foreach($generated in @('cache','bundles','reports','staging')){
        $null=Ensure-ProjectOutputStoragePath -RepositoryRoot $repo -RelativePath ($playtestRelative+'/'+$generated)
    }
}
$runName = (Get-Date -Format 'yyyyMMdd-HHmmss-fff') + '-' + [guid]::NewGuid().ToString('N').Substring(0,8)
$report = Join-CurvedOwnedPath $playtest ('reports/' + $runName)
[IO.Directory]::CreateDirectory($report) | Out-Null
$currentPath = Join-CurvedOwnedPath $playtest 'current.json'
$setup = Join-Path $PSScriptRoot 'setup-toolchain.ps1'
$tools = Get-CurvedTools (Join-Path $repo '.tools') $setup
$fingerprint = Get-CurvedToolchainFingerprint $tools $setup

function Get-RuntimeManifest([string]$Root) {
    $paths = @()
    $requiredFiles = @($executableName,'libc++.dll','libunwind.dll','README.md','THIRD_PARTY_NOTICES.md','assets/valley/pack.json')
    $requiredDirectories = @('assets','docs','notices','user')
    foreach ($name in $requiredFiles) {
        if (!(Test-Path -LiteralPath (Join-CurvedOwnedPath $Root $name) -PathType Leaf)) { throw "Incomplete playtest: $name" }
    }
    # Include every runtime file; an extra/retired asset also invalidates a hit.
    foreach ($directory in $requiredDirectories) {
        if (!(Test-Path -LiteralPath (Join-CurvedOwnedPath $Root $directory) -PathType Container)) { throw "Incomplete playtest: $directory" }
    }
    foreach ($item in Get-ChildItem -LiteralPath $Root -Force) {
        if ($item.PSIsContainer) { $paths += @(Get-CurvedTreePaths $Root $item.Name) }
        elseif ($item.Name -cne 'manifest.json') { $paths += $item.Name }
    }
    Get-CurvedFileManifest $Root $paths
}

function Test-Bundle([string]$BuildId, [string]$ExpectedRuntimeHash = '') {
    if ($BuildId -cnotmatch '^build-[a-f0-9]{16}-[a-f0-9]{16}$') { throw 'Invalid playtest build identity' }
    $directory = Join-CurvedOwnedPath $playtest ('bundles/' + $BuildId)
    $manifest = Read-CurvedJson (Join-CurvedOwnedPath $directory 'manifest.json')
    if (!$manifest.PSObject.Properties['schema'] -or $manifest.schema -ne 1) { throw "Unsupported playtest bundle schema: $directory" }
    $actual = @(Get-RuntimeManifest $directory)
    $hash = Get-CurvedManifestHash $actual
    $exe = @($actual | Where-Object { $_.path -ceq $executableName })[0]
    if ($manifest.build_id -cne $BuildId -or $manifest.runtime_sha256 -cne $hash -or
        $manifest.executable_sha256 -cne $exe.sha256 -or
        $BuildId -cne ('build-' + $exe.sha256.Substring(0,16) + '-' + $hash.Substring(0,16)) -or
        ($ExpectedRuntimeHash -and $hash -cne $ExpectedRuntimeHash)) {
        throw "Frozen playtest files changed: $directory. Evidence was preserved; use -Rebuild for a fresh compilation."
    }
    foreach ($dll in @('libc++.dll','libunwind.dll')) {
        if ((Get-CurvedHash (Join-Path $directory $dll)) -cne (Get-CurvedHash (Join-Path $tools.bin $dll))) { throw "Playtest runtime differs from the pinned toolchain: $dll" }
    }
    return [pscustomobject]@{id=$BuildId; directory=$directory; manifest=$manifest; files=$actual}
}

function Get-LocalLaunchRuntime($Bundle) {
    # A frozen bundle can live on the enrolled SSD, but package/source guards
    # deliberately reject redirected ancestors. Launch an independently verified
    # ordinary C runtime; do not weaken the native path guard or touch the bundle.
    if (!(Get-Command Test-ProjectOutputStorageAlias -CommandType Function -ErrorAction SilentlyContinue)) { return $Bundle.directory }
    $redirected = $false
    $cursor = [IO.DirectoryInfo]::new($Bundle.directory)
    while ($cursor) {
        if ($cursor.Exists -and ($cursor.Attributes -band [IO.FileAttributes]::ReparsePoint) -and
            (Test-ProjectOutputStorageAlias -Path $cursor.FullName)) { $redirected = $true; break }
        $cursor = $cursor.Parent
    }
    if (!$redirected) { return $Bundle.directory }
    $storageRuntime = Get-ProjectOutputStorageRuntime
    if (!$storageRuntime) { throw 'The redirected runtime requires its registered local-state adapter.' }
    $storageConfig = Read-CurvedJson $storageRuntime.Config
    $project = @($storageConfig.projects | Where-Object { [IO.Path]::GetFullPath($_.repo) -ieq [IO.Path]::GetFullPath($repo) })
    if ($project.Count -ne 1) { throw 'No unique storage owner exists for this runtime.' }
    $localRelative = $playtestRelative + '-native-runtime'
    # Ordinary launches reuse the existing exact pin. state-path resolves
    # both protected backing and legacy C locations through the coordinator.
    $owner = $project[0]
    if ($owner.pins -contains $localRelative -and $owner.PSObject.Properties['state_mirrors'] -and
        @($owner.state_mirrors | Where-Object { $_.relative -eq $localRelative -and $_.kind -eq 'directory' }).Count -eq 1) {
        $localRoot = Get-ProjectLocalStatePath -RepositoryRoot $repo -RelativePath $localRelative
    } else {
        $localRoot = Register-ProjectLocalState -Project $owner.name -RelativePath $localRelative
    }
    $directory = Join-CurvedOwnedPath $localRoot $Bundle.id -RejectManagedOutputAliases
    if (Test-Path -LiteralPath $directory -PathType Container) {
        $actual = @(Get-RuntimeManifest $directory)
        if ((Get-CurvedManifestHash $actual) -cne $Bundle.manifest.runtime_sha256) {
            throw "The local frozen runtime changed; it was preserved at $directory"
        }
        return $directory
    }
    $requiredBytes = [long](($Bundle.files | Measure-Object -Property length -Sum).Sum) + 100MB
    $drive = [IO.DriveInfo]::new([IO.Path]::GetPathRoot($localRoot))
    if ($drive.AvailableFreeSpace -lt $requiredBytes) { throw 'Insufficient C space for the verified native runtime.' }
    $stage = Join-CurvedOwnedPath $localRoot ('stage-' + [guid]::NewGuid().ToString('N')) -RejectManagedOutputAliases
    [IO.Directory]::CreateDirectory($stage) | Out-Null
    foreach ($entry in $Bundle.files) {
        Copy-CurvedRuntimeFile (Join-CurvedOwnedPath $Bundle.directory $entry.path) (Join-CurvedOwnedPath $stage $entry.path -RejectManagedOutputAliases)
    }
    Copy-CurvedRuntimeFile (Join-CurvedOwnedPath $Bundle.directory 'manifest.json') (Join-CurvedOwnedPath $stage 'manifest.json')
    if ((Get-CurvedManifestHash @(Get-RuntimeManifest $stage)) -cne $Bundle.manifest.runtime_sha256) {
        throw "The ordinary C runtime did not verify; partial evidence remains at $stage"
    }
    $localBoundary = [IO.Path]::GetFullPath($localRoot).TrimEnd('\','/') + [IO.Path]::DirectorySeparatorChar
    foreach ($path in @($stage,$directory)) {
        if (![IO.Path]::GetFullPath($path).StartsWith($localBoundary,[StringComparison]::OrdinalIgnoreCase)) { throw 'Runtime publication escaped its registered owner.' }
    }
    Move-Item -LiteralPath $stage -Destination $directory
    Write-Host '[Playtest] Verified an ordinary C runtime for native package path guards.'
    return $directory
}

function Copy-DependencyArchives([string]$Snapshot) {
    $lock = Read-CurvedJson (Join-Path $Snapshot 'cmake/dependencies.lock.json')
    foreach ($dependency in $lock.dependencies) {
        if ($dependency.archive -notmatch '^[a-zA-Z0-9_.+-]+$' -or $dependency.sha256 -cnotmatch '^[a-f0-9]{64}$') { throw 'Invalid dependency pin' }
        $relative = '.dependencies/downloads/' + $dependency.archive
        $cached = Join-CurvedOwnedPath $repo $relative
        $copy = Join-CurvedOwnedPath $Snapshot $relative
        if (Test-Path -LiteralPath $cached -PathType Leaf) {
            if ((Get-CurvedHash $cached) -cne $dependency.sha256) { throw "Dependency archive checksum failed: $cached" }
            Copy-CurvedRuntimeFile $cached $copy
        }
        # If absent, CMake downloads the pinned URL and verifies its SHA-256 in
        # this private build. Active dependency source/build trees are not shared.
    }
}

function Read-LiveInputs {
    for ($attempt = 1; $attempt -le 3; ++$attempt) {
        try { return @(Get-CurvedSourceManifest $source) }
        catch [IO.IOException], [System.Management.Automation.ItemNotFoundException] {
            if ($attempt -eq 3) { throw }
            Start-Sleep -Milliseconds 75
        }
    }
}

function Select-Bundle {
    Write-Host '[Playtest] Hashing current source, content and workflow inputs.'
    $before = @(Read-LiveInputs)
    $sourceHash = Get-CurvedManifestHash $before
    $currentMatches = $false
    if (!$Rebuild -and (Test-Path -LiteralPath $currentPath -PathType Leaf)) {
        $current = Read-CurvedJson $currentPath
        if (!$current.PSObject.Properties['schema'] -or $current.schema -ne 1) { throw "Unsupported playtest selection schema: $currentPath" }
        $currentExecutable = if ($current.PSObject.Properties['executable']) { $current.executable } else { 'curved_world.exe' }
        $currentMatches = $currentExecutable -ceq $executableName -and $current.source -ieq $source -and
            $current.toolchain_sha256 -ceq $fingerprint
        if ($currentMatches -and $current.source_sha256 -ceq $sourceHash) {
            Write-Host '[Playtest] Source unchanged; verifying every frozen runtime file.'
            $selected = Test-Bundle $current.build_id $current.runtime_sha256
            Write-CurvedJson (Join-Path $report 'source-manifest.json') ([ordered]@{source=$source; source_sha256=$sourceHash; files=$before})
            Write-Host '[Playtest] Native compiler inputs: 0 (verified bundle reused; Ninja/CMake not invoked).'
            return [pscustomobject]@{bundle=$selected; source_hash=$sourceHash; mode='verified-cache'; owner=$current.owner; copied=0; removed=0;
                copied_content=0; removed_content=0; installed_content=0; native_work=(Get-CurvedBuildWork)}
        }
    }
    $ownerName = if ($Rebuild) { 'clean-' + $runName } else { 'incremental-' + $fingerprint.Substring(0,16) }
    if ($currentMatches) {
        # Keep using a successful clean build's warmed Ninja cache on later edits.
        $cleanOwner = [IO.Path]::GetFileName($current.owner)
        if ($cleanOwner -cmatch '^clean-[0-9]{8}-[0-9]{6}-[0-9]{3}-[a-f0-9]{8}$') {
            $candidate = Join-CurvedOwnedPath $playtest ('cache/' + $cleanOwner)
            if ($candidate -ieq $current.owner -and [IO.File]::Exists((Join-CurvedOwnedPath $candidate 'build/build.ninja'))) {
                $ownerName = $cleanOwner
            }
        }
    }
    $owner = Join-CurvedOwnedPath $playtest ('cache/' + $ownerName)
    $snapshot = Join-CurvedOwnedPath $owner 'source'
    $build = Join-CurvedOwnedPath $owner 'build'
    [IO.Directory]::CreateDirectory($snapshot) | Out-Null
    $ownerPath = Join-Path $owner 'owner.json'
    if (Test-Path -LiteralPath $ownerPath -PathType Leaf) {
        $identity = Read-CurvedJson $ownerPath
        if ($identity.source -ine $source -or $identity.toolchain_sha256 -cne $fingerprint) { throw 'Private build owner does not match this source/toolchain' }
    } else { Write-CurvedJson $ownerPath ([ordered]@{source=$source; toolchain_sha256=$fingerprint}) }
    $compiledPath = Join-Path $owner 'compiled-inputs.json'
    $compiled = @()
    if (Test-Path -LiteralPath $compiledPath -PathType Leaf) { $compiled = @((Read-CurvedJson $compiledPath).inputs) }
    Write-Host '[Playtest] Synchronizing the private source copy; preserving unchanged inputs.'
    $copied = 0
    $removed = 0
    $copiedContent = 0
    $removedContent = 0
    for ($attempt = 1; $attempt -le 3; ++$attempt) {
        try {
            $sync = Sync-CurvedSource $source $snapshot $before $compiled
            $copied += $sync.copied
            $removed += $sync.removed
            $copiedContent += $sync.copied_content
            $removedContent += $sync.removed_content
            $inputs = @(Get-CurvedSourceManifest $snapshot -IncludeWriteTimes)
            $snapshotHash = Get-CurvedManifestHash $inputs
            if ($snapshotHash -ceq $sourceHash) { break }
        } catch [IO.IOException], [System.Management.Automation.ItemNotFoundException] {
            if ($attempt -eq 3) { throw }
        }
        if ($attempt -eq 3) { throw 'Could not verify a complete private source copy after three attempts' }
        Write-Host '[Playtest] Files changed while taking the copy. Capturing the current inputs again.'
        $before = @(Read-LiveInputs)
        $sourceHash = Get-CurvedManifestHash $before
    }
    Write-CurvedJson (Join-Path $report 'source-manifest.json') ([ordered]@{source=$source; source_sha256=$sourceHash; files=$before})
    Write-Host "[Playtest] Private copy: $copied files refreshed, $removed removed; content among these: $copiedContent refreshed, $removedContent removed. These are copy counts, not compiler inputs."
    Copy-DependencyArchives $snapshot
    # Store the latest attempted inputs before calling the compiler, including
    # failed attempts. Reverting a partial build cannot resurrect stale objects.
    Write-CurvedJson $compiledPath ([ordered]@{state='attempted'; source_sha256=$sourceHash; inputs=$inputs})
    $stage = Join-CurvedOwnedPath $playtest ('staging/' + $runName)
    Write-Host "[Playtest] Building copied source with Ninja (maximum $Jobs jobs)."
    $buildParameters = @{SourceDirectory=$snapshot; BuildDirectory=$build; InstallDirectory=$stage; ToolchainDirectory=$tools.directory; Target=$target; Jobs=$Jobs}
    & (Join-Path $snapshot 'tools/build.ps1') @buildParameters *>&1 | Tee-Object -FilePath (Join-Path $report 'build.log') | Out-Host
    if (!$?) { throw 'Private source build failed; previous selection and all logs were preserved' }
    $buildReceipt = Read-CurvedJson (Join-Path $build 'last-build.json')
    Write-CurvedJson (Join-Path $report 'native-build.json') $buildReceipt
    if ((Get-CurvedManifestHash @(Get-CurvedSourceManifest $snapshot)) -cne $sourceHash) {
        throw 'Private source copy changed during compilation; no new playtest was selected'
    }
    Write-CurvedJson $compiledPath ([ordered]@{state='compiled'; source_sha256=$sourceHash; inputs=$inputs})
    $runtime = @(Get-RuntimeManifest $stage)
    $runtimeHash = Get-CurvedManifestHash $runtime
    $exe = @($runtime | Where-Object { $_.path -ceq $executableName })[0]
    $buildId = 'build-' + $exe.sha256.Substring(0,16) + '-' + $runtimeHash.Substring(0,16)
    Write-CurvedJson (Join-Path $stage 'manifest.json') ([ordered]@{schema=1; build_id=$buildId; source_sha256=$sourceHash;
        toolchain_sha256=$fingerprint; runtime_sha256=$runtimeHash; executable_sha256=$exe.sha256; created_utc=[DateTime]::UtcNow.ToString('o'); files=$runtime})
    $destination = Join-CurvedOwnedPath $playtest ('bundles/' + $buildId)
    [IO.Directory]::CreateDirectory((Split-Path -Parent $destination)) | Out-Null
    $selected = $null
    if (Test-Path -LiteralPath $destination) {
        try { $selected = Test-Bundle $buildId $runtimeHash }
        catch {
            if (!$Rebuild) { throw }
            $quarantine = Join-CurvedOwnedPath $playtest ('quarantine/' + $buildId + '-' + $runName)
            [IO.Directory]::CreateDirectory((Split-Path -Parent $quarantine)) | Out-Null
            # Preserve a changed bundle rather than overwrite its evidence.
            Move-Item -LiteralPath $destination -Destination $quarantine
            Write-Host "[Playtest] Preserved changed bundle: $quarantine"
        }
    }
    if (!(Test-Path -LiteralPath $destination)) {
        # Both absolute move endpoints are verified descendants of this owner.
        foreach ($entry in $runtime) {
            $path = Join-CurvedOwnedPath $stage $entry.path
            [IO.File]::SetAttributes($path, [IO.File]::GetAttributes($path) -bor [IO.FileAttributes]::ReadOnly)
        }
        Move-Item -LiteralPath $stage -Destination $destination
    }
    if (!$selected) { $selected = Test-Bundle $buildId $runtimeHash }
    Write-CurvedJson $currentPath ([ordered]@{schema=1; source=$source; source_sha256=$sourceHash; toolchain_sha256=$fingerprint;
        executable=$executableName; build_id=$buildId; runtime_sha256=$runtimeHash; owner=$owner; selected_utc=[DateTime]::UtcNow.ToString('o')})
    $installedContent = @($runtime | Where-Object { Test-CurvedContentPath $_.path }).Count
    return [pscustomobject]@{bundle=$selected; source_hash=$sourceHash; mode='source-build'; owner=$owner; copied=$copied; removed=$removed;
        copied_content=$copiedContent; removed_content=$removedContent; installed_content=$installedContent; native_work=$buildReceipt.native_work}
}

function Sync-Profile([string]$Bundle, [string]$Profile) {
    [IO.Directory]::CreateDirectory($Profile) | Out-Null
    $userSource = Join-Path $Bundle 'user'
    $paths = @('enabled-mods.json') + @(Get-CurvedTreePaths $userSource 'mods')
    $desired = @(Get-CurvedFileManifest $userSource $paths)
    $record = Join-CurvedOwnedPath $playtest 'profile-inputs.json'
    $wanted = @{}
    foreach ($entry in $desired) { $wanted[$entry.path] = $true }
    if (Test-Path -LiteralPath $record -PathType Leaf) {
        foreach ($entry in @((Read-CurvedJson $record).files)) {
            if (!$wanted.ContainsKey($entry.path)) {
                $retired = Join-CurvedOwnedPath $Profile $entry.path
                if (Test-Path -LiteralPath $retired -PathType Leaf) { Remove-Item -LiteralPath $retired -Force }
            }
        }
    }
    foreach ($entry in $desired) {
        $to = Join-CurvedOwnedPath $Profile $entry.path
        Copy-CurvedRuntimeFile (Join-CurvedOwnedPath $userSource $entry.path) $to
        [IO.File]::SetAttributes($to, [IO.FileAttributes]::Normal)
    }
    Write-CurvedJson $record ([ordered]@{files=$desired})
}

$prepare = Enter-CurvedLock (Join-CurvedOwnedPath $playtest 'prepare.lock')
try {
    $selection = Select-Bundle
    $verifiedContent = @($selection.bundle.files | Where-Object { Test-CurvedContentPath $_.path }).Count
    Write-Host "[Playtest] Runtime content files: $($selection.installed_content) installed, $verifiedContent verified; separate from native compilation."
    Write-CurvedJson (Join-Path $report 'preparation.json') ([ordered]@{success=$true; mode=$selection.mode; source_sha256=$selection.source_hash;
        build_id=$selection.bundle.id; executable_sha256=$selection.bundle.manifest.executable_sha256; owner=$selection.owner; copied_files=$selection.copied; removed_files=$selection.removed;
        copied_content_files=$selection.copied_content; removed_content_files=$selection.removed_content; installed_content_files=$selection.installed_content;
        verified_content_files=$verifiedContent; native_work=$selection.native_work})
    Write-CurvedJson (Join-CurvedOwnedPath $playtest 'last-preparation.json') ([ordered]@{report=$report; build_id=$selection.bundle.id; mode=$selection.mode; native_work=$selection.native_work})
} catch {
    Write-CurvedJson (Join-Path $report 'failure.json') ([ordered]@{success=$false; message=$_.Exception.Message; at=$_.ScriptStackTrace})
    throw
} finally { $prepare.Dispose() }

$profileDirectory = Join-CurvedOwnedPath $playtest 'profile'
if (Get-Command Get-ProjectLocalStatePath -CommandType Function -ErrorAction SilentlyContinue) {
    $profileRelative = $profileDirectory.Substring($repo.TrimEnd('\','/').Length+1).Replace('\','/')
    $profileDirectory = Get-ProjectLocalStatePath -RepositoryRoot $repo -RelativePath $profileRelative
}
$runLock = Enter-CurvedLock (Join-CurvedOwnedPath $profileDirectory 'running.lock')
try {
    $launchDirectory = Get-LocalLaunchRuntime $selection.bundle
    $executable = Join-Path $launchDirectory $executableName
    Sync-Profile $selection.bundle.directory $profileDirectory
    $arguments = @('--user', $profileDirectory, '--output', $report) + $GameArguments
    if ($Valley -and ($Agent -or $GameArguments.Count)) {
        $arguments = @('--valley-tool', '--assets', (Join-Path $launchDirectory 'assets'),
            '--output', $report) + $GameArguments
        if ($Agent -and !($GameArguments | Where-Object { $_ -in @('--capture','--simulate','--atlas','--profile-seconds') })) {
            $arguments += '--capture'
        }
    } elseif ($Valley) {
        $arguments += @('--session','valley:rimegate')
    } elseif ($Agent) {
        if ('--hidden' -notin $arguments) { $arguments += '--hidden' }
        if (!($GameArguments | Where-Object {
            $_ -in @('--frames','--profile-seconds','--diagnostic','--title-capture','--valley-atlas','--ai-test-seconds') -or
            $_ -like '*-diagnostic'
        })) {
            $arguments += @('--frames','120')
        }
    }
    Write-CurvedJson (Join-Path $report 'launch.json') ([ordered]@{prepared_only=[bool]$PrepareOnly; executable=$executable; arguments=$arguments;
        user_directory=$profileDirectory; build_id=$selection.bundle.id; executable_sha256=$selection.bundle.manifest.executable_sha256;
        frozen_bundle_directory=$selection.bundle.directory; native_runtime_directory=$launchDirectory})
    Write-Host "[Playtest] Version: $($selection.bundle.id)"
    if ($profileDirectory) { Write-Host "[Playtest] Settings/mod copy: $profileDirectory" }
    Write-Host "[Playtest] Report: $report"
    if (!$PrepareOnly) {
        $argumentText = ($arguments | ForEach-Object { ConvertTo-CurvedNativeArgument $_ }) -join ' '
        $oldPath = $env:PATH
        $oldAudioDriver = $env:SDL_AUDIO_DRIVER
        $oldChatModel = $env:CURVED_TEAM_CHAT_MODEL
        $game = $null
        try {
            # Prove the bundle supplies its own non-system runtime DLLs.
            $env:PATH = "$env:SystemRoot\System32;$env:SystemRoot"
            if ($Agent) { $env:SDL_AUDIO_DRIVER = 'dummy' }
            $chatModel = Join-Path $source 'out/team-chat/game-model/model.json'
            if (!$Agent -and !$oldChatModel -and (Test-Path -LiteralPath $chatModel -PathType Leaf)) {
                $env:CURVED_TEAM_CHAT_MODEL = $chatModel
            }
            $windowStyle = if ($Agent) { 'Hidden' } else { 'Normal' }
            $game = Start-Process -FilePath $executable -ArgumentList $argumentText -WorkingDirectory $launchDirectory -WindowStyle $windowStyle -PassThru `
                -RedirectStandardOutput (Join-Path $report 'stdout.log') -RedirectStandardError (Join-Path $report 'stderr.log')
            $null = $game.Handle
        } finally {
            $env:PATH = $oldPath
            $env:CURVED_TEAM_CHAT_MODEL = $oldChatModel
            if ($Agent) { $env:SDL_AUDIO_DRIVER = $oldAudioDriver }
        }
        try {
            Write-Host '[Playtest] The game is running; this launcher waits for it to close.'
            $game.WaitForExit()
            $game.Refresh()
            Write-CurvedJson (Join-Path $report 'exit.json') ([ordered]@{exit_code=$game.ExitCode; exited_utc=[DateTime]::UtcNow.ToString('o')})
            if ($game.ExitCode -ne 0) { throw "Game exited with code $($game.ExitCode); see $report/stderr.log" }
        } finally { if ($game) { $game.Dispose() } }
    } else { Write-Host '[Playtest] Prepared only; no game started.' }
} finally { $runLock.Dispose() }
