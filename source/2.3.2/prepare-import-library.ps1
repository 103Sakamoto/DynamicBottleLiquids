param([Parameter(Mandatory)][string]$Archive)

$ErrorActionPreference = 'Stop'
$sdkSource = Join-Path $PSScriptRoot '../../external/fusion-framework-fo4'
$sdkCommit = 'fe216f4d0f74351aef29d99f1d30dc372e4063ac'
$installedCommit = git -C $sdkSource rev-parse HEAD
if ($LASTEXITCODE -ne 0 -or $installedCommit -ne $sdkCommit) {
    throw "Use the Fusion Framework SDK at $sdkCommit in $sdkSource."
}

$sdkDirectory = New-Item -ItemType Directory -Path (Join-Path $PSScriptRoot 'build/sdk') -Force
$dll = Join-Path $sdkDirectory.FullName 'FusionFramework.dll'
$definition = Join-Path $sdkDirectory.FullName 'FusionFramework.def'
$library = Join-Path $sdkDirectory.FullName 'FusionFramework.lib'
$dllHash = 'D2B00D2CA9039BF0F9B9467EE1DCDB9F020F5B742AC7ED762F1573838DBD962B'

Add-Type -AssemblyName System.IO.Compression.FileSystem
$zip = [IO.Compression.ZipFile]::OpenRead((Resolve-Path -LiteralPath $Archive).Path)
try {
    $entry = $zip.GetEntry('F4SE/Plugins/FusionFramework.dll')
    if (!$entry) { throw 'FusionFramework.dll is missing from the archive.' }
    [IO.Compression.ZipFileExtensions]::ExtractToFile($entry, $dll, $true)
} finally {
    $zip.Dispose()
}
$sha256 = [Security.Cryptography.SHA256]::Create()
try {
    $actualHash = [BitConverter]::ToString($sha256.ComputeHash([IO.File]::ReadAllBytes($dll))).Replace('-', '')
} finally {
    $sha256.Dispose()
}
if ($actualHash -ne $dllHash) {
    throw 'Use the original Fusion Framework 1.0.0 Nexus archive (file 423622).'
}

$exports = dumpbin /nologo /exports $dll
if ($LASTEXITCODE -ne 0) { throw 'Could not read Fusion Framework exports.' }
$functions = $exports | ForEach-Object {
    if ($_ -match '^\s*\d+\s+[\da-f]+\s+[\da-f]{8}\s+(\?\w+@(?:ImGui|fusionui)@@YA\S+)(?:\s|$)') {
        $Matches[1]
    }
}
if (!$functions) { throw 'Fusion Framework has no exported UI functions.' }
@('LIBRARY FusionFramework.dll', 'EXPORTS') + $functions | Set-Content -LiteralPath $definition -Encoding ascii
lib /nologo /machine:x64 "/def:$definition" "/out:$library"
if ($LASTEXITCODE -ne 0) { throw 'Could not build the Fusion Framework import library.' }
