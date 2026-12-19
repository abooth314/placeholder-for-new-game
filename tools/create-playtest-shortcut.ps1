<# Create a desktop entry for the private-source playtest workflow. #>
[CmdletBinding()]
param([switch]$Valley)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$target = Join-Path $root $(if ($Valley) { 'Playtest_Valley.bat' } else { 'Playtest_Prototype.bat' })
$icon = Join-Path $root $(if ($Valley) { 'branding/rimegate-valley.ico' } else { 'branding/curved-world-prototype.ico' })
$name = if ($Valley) { 'Rimegate Valley Playtest' } else { 'Curved World Playtest' }
$desktop = [Environment]::GetFolderPath('DesktopDirectory')
if (!$desktop -or !(Test-Path -LiteralPath $desktop -PathType Container)) {
    throw 'Could not find the current Windows user desktop.'
}
if (!(Test-Path -LiteralPath $target -PathType Leaf)) { throw "Missing playtest launcher: $target" }
if (!(Test-Path -LiteralPath $icon -PathType Leaf)) { & (Join-Path $PSScriptRoot 'generate-icon.ps1') -Valley:$Valley }

$path = Join-Path $desktop ($name + '.lnk')
if (Test-Path -LiteralPath $path) {
    throw "A shortcut already exists at $path. Preserve it or move it before creating another."
}
$shell = New-Object -ComObject WScript.Shell
$shortcut = $shell.CreateShortcut($path)
$shortcut.TargetPath = $target
$shortcut.WorkingDirectory = $root
$shortcut.IconLocation = "$icon,0"
$shortcut.Description = if ($Valley) { 'Build the prototype and open Rimegate Valley' }
                        else { 'Build and launch the curved-world prototype playtest' }
$shortcut.Save()
Write-Output "Desktop shortcut: $path"
