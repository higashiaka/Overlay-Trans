param(
    [ValidateSet("live","login","logout")][string]$ChatGPT = "live",
    [switch]$ReviewWithChat,
    [switch]$Configure,
    [string]$ModelDirectory = "$PSScriptRoot\models",
    [string]$Executable = "$PSScriptRoot\overlaytrans.exe"
)
$ErrorActionPreference = 'Stop'
$plan = Join-Path $PSScriptRoot 'chatgpt\Plan.mjs'
$launcher = Join-Path $PSScriptRoot 'config\LiveProfile.mjs'
if (!(Test-Path -LiteralPath $plan)) { $plan = Join-Path $PSScriptRoot '..\translation\chatgpt\Plan.mjs' }
if (!(Test-Path -LiteralPath $launcher)) { $launcher = Join-Path $PSScriptRoot '..\config\LiveProfile.mjs' }
if ($ChatGPT -ne 'live') {
    & node.exe $plan $ChatGPT
    exit $LASTEXITCODE
}
if (!$PSBoundParameters.ContainsKey('ModelDirectory') -and !(Test-Path -LiteralPath $ModelDirectory)) {
    $ModelDirectory = Join-Path $PSScriptRoot '..\..\core\models'
}
$mode = 'resume'
$extra = @()
if ($Configure -or $ReviewWithChat) {
    $models = @(Get-ChildItem -LiteralPath $ModelDirectory -File -Filter 'ggml-*.bin' |
        Where-Object { $_.Name -notmatch 'silero|vad' } | Sort-Object Name)
    if (!$models.Count) { throw 'Put Whisper models in the models directory.' }
    for ($i = 0; $i -lt $models.Count; $i++) { Write-Host "[$i] $($models[$i].Name)" }
    if ($ReviewWithChat) {
        $mode = 'review'
        $selected = $models | Where-Object Name -eq 'ggml-large-v3-turbo-q5_0.bin'
        if (!$selected) { throw 'ggml-large-v3-turbo-q5_0.bin is missing from the models directory.' }
        $extra = @($selected.FullName,'60')
    } else {
        $index = Read-Host 'Whisper model number'
        if ($index -notmatch '^\d+$' -or [int]$index -ge $models.Count) { throw 'Invalid model number' }
        $mode = if ((Read-Host '5 Continue with ChatGPT, Enter for extension API settings only') -eq '5') { 'chat' } else { 'api' }
        $path = Read-Host 'Glossary JSON path (optional)'
        $seconds = Read-Host 'History in seconds (0 to 600, default 60)'
        if (!$seconds) { $seconds = '60' }
        if ($seconds -notmatch '^\d{1,3}$' -or [int]$seconds -gt 600) { throw 'Invalid history duration' }
        $extra = @($models[[int]$index].FullName,$seconds)
        if ($path) { $extra += (Get-Item -LiteralPath $path.Trim('"')).FullName }
    }
}
Write-Host 'Manage API keys in the paired extension. Use -Configure to change startup settings.'
& node.exe $launcher (Get-Item -LiteralPath $Executable).FullName $plan $ModelDirectory $mode @extra
exit $LASTEXITCODE
