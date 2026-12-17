# Build the portable bundle using Qt's official MinGW 13.1 + Qt 6.8.3 kits.
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string] $BuildDir,
    [Parameter(Mandatory)][string] $Destination,
    [string] $QtRoot = $env:QT_ROOT_DIR,
    [string] $CompilerRoot,
    [string] $QtSourceArchive
)
$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

$root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$build = (Resolve-Path -LiteralPath $BuildDir).Path
if (-not $QtRoot) { $QtRoot = Split-Path (Split-Path (Get-Command windeployqt.exe).Source) }
if (-not $CompilerRoot) { $CompilerRoot = Split-Path (Split-Path (Get-Command g++.exe).Source) }
$qt = (Resolve-Path -LiteralPath $QtRoot).Path
$compiler = (Resolve-Path -LiteralPath $CompilerRoot).Path
if ((& "$qt\bin\qtpaths.exe" --query QT_VERSION) -ne '6.8.3') { throw 'Use the Qt 6.8.3 MinGW kit.' }
if ((& "$compiler\bin\g++.exe" -dumpfullversion) -ne '13.1.0') { throw 'Use the MinGW 13.1.0 kit supplied by Qt.' }
if (-not (Test-Path -LiteralPath "$build\TimeTrace.exe" -PathType Leaf)) { throw 'Build TimeTrace in Release mode first.' }

# Offer the matching Qt source alongside the executable archive, with its own hash.
$sourceName = 'qtbase-everywhere-src-6.8.3.tar.xz'
$digest = '56001b905601bb9023d399f3ba780d7fa940f3e4861e496a7c490331f49e0b80'
if (-not $QtSourceArchive) { $QtSourceArchive = Join-Path $build $sourceName }
if (-not (Test-Path -LiteralPath $QtSourceArchive -PathType Leaf)) {
    & curl.exe -fLsS --retry 2 --connect-timeout 15 --max-time 150 -o $QtSourceArchive "https://download.qt.io/archive/qt/6.8/6.8.3/submodules/$sourceName"
    if ($LASTEXITCODE) { throw 'Cannot download Qt Base source.' }
}
if ((Get-FileHash -LiteralPath $QtSourceArchive -Algorithm SHA256).Hash -ne $digest) { throw 'Wrong Qt Base source digest.' }
if (Test-Path -LiteralPath $Destination) { throw 'Choose a new directory for the portable package.' }
$out = (New-Item -ItemType Directory -Path $Destination).FullName
$licenses = (New-Item -ItemType Directory -Path (Join-Path $out 'licenses')).FullName
$platforms = (New-Item -ItemType Directory -Path (Join-Path $out 'platforms')).FullName
Copy-Item -LiteralPath "$build\TimeTrace.exe", "$root\LICENSE", "$root\PRIVACY.md",
    "$root\docs\07_DESKTOP.md", "$root\protocol\examples\demo.jsonl",
    "$PSScriptRoot\THIRD_PARTY.md", "$PSScriptRoot\Start-Demo.cmd" -Destination $out
Copy-Item -LiteralPath "$PSScriptRoot\licenses\GPL-3.0-only.txt", "$PSScriptRoot\licenses\LGPL-3.0-only.txt",
    "$build\LICENSE.nlohmann-json.txt", "$qt\sbom\qtbase-6.8.3.spdx" -Destination $licenses
Copy-Item -LiteralPath "$compiler\licenses\gcc\COPYING.RUNTIME" -Destination "$licenses\GCC-Runtime-Library-Exception.txt"
Copy-Item -LiteralPath "$compiler\licenses\mingw-w64\COPYING.MinGW-w64-runtime.txt" -Destination $licenses
Copy-Item -LiteralPath "$compiler\licenses\winpthreads\COPYING" -Destination "$licenses\winpthreads.txt"

$originalPath = $env:PATH
try {
    $env:PATH = "$compiler\bin;$qt\bin;$originalPath"
    & "$qt\bin\windeployqt.exe" --release --compiler-runtime --no-network --no-plugins --no-translations --no-opengl-sw --no-system-d3d-compiler --no-system-dxc-compiler "$out\TimeTrace.exe"
    if ($LASTEXITCODE) { throw 'Qt deployment failed.' }
} finally {
    $env:PATH = $originalPath
}
Copy-Item -LiteralPath "$qt\plugins\platforms\qwindows.dll" -Destination $platforms
Set-Content -LiteralPath "$out\qt.conf" -Encoding ascii -Value @('[Paths]', 'Prefix=.', 'Plugins=.')
foreach ($dll in 'Qt6Core.dll','Qt6Gui.dll','Qt6Widgets.dll','libgcc_s_seh-1.dll','libstdc++-6.dll','libwinpthread-1.dll') {
    if (-not (Test-Path -LiteralPath "$out\$dll" -PathType Leaf)) { throw "Missing $dll" }
}

# Keep SDK and system-wide plugin paths out of the launch test. --smoke-test
# renders the actual Windows backend in a hidden window and uses a temporary DB.
& "$PSScriptRoot\test-package.ps1" -Directory $out
$files = Get-ChildItem -LiteralPath $out -Recurse -File | Sort-Object FullName
$hashes = foreach ($file in $files) {
    $relative = $file.FullName.Substring($out.Length + 1).Replace('\','/')
    '{0}  {1}' -f (Get-FileHash -LiteralPath $file.FullName -Algorithm SHA256).Hash.ToLowerInvariant(), $relative
}
Set-Content -LiteralPath "$out\SHA256SUMS" -Encoding ascii -Value $hashes
Write-Host "Portable app verified in $out"
Write-Host "Distribute matching Qt Base source alongside it: $QtSourceArchive"
