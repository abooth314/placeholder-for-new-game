<#
    Render the editable geometric recipe into the Windows shortcut icon.
    Uses the Windows PowerShell / .NET drawing libraries; no image generator,
    external renderer or Python installation is needed.
#>
[CmdletBinding()]
param([switch]$Valley)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$name = if ($Valley) { 'rimegate-valley' } else { 'curved-world-prototype' }
$sources = @('VectorIcon.cs','PrototypeIcon.cs','ValleyIcon.cs' | ForEach-Object { Join-Path $PSScriptRoot ('icon/' + $_) })
$icon = Join-Path $root ("branding/$name.ico")
$preview = Join-Path $root ("out/branding/$name.png")

New-Item -ItemType Directory -Force -Path (Split-Path -Parent $icon), (Split-Path -Parent $preview) | Out-Null
Add-Type -Path $sources -ReferencedAssemblies System.Drawing
if ($Valley) { [ValleyIcon]::Generate($icon, $preview) }
else { [PrototypeIcon]::Generate($icon, $preview) }
Write-Output "Icon: $icon"
Write-Output "Preview: $preview"
