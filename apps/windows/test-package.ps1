[CmdletBinding()]
param([Parameter(Mandatory)][string] $Directory)
$ErrorActionPreference = 'Stop'
$dir = (Resolve-Path -LiteralPath $Directory).Path
$exe = Join-Path $dir 'TimeTrace.exe'
if (-not (Test-Path -LiteralPath $exe -PathType Leaf)) { throw 'Missing TimeTrace.exe' }
if (Test-Path -LiteralPath "$dir\Qt6Network.dll") { throw 'Unexpected network module' }
if (Get-ChildItem -LiteralPath $dir -Recurse -File | Where-Object {
    $_.Name -like '*.sqlite*' -or $_.Name -eq 'device_id.txt' -or
    ($_.Extension -eq '.jsonl' -and $_.Name -ne 'demo.jsonl')
}) { throw 'Private database or log in the portable package' }
$restore = @{}
$variables = 'PATH','QT_PLUGIN_PATH','QT_QPA_PLATFORM_PLUGIN_PATH','QT_QPA_PLATFORM','QTDIR','QT_ROOT_DIR','QT_QPA_FONTDIR'
try {
    foreach ($name in $variables) {
        $restore[$name] = [Environment]::GetEnvironmentVariable($name, 'Process')
        [Environment]::SetEnvironmentVariable($name, $null, 'Process')
    }
    $env:PATH = "$env:SystemRoot\System32;$env:SystemRoot"
    $process = Start-Process -FilePath $exe -WorkingDirectory $dir -ArgumentList '--smoke-test' -PassThru -WindowStyle Hidden
    if (-not $process.WaitForExit(30000)) {
        $process.Kill()
        throw 'Packaged application did not finish its self-check in 30 seconds'
    }
    if ($process.ExitCode -ne 0) { throw "Packaged application returned $($process.ExitCode)" }
    Write-Host 'Windows plugin, five pages and temporary SQLite startup passed with a system-only PATH.'
} finally {
    foreach ($name in $restore.Keys) { [Environment]::SetEnvironmentVariable($name, $restore[$name], 'Process') }
}
