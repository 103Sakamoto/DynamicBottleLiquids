param([string]$Fxc = 'C:/Program Files (x86)/Windows Kits/10/bin/10.0.26100.0/x64/fxc.exe')
$ErrorActionPreference = 'Stop'
$source = Join-Path $PSScriptRoot 'source/desktop/shaders'
$output = Join-Path $PSScriptRoot 'build/shaders'
$null = New-Item -ItemType Directory -Path $output -Force

function Compile($file, $stage, $entry, $name, $defines = @()) {
    $arguments = @('/nologo', '/WX', '/O3', '/T', ($stage + '_5_0'), '/E', $entry, '/Fo', "$output/$name.cso")
    foreach ($definition in $defines) { $arguments += @('/D', $definition) }
    & $Fxc @arguments "$source/$file.hlsl"
    if ($LASTEXITCODE -ne 0) { throw "Shader compilation failed for $name" }
}

$forward = @('DIRECT_DISTANT=1', 'OPAQUE_PROTOTYPE=1', 'FORWARD_REFRACTION=1', 'DBL_REUSE_NORMAL_SAMPLE=1')
$cylinder = @('DBL_CYLINDER_TRACE=1', 'DBL_REUSE_RING_ENDPOINTS=1')

# OpticalParts & OpaquePrototype variants (17)
Compile OpticalParts vs VSMain OpticalParts.vs
Compile OpticalParts ps PSMain OpticalParts.ps @('DBL_REUSE_NORMAL_SAMPLE=1', 'DBL_REUSE_RING_ENDPOINTS=1')
Compile OpticalParts ps PSMain OpticalParts.preview.ps @('DIRECT_DISTANT=1', 'INVENTORY_PREVIEW=1', 'DBL_REUSE_NORMAL_SAMPLE=1', 'DBL_REUSE_RING_ENDPOINTS=1')
foreach ($layout in 'full', 'compact', 'bubble-32') {
    $defines = $forward
    switch ($layout) {
        'full' { $name = 'forward'; $flat = 'zero-wave' }
        'compact' {
            $defines += 'DBL_COMPACT_ZERO_BUBBLE=1'; $name = $layout; $flat = "$layout-zero-wave"
            Compile OpticalParts vs VSMain OpticalParts.compact.vs @('DBL_COMPACT_ZERO_BUBBLE=1')
        }
        'bubble-32' {
            $defines += 'BUBBLE_CAPACITY=32'; $name = $layout; $flat = "$layout-zero-wave"
            Compile OpticalParts vs VSMain OpticalParts.bubble-32.vs @('BUBBLE_CAPACITY=32')
        }
    }
    Compile OpticalParts ps PSMain "OpaquePrototype.$name.ps" $defines
    Compile OpticalParts ps PSMain "OpaquePrototype.$flat.ps" ($defines + 'DBL_ZERO_WAVE=1')
    Compile OpticalParts ps PSMain "OpaquePrototype.cylinder-$layout.ps" ($defines + $cylinder)
    Compile OpticalParts ps PSMain "OpaquePrototype.cylinder-$layout-zero-wave.ps" ($defines + $cylinder + 'DBL_ZERO_WAVE=1')
}

# OpticalCompose variants (5)
Compile OpticalCompose vs VS OpticalCompose.vs
Compile OpticalCompose ps PS OpticalCompose.ps
Compile OpticalCompose ps PS OpticalCompose.scaled.ps @('UPSCALED_VIEWPORT=1')
Compile OpticalCompose cs CS OpticalCompose.region.cs @('REGION_COMPOSE=1')
Compile OpticalCompose cs CS OpticalCompose.region-scaled.cs @('REGION_COMPOSE=1', 'UPSCALED_VIEWPORT=1')

# RegionBounds compute shaders (3)
Compile RegionBounds cs CS RegionBounds.reduce.cs @('REDUCE=1')
Compile RegionBounds cs CS RegionBounds.finish.cs @('FINISH=1')
Compile RegionBounds cs CS RegionBounds.copy.cs

# GodrayShield & ShieldDirect shaders (5)
Compile FO4Bottle vs VSMain FO4Bottle.vs
Compile FO4Bottle ps MaskMain FO4Bottle.mask @('DBL_GODRAY_MASK=1')
Compile GodrayRestore vs VS GodrayRestore.vs
Compile GodrayRestore ps PS GodrayRestore.ps
Compile ShieldDirect ps main ShieldDirect.ps

$count = (Get-ChildItem -Path $output -Filter '*.cso').Count
Write-Host "Compiled $count desktop shaders cleanly to $output"
