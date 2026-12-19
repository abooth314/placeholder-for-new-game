# Shared Windows PowerShell 5.1-compatible build/playtest plumbing.
# Adapted to this prototype from the read-only Mandelrift V2 workflow.
# A cmd launcher can inherit PowerShell 7's module search path. Select this
# host's own built-ins explicitly, as V2 does, before resolving their commands.
Import-Module ([IO.Path]::Combine($PSHOME, 'Modules/Microsoft.PowerShell.Management/Microsoft.PowerShell.Management.psd1')) -ErrorAction Stop
Import-Module ([IO.Path]::Combine($PSHOME, 'Modules/Microsoft.PowerShell.Utility/Microsoft.PowerShell.Utility.psd1')) -ErrorAction Stop
Set-StrictMode -Version Latest
$outputStorageScript = Join-Path $PSScriptRoot 'output-storage.ps1'
if (Test-Path -LiteralPath $outputStorageScript -PathType Leaf) { . $outputStorageScript }

function Write-CurvedJson([string]$Path, $Value) {
    [IO.Directory]::CreateDirectory((Split-Path -Parent $Path)) | Out-Null
    [IO.File]::WriteAllText($Path, ($Value | ConvertTo-Json -Depth 16) + [Environment]::NewLine, [Text.UTF8Encoding]::new($false))
}

function Read-CurvedJson([string]$Path) {
    return Get-Content -LiteralPath $Path -Raw | ConvertFrom-Json
}

function Get-CurvedHash([string]$Path) {
    return (Get-FileHash -LiteralPath $Path -Algorithm SHA256 -ErrorAction Stop).Hash.ToLowerInvariant()
}

function Get-CurvedManifestHash($Entries) {
    $lines = @($Entries | ForEach-Object { "{0}`t{1}`t{2}" -f $_.path, $_.length, $_.sha256 })
    $bytes = [Text.Encoding]::UTF8.GetBytes(($lines -join "`n") + "`n")
    $hasher = [Security.Cryptography.SHA256]::Create()
    try { return ([BitConverter]::ToString($hasher.ComputeHash($bytes))).Replace('-', '').ToLowerInvariant() }
    finally { $hasher.Dispose() }
}

function Assert-CurvedPathEntry([string]$Path, [IO.FileAttributes]$Attributes, [switch]$AllowManagedOutputAlias) {
    if (!($Attributes -band [IO.FileAttributes]::ReparsePoint)) { return }
    if ($AllowManagedOutputAlias -and
        (Get-Command Test-ProjectOutputStorageAlias -CommandType Function -ErrorAction SilentlyContinue) -and
        (Test-ProjectOutputStorageAlias -Path $Path)) { return }
    if (!('Curved.Build.ReparsePoints' -as [type])) {
        Add-Type -TypeDefinition @'
using System;
using System.ComponentModel;
using System.Runtime.InteropServices;

namespace Curved.Build
{
    public static class ReparsePoints
    {
        [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Unicode)]
        private struct FindData
        {
            public uint Attributes;
            public System.Runtime.InteropServices.ComTypes.FILETIME Created, Accessed, Written;
            public uint SizeHigh, SizeLow, ReparseTag, Reserved;
            [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 260)] public string Name;
            [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 14)] public string ShortName;
        }

        [DllImport("kernel32.dll", CharSet = CharSet.Unicode, SetLastError = true)]
        private static extern IntPtr FindFirstFile(string path, out FindData data);

        [DllImport("kernel32.dll")]
        private static extern bool FindClose(IntPtr handle);

        public static bool IsCloudPlaceholder(uint tag)
        {
            // CLOUD and CLOUD_1 through CLOUD_F, plus the older OneDrive tags.
            return (tag & ~0x0000f000u) == 0x9000001au || tag == 0x80000021u || tag == 0x80000015u;
        }

        public static bool IsRedirected(string path)
        {
            if (!path.StartsWith(@"\\?\", StringComparison.Ordinal))
                path = path.StartsWith(@"\\", StringComparison.Ordinal) ? @"\\?\UNC\" + path.Substring(2) : @"\\?\" + path;
            FindData data;
            IntPtr handle = FindFirstFile(path, out data);
            if (handle == new IntPtr(-1))
                throw new Win32Exception(Marshal.GetLastWin32Error(), "Could not inspect reparse point " + path);
            FindClose(handle);
            return (data.Attributes & 0x400u) != 0 && !IsCloudPlaceholder(data.ReparseTag);
        }
    }
}
'@
    }
    if ([Curved.Build.ReparsePoints]::IsRedirected($Path)) { throw "Cannot snapshot a linked path: $Path" }
}

function Join-CurvedOwnedPath([string]$Root, [string]$Relative, [switch]$RejectManagedOutputAliases) {
    $boundary = [IO.Path]::GetFullPath($Root).TrimEnd('\', '/')
    $path = [IO.Path]::GetFullPath([IO.Path]::Combine($boundary, $Relative))
    if (!$path.StartsWith($boundary + [IO.Path]::DirectorySeparatorChar, [StringComparison]::OrdinalIgnoreCase)) { throw "Path escapes its owner: $path" }
    $ancestor = $boundary
    try { Assert-CurvedPathEntry $ancestor ([IO.File]::GetAttributes($ancestor)) -AllowManagedOutputAlias:(!$RejectManagedOutputAliases) }
    catch [IO.FileNotFoundException], [IO.DirectoryNotFoundException] { return $path }
    foreach ($component in $path.Substring($boundary.Length + 1).Split([IO.Path]::DirectorySeparatorChar)) {
        $ancestor = [IO.Path]::Combine($ancestor, $component)
        try { Assert-CurvedPathEntry $ancestor ([IO.File]::GetAttributes($ancestor)) -AllowManagedOutputAlias:(!$RejectManagedOutputAliases) }
        catch [IO.FileNotFoundException], [IO.DirectoryNotFoundException] { break }
    }
    return $path
}

function Get-CurvedTreePaths([string]$Root, [string]$Relative, [switch]$AllowMissing) {
    $start = Join-CurvedOwnedPath $Root $Relative -RejectManagedOutputAliases
    if (![IO.Directory]::Exists($start)) {
        if ($AllowMissing) { return }
        throw "Required source directory is missing: $start"
    }
    $prefix = [IO.Path]::GetFullPath($Root).TrimEnd('\', '/') + [IO.Path]::DirectorySeparatorChar
    $pending = [Collections.Generic.Stack[string]]::new()
    $pending.Push($start)
    while ($pending.Count) {
        $directory = [IO.DirectoryInfo]::new($pending.Pop())
        foreach ($item in $directory.EnumerateFileSystemInfos()) {
            Assert-CurvedPathEntry $item.FullName $item.Attributes
            if ($item -is [IO.DirectoryInfo]) {
                if ($item.Name -ne '__pycache__') { $pending.Push($item.FullName) }
            } elseif ($item.Extension -notin @('.pyc', '.pyo')) { $item.FullName.Substring($prefix.Length).Replace('\', '/') }
        }
    }
}

function Get-CurvedFileManifest([string]$Root, [string[]]$Paths, [switch]$IncludeWriteTimes) {
    $ordered = [string[]]@($Paths)
    [Array]::Sort($ordered, [StringComparer]::Ordinal)
    $seen = [Collections.Generic.HashSet[string]]::new([StringComparer]::OrdinalIgnoreCase)
    $hasher = [Security.Cryptography.SHA256]::Create()
    try {
        foreach ($relative in $ordered) {
            $name = $relative.Replace('\', '/')
            if (!$seen.Add($name)) { throw "Duplicate manifest path: $relative" }
            $path = Join-CurvedOwnedPath $Root $name
            try {
                $stream = [IO.File]::OpenRead($path)
                try {
                    $hash = ([BitConverter]::ToString($hasher.ComputeHash($stream))).Replace('-', '').ToLowerInvariant()
                    $entry = [ordered]@{path=$name; length=$stream.Length; sha256=$hash}
                    if ($IncludeWriteTimes) { $entry.writeTimeUtcTicks = [IO.File]::GetLastWriteTimeUtc($path).Ticks }
                } finally { $stream.Dispose() }
            } catch {
                $attributes = [IO.FileInfo]::new($path).Attributes
                if ([int]$attributes -ne -1 -and ($attributes -band [IO.FileAttributes]::ReparsePoint)) {
                    throw [IO.IOException]::new("Could not read synced file '$path'. In OneDrive, select 'Always keep on this device' for the project, wait for sync, and retry.", $_.Exception)
                }
                throw
            }
            [pscustomobject]$entry
        }
    } finally { $hasher.Dispose() }
}

function Get-CurvedSourceManifest([string]$Root, [switch]$AllowMissing, [switch]$IncludeWriteTimes) {
    $paths = @()
    foreach ($name in @('CMakeLists.txt', 'README.md', 'THIRD_PARTY_NOTICES.md', 'user/enabled-mods.json')) {
        if (!$AllowMissing -or (Test-Path -LiteralPath (Join-CurvedOwnedPath $Root $name) -PathType Leaf)) { $paths += $name }
    }
    foreach ($name in @('AGENTS.md', '.clang-format', '.editorconfig', '.gitattributes', '.gitignore', 'Launch_Prototype.bat',
                        'Playtest_Prototype.bat', 'Playtest_Valley.bat', 'branding/curved-world-prototype.ico',
                        'branding/rimegate-valley.ico')) {
        if (Test-Path -LiteralPath (Join-CurvedOwnedPath $Root $name) -PathType Leaf) { $paths += $name }
    }
    foreach ($directory in @('src', 'tests', 'cmake', 'assets', 'notices', 'docs', 'tools', 'user/mods')) { $paths += @(Get-CurvedTreePaths $Root $directory -AllowMissing:$AllowMissing) }
    # CMake declares interface tests from the workshop even when the playtest
    # builds only the game. Its test sources and package fixtures must therefore
    # accompany the rest of the private source copy when they exist.
    foreach ($directory in @('experiments/interface-workshop/src', 'experiments/interface-workshop/fixtures', 'experiments/interface-workshop/packages')) {
        $paths += @(Get-CurvedTreePaths $Root $directory -AllowMissing)
    }
    Get-CurvedFileManifest $Root $paths -IncludeWriteTimes:$IncludeWriteTimes
}

function Test-CurvedContentPath([string]$Path) {
    return $Path.Replace('\', '/') -match '^(assets/|src/modes/[^/]+/content/|user/mods/|user/enabled-mods\.json$)'
}

function Sync-CurvedSource([string]$Source, [string]$Destination, $Expected, $CompiledInputs) {
    foreach ($directory in @('src', 'tests', 'cmake', 'assets', 'notices', 'docs', 'tools', 'user/mods')) {
        if (Test-Path -LiteralPath (Join-CurvedOwnedPath $Source $directory) -PathType Container) {
            [IO.Directory]::CreateDirectory((Join-CurvedOwnedPath $Destination $directory)) | Out-Null
        }
    }
    $old = @{}
    foreach ($entry in @(Get-CurvedSourceManifest $Destination -AllowMissing -IncludeWriteTimes)) { $old[$entry.path] = $entry }
    $compiled = @{}
    foreach ($entry in @($CompiledInputs)) { $compiled[$entry.path] = $entry }
    $wanted = @{}
    foreach ($entry in $Expected) { $wanted[$entry.path] = $true }
    $removed = 0
    $removedContent = 0
    foreach ($entry in @($old.Values)) {
        if (!$wanted.ContainsKey($entry.path)) {
            $retired = Join-CurvedOwnedPath $Destination $entry.path
            # Delete only a resolved file in the owned private source tree.
            Remove-Item -LiteralPath $retired -Force
            $removed++
            if (Test-CurvedContentPath $entry.path) { $removedContent++ }
        }
    }
    $copied = 0
    $copiedContent = 0
    foreach ($entry in $Expected) {
        $to = Join-CurvedOwnedPath $Destination $entry.path
        $previous = $old[$entry.path]
        if ($previous -and $previous.length -eq $entry.length -and $previous.sha256 -ceq $entry.sha256) {
            $prior = $compiled[$entry.path]
            if ($prior) {
                if ($prior.sha256 -cne $entry.sha256) {
                    [IO.File]::SetLastWriteTimeUtc($to, [DateTime]::UtcNow)
                } elseif ($prior.writeTimeUtcTicks -gt 0 -and $previous.writeTimeUtcTicks -ne $prior.writeTimeUtcTicks) {
                    [IO.File]::SetLastWriteTimeUtc($to, [DateTime]::new([long]$prior.writeTimeUtcTicks, [DateTimeKind]::Utc))
                }
            }
            continue
        }
        $from = Join-CurvedOwnedPath $Source $entry.path
        [IO.Directory]::CreateDirectory((Split-Path -Parent $to)) | Out-Null
        if (Test-Path -LiteralPath $to -PathType Leaf) { [IO.File]::SetAttributes($to, [IO.FileAttributes]::Normal) }
        [IO.File]::Copy($from, $to, $true)
        [IO.File]::SetAttributes($to, [IO.FileAttributes]::Normal)
        # Changed bytes must reach Ninja even after a backdated edit or a
        # failed build followed by a revert. Unchanged bytes keep their times.
        [IO.File]::SetLastWriteTimeUtc($to, [DateTime]::UtcNow)
        $copied++
        if (Test-CurvedContentPath $entry.path) { $copiedContent++ }
    }
    return [pscustomobject]@{copied=$copied; removed=$removed; copied_content=$copiedContent; removed_content=$removedContent}
}

function Get-CurvedBuildWork([string]$LogPath = '') {
    # Count actual CMake/Ninja status records, never source-manifest size or
    # Ninja's total (which also includes linking, resources and custom steps).
    $inputs = [Collections.Generic.List[object]]::new()
    $links = 0
    $resources = 0
    $other = 0
    if ($LogPath -and [IO.File]::Exists($LogPath)) {
        foreach ($line in [IO.File]::ReadLines($LogPath)) {
            if ($line -notmatch '^\[Ninja [0-9]+/[0-9]+ steps\] (.*)$') { continue }
            $description = $matches[1]
            if ($description -match '^Building (C|CXX|ASM(?:_[A-Za-z0-9_]+)?) object (.+)$') {
                $inputs.Add([pscustomobject]@{language=$matches[1]; object=$matches[2].Replace('\','/')})
            } elseif ($description -match '^Building RC object ') { $resources++ }
            elseif ($description -match '^Linking ') { $links++ }
            else { $other++ }
        }
    }
    return [pscustomobject]@{ninja_invoked=[bool]$LogPath; compile_count=$inputs.Count; compiler_inputs=@($inputs.ToArray());
        link_count=$links; resource_count=$resources; other_step_count=$other; total_steps=($inputs.Count + $links + $resources + $other)}
}

function Enter-CurvedLock([string]$Path) {
    [IO.Directory]::CreateDirectory((Split-Path -Parent $Path)) | Out-Null
    try { return [IO.File]::Open($Path, [IO.FileMode]::OpenOrCreate, [IO.FileAccess]::ReadWrite, [IO.FileShare]::None) }
    catch [IO.IOException] { throw "Another writer owns $Path. Wait for that build or playtest preparation to finish." }
}

function Copy-CurvedRuntimeFile([string]$Source, [string]$Destination) {
    if ((Test-Path -LiteralPath $Destination -PathType Leaf) -and (Get-CurvedHash $Source) -ceq (Get-CurvedHash $Destination)) { return }
    [IO.Directory]::CreateDirectory((Split-Path -Parent $Destination)) | Out-Null
    if (Test-Path -LiteralPath $Destination -PathType Leaf) { [IO.File]::SetAttributes($Destination, [IO.FileAttributes]::Normal) }
    Copy-Item -LiteralPath $Source -Destination $Destination -Force
}

function Get-CurvedTools([string]$ToolchainDirectory, [string]$SetupScript) {
    $directory = [IO.Path]::GetFullPath($ToolchainDirectory)
    $bin = Join-Path $directory 'llvm-mingw-20260616-ucrt-x86_64/bin'
    $tools = [ordered]@{directory=$directory; bin=$bin;
        cc=(Join-Path $bin 'x86_64-w64-mingw32-clang.exe'); cxx=(Join-Path $bin 'x86_64-w64-mingw32-clang++.exe');
        cmake=(Join-Path $directory 'cmake-4.1.0-windows-x86_64/bin/cmake.exe'); ninja=(Join-Path $directory 'ninja-1.13.1/ninja.exe')}
    if (@('cc', 'cxx', 'cmake', 'ninja') | Where-Object { !(Test-Path -LiteralPath $tools[$_] -PathType Leaf) }) {
        & $SetupScript -DestinationDirectory $directory
        if (!$?) { throw 'Free toolchain setup failed' }
    }
    return [pscustomobject]$tools
}

function Get-CurvedToolchainFingerprint($Tools, [string]$SetupScript) {
    $paths = @($Tools.cc, $Tools.cxx, $Tools.cmake, $Tools.ninja, $SetupScript)
    foreach ($name in @('clang-22.exe', 'libclang-cpp.dll', 'libc++.dll', 'libunwind.dll')) { $paths += Join-Path $Tools.bin $name }
    $entries = foreach ($path in $paths) {
        [pscustomobject]@{path=[IO.Path]::GetFullPath($path).Replace('\', '/'); length=(Get-Item -LiteralPath $path).Length; sha256=(Get-CurvedHash $path)}
    }
    return Get-CurvedManifestHash $entries
}

function ConvertTo-CurvedNativeArgument([string]$Value) {
    if ($Value -ne '' -and $Value -notmatch '[\s"]') { return $Value }
    $quoted = [regex]::Replace($Value, '(\\*)"', '$1$1\"')
    $quoted = [regex]::Replace($quoted, '(\\+)$', '$1$1')
    return '"' + $quoted + '"'
}

function Invoke-CurvedNative([string]$Executable, [string[]]$Arguments, [string]$Directory, [string]$LogPrefix) {
    # Read both streams concurrently. Windows PowerShell 5.1 otherwise promotes
    # redirected native stderr (even a CMake warning) to a terminating error.
    [IO.Directory]::CreateDirectory((Split-Path -Parent $LogPrefix)) | Out-Null
    $start = [Diagnostics.ProcessStartInfo]::new()
    $start.FileName = $Executable
    $start.Arguments = ($Arguments | ForEach-Object { ConvertTo-CurvedNativeArgument $_ }) -join ' '
    $start.WorkingDirectory = $Directory
    $start.UseShellExecute = $false
    $start.CreateNoWindow = $true
    $start.RedirectStandardOutput = $true
    $start.RedirectStandardError = $true
    $process = [Diagnostics.Process]::new()
    $process.StartInfo = $start
    $outLog = [IO.StreamWriter]::new($LogPrefix + '.stdout.log', $false, [Text.UTF8Encoding]::new($false))
    $errLog = [IO.StreamWriter]::new($LogPrefix + '.stderr.log', $false, [Text.UTF8Encoding]::new($false))
    try {
        $null = $process.Start()
        $outTask = $process.StandardOutput.ReadLineAsync()
        $errTask = $process.StandardError.ReadLineAsync()
        while ($null -ne $outTask -or $null -ne $errTask) {
            $read = $false
            if ($null -ne $outTask -and $outTask.IsCompleted) {
                $line = $outTask.GetAwaiter().GetResult()
                if ($null -eq $line) { $outTask = $null }
                else { $outLog.WriteLine($line); $outLog.Flush(); Write-Host $line; $outTask = $process.StandardOutput.ReadLineAsync() }
                $read = $true
            }
            if ($null -ne $errTask -and $errTask.IsCompleted) {
                $line = $errTask.GetAwaiter().GetResult()
                if ($null -eq $line) { $errTask = $null }
                else { $errLog.WriteLine($line); $errLog.Flush(); Write-Host $line; $errTask = $process.StandardError.ReadLineAsync() }
                $read = $true
            }
            if (!$read) { Start-Sleep -Milliseconds 15 }
        }
        $process.WaitForExit()
        return $process.ExitCode
    } finally { $outLog.Dispose(); $errLog.Dispose(); $process.Dispose() }
}
