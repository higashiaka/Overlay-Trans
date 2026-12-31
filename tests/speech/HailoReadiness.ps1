# Read-only check. Even successful discovery does not prove Whisper graph compatibility.
[CmdletBinding()]
param([string] $ModelDirectory = (Join-Path $PSScriptRoot '..\..\core\models'))
$ErrorActionPreference = 'Stop'
$devices = @(Get-CimInstance Win32_PnPEntity -Filter "Name LIKE '%Hailo%'" |
    Where-Object { $_.ConfigManagerErrorCode -eq 0 })
$cli = Get-Command hailortcli.exe -CommandType Application -ErrorAction SilentlyContinue
$models = @()
if (Test-Path -LiteralPath $ModelDirectory) {
    $models = @(Get-ChildItem -LiteralPath $ModelDirectory -Filter '*.hef' -File -Recurse)
}
[pscustomobject]@{
    HealthyDevices = $devices.Count
    HailoRTCLI = [bool]$cli
    HefFiles = $models.Count
    Backend = 'CPU/Vulkan'
}
if ($cli -and $devices.Count) {
    & $cli.Source scan
    if ($LASTEXITCODE -ne 0) { throw 'HailoRT device scan failed' }
}
if (!$cli -or !$devices.Count -or !$models.Count) {
    Write-Warning 'HailoRT CLI, a healthy device and matching Whisper HEF files are required for evaluation.'
}
