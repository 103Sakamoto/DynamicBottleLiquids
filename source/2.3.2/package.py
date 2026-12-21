"""Build the public Dynamic Bottle Liquids 2.3.2 FOMOD installer from the 2.3.1 base payload."""

from copy import copy
import ctypes
from hashlib import sha256
import json
import os
from pathlib import Path
import struct
from xml.etree import ElementTree as ET
from zipfile import ZIP_DEFLATED, ZipFile, ZipInfo


ROOT = Path(__file__).resolve().parent
REPO = ROOT.parents[1]
BASE = REPO / "release/2.3.1/DynamicBottleLiquids-2.3.1-OG-NG-AE-VR-FOMOD.zip"
RELEASE_VERSION = "2.3.2"
OUT = ROOT / f"DynamicBottleLiquids-{RELEASE_VERSION}-OG-NG-AE-VR-FOMOD.zip"
BUILD = ROOT / "build"
BUILD_VR = ROOT / "build-vr"
SHADERS_DIR = BUILD / "shaders"
VR_SHADERS_DIR = BUILD_VR / "shaders"
DESKTOP = "components/desktop/"
VR = "components/vr/"
SETTINGS = "F4SE/Plugins/DynamicBottleLiquids/"
PLUGIN = "F4SE/Plugins/DynamicBottleLiquids.dll"
DESKTOP_SHADERS = DESKTOP + SETTINGS + "shaders/"
VR_SHADERS = VR + SETTINGS + "shaders/"
DESKTOP_DOCS = DESKTOP + "docs/DynamicBottleLiquids/"
VR_DLL = VR + PLUGIN
VR_DOCS = VR + "docs/DynamicBottleLiquids/"
MODULE = "fomod/ModuleConfig.xml"
INFO = "fomod/info.xml"
MANIFEST = "manifest.json"
NOTICES = "THIRD_PARTY.txt"
README = "README.txt"
CHANGELOG = "CHANGELOG.txt"

DESKTOP_UI = {
    "fusion": (BUILD / "DynamicBottleLiquids.dll", b"DBL registered in Fusion Framework"),
    "mf": (BUILD / "ui-mf/DynamicBottleLiquids.dll", b"DBL registered in F4SE Menu Framework"),
    "dmui": (BUILD / "ui-dmui/DynamicBottleLiquids.dll", b"DBL registered in Dear Modding UI"),
    "none": (BUILD / "ui-none/DynamicBottleLiquids.dll", b"DBL in-game UI disabled by installer choice"),
}
UI_DLLS = {key: "components/ui-" + key + "/" + PLUGIN for key in DESKTOP_UI}
NEW_FILES = {
    "meshes/weapons/grenade/molotovcocktail.nif": "Meshes/Weapons/Grenade/MolotovCocktail.nif",
    "meshes/weapons/grenade/molotovcocktailprojectile.nif": "Meshes/Weapons/Grenade/MolotovCocktailProjectile.nif",
    SETTINGS + "profiles/vanilla-molotov.json": SETTINGS + "profiles/vanilla-molotov.json",
    SETTINGS + "drinks.d/vanilla-molotov.json": SETTINGS + "drinks.d/vanilla-molotov.json",
}
PATCHES_ROOT = REPO / "dev/patches"
IMAGES_DIR = ROOT / "fomod-images"
IMAGE_SOURCES_JSON = "fomod/images/sources.json"
PATCH_IMAGES = (
    ("SanoMolotov", 112435, "SanoMolotov.png",
     "https://staticdelivery.nexusmods.com/mods/1151/images/112435/112435-1797014215-302801401.png"),
    ("SanoWater", 112613, "SanoWater.png",
     "https://staticdelivery.nexusmods.com/mods/1151/images/112613/112613-1797277292-1406125635.png"),
    ("StoriesFromNukaWorld", 112451, "StoriesFromNukaWorld.jpg",
     "https://staticdelivery.nexusmods.com/mods/1151/images/112451/112451-1797245266-299582960.jpg"),
)
PATCH_FILES = (
    # Override drinks.d/vanilla-molotov.json at priority="10" so Sano's appearance is not
    # clobbered lexicographically by vanilla-molotov.json (priority="0").
    ("DBL Patch - Molotov Cocktail Replacer/Meshes/Weapons/Grenade/MolotovCocktail.nif",
     "components/SanoMolotov/Meshes/Weapons/Grenade/MolotovCocktail.nif"),
    ("DBL Patch - Molotov Cocktail Replacer/Meshes/Weapons/Grenade/MolotovCocktailProjectile.nif",
     "components/SanoMolotov/Meshes/Weapons/Grenade/MolotovCocktailProjectile.nif"),
    (f"DBL Patch - Molotov Cocktail Replacer/{SETTINGS}profiles/sano-molotov-replacer.json",
     f"components/SanoMolotov/{SETTINGS}profiles/sano-molotov-replacer.json"),
    (f"DBL Patch - Molotov Cocktail Replacer/{SETTINGS}drinks.d/sano-molotov-replacer.json",
     f"components/SanoMolotov/{SETTINGS}drinks.d/vanilla-molotov.json"),
    ("DBL Patch - Purified and Dirty Water Bottle Replacer/Meshes/SetDressing/FoodAndFoodWare/WaterPurified.nif",
     "components/SanoWater/Meshes/SetDressing/FoodAndFoodWare/WaterPurified.nif"),
    ("DBL Patch - Purified and Dirty Water Bottle Replacer/Meshes/SetDressing/FoodAndFoodWare/WaterCarton.nif",
     "components/SanoWater/Meshes/SetDressing/FoodAndFoodWare/WaterCarton.nif"),
    (f"DBL Patch - Purified and Dirty Water Bottle Replacer/{SETTINGS}profiles/sano-water-replacer.json",
     f"components/SanoWater/{SETTINGS}profiles/sano-water-replacer.json"),
    (f"DBL Patch - Purified and Dirty Water Bottle Replacer/{SETTINGS}drinks.d/sano-water-replacer.json",
     f"components/SanoWater/{SETTINGS}drinks.d/sano-water-replacer.json"),
    ("DBL Patch - Stories from Nuka-World/Meshes/NukaWorldStory/NukaColaBottleBubblegum.nif",
     "components/StoriesFromNukaWorld/Meshes/NukaWorldStory/NukaColaBottleBubblegum.nif"),
    ("DBL Patch - Stories from Nuka-World/Meshes/NukaWorldStory/NukaColaBottleGalaxyVersion02.nif",
     "components/StoriesFromNukaWorld/Meshes/NukaWorldStory/NukaColaBottleGalaxyVersion02.nif"),
    ("DBL Patch - Stories from Nuka-World/Meshes/NukaWorldStory/NukaColaBottlePure.nif",
     "components/StoriesFromNukaWorld/Meshes/NukaWorldStory/NukaColaBottlePure.nif"),
    ("DBL Patch - Stories from Nuka-World/Meshes/NukaWorldStory/NukaColaBottleQuantumPurple.nif",
     "components/StoriesFromNukaWorld/Meshes/NukaWorldStory/NukaColaBottleQuantumPurple.nif"),
    ("DBL Patch - Stories from Nuka-World/Meshes/NukaWorldStory/NukaColaBottleRage.nif",
     "components/StoriesFromNukaWorld/Meshes/NukaWorldStory/NukaColaBottleRage.nif"),
    ("DBL Patch - Stories from Nuka-World/Meshes/NukaWorldStory/NukaColaBottleVaultTec.nif",
     "components/StoriesFromNukaWorld/Meshes/NukaWorldStory/NukaColaBottleVaultTec.nif"),
    ("DBL Patch - Stories from Nuka-World/Meshes/NukaWorldStory/NukaGoldrushNew.nif",
     "components/StoriesFromNukaWorld/Meshes/NukaWorldStory/NukaGoldrushNew.nif"),
    (f"DBL Patch - Stories from Nuka-World/{SETTINGS}profiles/stories-from-nuka-world.json",
     f"components/StoriesFromNukaWorld/{SETTINGS}profiles/stories-from-nuka-world.json"),
    (f"DBL Patch - Stories from Nuka-World/{SETTINGS}drinks.d/stories-from-nuka-world.json",
     f"components/StoriesFromNukaWorld/{SETTINGS}drinks.d/stories-from-nuka-world.json"),
    (f"DBL Patch - Stories from Nuka-World/{SETTINGS}materials.d/stories-from-nuka-world.json",
     f"components/StoriesFromNukaWorld/{SETTINGS}materials.d/stories-from-nuka-world.json"),
)

OLD_VR_DESCRIPTION = (
    b"Requires Fallout 4 VR 1.2.72, F4SEVR and the VR Address Library. "
    b"Includes the VR render cache crash fix and the vanilla Molotov models and profiles."
)
VR_DESCRIPTION = (
    b"Requires Fallout 4 VR 1.2.72, F4SEVR and the VR Address Library. "
    b"Includes the 2.3.2 VR crash hardening, Desktop 2.3.2 liquid/wave/condensation/IAF feature parity, "
    b"stereo shader optimizations, and vanilla Molotov models and profiles."
)
OLD_VR_README = (
    b"The VR\noption uses JSON settings and reports version 2.3.1 in the log. It includes\n"
    b"the fix for a crash during bottle collision cleanup. The desktop DLLs in\n"
    b"this installer report version 2.3."
)
VR_README = (
    b"The VR\noption uses JSON settings and includes the 2.3.2 crash hardening and desktop\n"
    b"feature/performance parity. Both the desktop and VR DLLs in\n"
    b"this installer report version 2.3.2."
)

CHANGELOG_ENTRY = (
    b"Dynamic Bottle Liquids 2.3.2\n\n"
    b"Desktop (OG 1.10.163 / NG 1.10.984 / AE 1.11.240):\n"
    b"- Upscaling compatibility (Community Shaders Upscaling & standalone Upscaling.dll\n"
    b"  DLSS / FSR at any non-native resolution scale):\n"
    b"  * Hooks DrawWorld::Imagespace entry at kPostPostLoad (cleanly chaining existing\n"
    b"    detours and preserving DrawWorld* self) to compose optical MRTs at native\n"
    b"    RenderSize before pre-HDR upscalers resolve, fixing floating/shrunk composed\n"
    b"    bottles and startup hook-order crashes alongside Upscaling.dll.\n"
    b"  * Preserves regional compute composition, retains HDR/HDRCS hooks as an\n"
    b"    idempotent fallback, and adds a post-upscale remap in OpticalCompose if an\n"
    b"    upscaler ever resolves prior to DrawWorld::Imagespace.\n"
    b"- Calmer, more natural liquid motion (Desktop & VR):\n"
    b"  * Split cavity reference scaling: keeps FO4 3.35/9.5 reference for wave\n"
    b"    dispersion and slosh frequency while using Skyrim Alto Wine 7.0366/9.8622\n"
    b"    reference for wave height attenuation and wave/slosh settling multipliers.\n"
    b"  * Cavity-scaled slosh oscillator replacing fixed 4.80 Hz / -0.460517/s damping.\n"
    b"  * Ported Skyrim's restWorldThreshold=0.1 quiet-tail smooth ramp-down to exact\n"
    b"    zero (0.2s grace + 0.4s smoothstep fade) across waves, fine ripples, and slosh.\n"
    b"  * Switched reflection ripples to Skyrim's 1/72 spatial scale and linear\n"
    b"    cavity-height-proportional envelope.\n"
    b"- Major CPU & GPU performance optimizations:\n"
    b"  * 64-slice exact interval-culled volume solver with 4-wide SIMD wave\n"
    b"    evaluation, compact WaveBasis, 2D tangent-basis foam relaxation, and\n"
    b"    deep-underwater carbonation wave skip.\n"
    b"  * Reduced per-bottle CPU/GPU overhead via CopyLiveConstants, SimulateInto,\n"
    b"    cached mirror/cold checks, trimmed RegionComposer state, ShieldDirect\n"
    b"    allocation skip, gated condensation/ALU hash, raymarch surface-band skip,\n"
    b"    closed-form surface normal, zero-shift forward fetch gate, and precomputed\n"
    b"    SimulationToMesh.\n"
    b"- Stability and visual fixes: HDR-compose failure isolation, DrawIndexed\n"
    b"  backoff/rollback, Tuning mutex/shutdown safety, GodrayShield s0 sampler &\n"
    b"  clear-glass mask fixes, zero-refraction border warp fix, upscaled forward\n"
    b"  ActiveBounds, condensationSlope distance fix, uniform quad derivatives, and\n"
    b"  case-insensitive tuning.\n\n"
    b"Fallout 4 VR (1.2.72):\n"
    b"- Crash & safety hardening: Havok-TLS deferred releases for all retired\n"
    b"  geometry and grabbed bottles, CRT-exit cleanup guards, save-load record\n"
    b"  drain, atomic draw-table routing, thread-local busy flag, mutex protection\n"
    b"  around NativeOptics, validated capture state, and isolated HDR failures.\n"
    b"- Desktop 2.3.2 feature & performance parity: 3-mode calm cavity-scaled surface\n"
    b"  waves with quiet-tail cutoff and Skyrim 1/72 linear ripples, 64-slice SIMD\n"
    b"  liquid solver, 1280 scene bubble budget, IAF drinking sessions, cold-bottle\n"
    b"  condensation droplets, cached FrostQueue/depth SRVs, fixed inventory preview\n"
    b"  optics and zero-refraction border warp, and stereo cylinder/zero-wave shaders.\n\n"
    b"Compatibility patches (Desktop & VR):\n"
    b"- Added optional FOMOD support for Molotov Cocktail Replacer (1K - 2K)\n"
    b"  (https://www.nexusmods.com/fallout4/mods/112435).\n"
    b"- Added optional FOMOD support for Purified and Dirty Water Bottle Replacer\n"
    b"  (1K - 2K) (https://www.nexusmods.com/fallout4/mods/112613).\n"
    b"- Added optional FOMOD support for Stories from Nuka-World\n"
    b"  (https://www.nexusmods.com/fallout4/mods/112451): 7 custom Nuka-Cola bottles\n"
    b"  plus 2 MSWP material rules for Lemon and Lime.\n\n"
)


def require(condition, message):
    if not condition:
        raise RuntimeError(str(message))


def digest(data):
    return sha256(data).hexdigest()


def replace_once(data, old, new):
    require(data.count(old) == 1, f"Expected exactly 1 occurrence of {old!r}, found {data.count(old)}")
    return data.replace(old, new, 1)


def checksums(payload):
    return {name: digest(data) for name, data in sorted(payload.items()) if name != MANIFEST}


def verify_desktop_dll(path, data, adapter):
    library = ctypes.WinDLL(str(path), winmode=1)
    kernel = ctypes.WinDLL("kernel32", use_last_error=True)
    get_export = kernel.GetProcAddress
    get_export.argtypes = (ctypes.c_void_p, ctypes.c_char_p)
    get_export.restype = ctypes.c_void_p
    free_lib = kernel.FreeLibrary
    free_lib.argtypes = (ctypes.c_void_p,)
    free_lib.restype = ctypes.c_int
    try:
        address = get_export(library._handle, b"F4SEPlugin_Version")
        require(address, f"Missing F4SEPlugin_Version in {path}")
        metadata = ctypes.string_at(address, 592)
        # REL::Version{2, 3, 2, 0}.pack() == 0x02030020
        require(struct.unpack_from("<II", metadata) == (1, 0x02030020),
                f"Unexpected F4SEPlugin_Version in {path}: {struct.unpack_from('<II', metadata)}")
        require(metadata[8:].startswith(b"DynamicBottleLiquids\0"), f"Unexpected plugin name in {path}")
        require(struct.unpack_from("<IIII", metadata, 528) == (0x010A0A30, 0x010A3D80, 0x010B0F00, 0),
                f"Unexpected CompatibleVersions in {path}")
        for name in (b"F4SEPlugin_Query", b"F4SEPlugin_Load"):
            require(get_export(library._handle, name), f"Missing export {name} in {path}")
    finally:
        free_lib(library._handle)

    marker = DESKTOP_UI[adapter][1]
    for token in (b"DynamicBottleLiquids {} initializing.", b"DynamicBottleLiquids {} loaded.",
                  (RELEASE_VERSION + "\0").encode(), b"known_patch_groups\0", marker):
        require(token in data, f"Missing marker {token!r} in {path}")
    require((b"FusionFramework.dll" in data) == (adapter == "fusion"), f"Fusion import mismatch in {path}")
    for key, (_, other_marker) in DESKTOP_UI.items():
        if key != adapter:
            require(other_marker not in data, f"Cross-adapter marker {other_marker!r} found in {path}")
    blocked = (b"Rendering probes", b"Disable distortion (test)", b"OpticalCompose.probe", b"DBLFusionUI.dll",
               b"DBLFogLightFixture", b"DBLWaveReplay", b"DBLFrameComparison", b"Ctrl+F9", b"[DEBUG-fog-fade]",
               b"2.4-test")
    lowered = data.lower()
    for token in blocked:
        require(token.lower() not in lowered, f"Blocked marker {token!r} found in {path}")


def main():
    require(BASE.is_file(), f"Missing base installer: {BASE}")
    with ZipFile(BASE) as source:
        infos = source.infolist()
        require(len(infos) == len({info.filename.casefold() for info in infos}), "Case-colliding ZIP entries")
        original = {info.filename: source.read(info) for info in infos}
    require(json.loads(original[MANIFEST]) == checksums(original), "Base 2.3.1 manifest checksum mismatch")

    payload = original.copy()

    for adapter, (dll_path, _) in DESKTOP_UI.items():
        require(dll_path.is_file(), f"Missing built DLL: {dll_path}")
        dll_bytes = dll_path.read_bytes()
        verify_desktop_dll(dll_path, dll_bytes, adapter)
        payload[UI_DLLS[adapter]] = dll_bytes

    desktop_shaders = sorted(name for name in original if name.startswith(DESKTOP_SHADERS) and name.endswith(".cso"))
    require(len(desktop_shaders) == 30, f"Expected 30 desktop shaders in base, found {len(desktop_shaders)}")
    for name in desktop_shaders:
        built_shader = SHADERS_DIR / Path(name).name
        require(built_shader.is_file(), f"Missing compiled shader: {built_shader}")
        payload[name] = built_shader.read_bytes()

    vr_dll_path = BUILD_VR / "Release/DynamicBottleLiquids.dll"
    require(vr_dll_path.is_file(), f"Missing built VR DLL: {vr_dll_path}")
    vr_dll_bytes = vr_dll_path.read_bytes()
    for token in (f"DynamicBottleLiquids {RELEASE_VERSION} VR initializing.".encode(),
                  f"DynamicBottleLiquids {RELEASE_VERSION} VR loaded.".encode(),
                  b"Havok unavailable on game task; geometry release deferred"):
        require(token in vr_dll_bytes, f"Missing VR marker {token!r} in {vr_dll_path}")
    require(b"2.4-test" not in vr_dll_bytes, f"Stale dev marker found in {vr_dll_path}")
    payload[VR_DLL] = vr_dll_bytes

    vr_built_shaders = sorted(VR_SHADERS_DIR.glob("*.cso"))
    require(len(vr_built_shaders) == 16, f"Expected 16 compiled VR shaders, found {len(vr_built_shaders)}")
    extra_infos = []
    template_info = next(info for info in infos if info.filename.startswith(VR_SHADERS))
    for shader_path in vr_built_shaders:
        archive_name = VR_SHADERS + shader_path.name
        if archive_name not in payload:
            extra = copy(template_info)
            extra.filename = archive_name
            extra_infos.append(extra)
        payload[archive_name] = shader_path.read_bytes()

    for src_rel, dst_name in PATCH_FILES:
        src_path = PATCHES_ROOT / src_rel
        require(src_path.is_file(), f"Missing patch file: {src_path}")
        require(dst_name not in payload, f"Duplicate patch archive path: {dst_name}")
        extra = ZipInfo(filename=dst_name, date_time=template_info.date_time)
        extra.compress_type = ZIP_DEFLATED
        extra.external_attr = template_info.external_attr
        extra_infos.append(extra)
        payload[dst_name] = src_path.read_bytes()

    require(len(payload) == len({name.casefold() for name in payload}), "Case-colliding archive entries after patch staging")

    image_sources = json.loads(original[IMAGE_SOURCES_JSON])
    existing_components = {entry["component"] for entry in image_sources}
    for component, mod_id, filename, image_url in PATCH_IMAGES:
        img_path = IMAGES_DIR / filename
        require(img_path.is_file(), f"Missing patch image: {img_path}")
        img_bytes = img_path.read_bytes()
        require(len(img_bytes) > 0, f"Empty patch image: {img_path}")
        archive_name = f"fomod/images/{filename}"
        require(archive_name not in payload, f"Duplicate image archive path: {archive_name}")
        extra = ZipInfo(filename=archive_name, date_time=template_info.date_time)
        extra.compress_type = ZIP_DEFLATED
        extra.external_attr = template_info.external_attr
        extra_infos.append(extra)
        payload[archive_name] = img_bytes
        if component not in existing_components:
            image_sources.append({
                "component": component,
                "mod_id": mod_id,
                "page": f"https://www.nexusmods.com/fallout4/mods/{mod_id}?tab=images",
                "image": image_url,
                "file": filename,
                "selection": "Mod page thumbnail",
                "checked": "2026-12-21",
                "sha256": digest(img_bytes),
            })
            existing_components.add(component)
    payload[IMAGE_SOURCES_JSON] = (json.dumps(image_sources, indent=2) + "\n").encode()

    ver_bytes = RELEASE_VERSION.encode()
    module_bytes = replace_once(original[MODULE], b"<moduleName>Dynamic Bottle Liquids 2.3.1 (",
                                b"<moduleName>Dynamic Bottle Liquids " + ver_bytes + b" (")
    module_bytes = replace_once(module_bytes, OLD_VR_DESCRIPTION, VR_DESCRIPTION)

    ET.register_namespace("xsi", "http://www.w3.org/2001/XMLSchema-instance")
    module = ET.fromstring(module_bytes)
    steps = module.find("installSteps")

    def add_patch_plugin(parent, name, description, component, image_file):
        plugin = ET.SubElement(parent, "plugin", {"name": name})
        ET.SubElement(plugin, "description").text = description
        ET.SubElement(plugin, "image", {"path": f"fomod/images/{image_file}"})
        files = ET.SubElement(plugin, "files")
        ET.SubElement(files, "folder", {"source": f"components/{component}/F4SE", "destination": "F4SE", "priority": "10"})
        ET.SubElement(files, "folder", {"source": f"components/{component}/Meshes", "destination": "Meshes", "priority": "10"})
        ET.SubElement(ET.SubElement(plugin, "typeDescriptor"), "type", {"name": "Optional"})

    molotov_desc = (
        "Requires Molotov Cocktail Replacer (1K - 2K) by Sano0000.\n"
        "https://www.nexusmods.com/fallout4/mods/112435"
    )
    stories_desc = (
        "Requires Stories from Nuka-World (NukaWorldStory.esp).\n"
        "https://www.nexusmods.com/fallout4/mods/112451"
    )
    water_desc = (
        "Requires Purified and Dirty Water Bottle Replacer (1K - 2K) by Sano0000. "
        "Covers both Purified Water and Dirty Water bottles.\n"
        "https://www.nexusmods.com/fallout4/mods/112613"
    )

    # Desktop patches
    desktop_vanilla_groups = steps.find("./installStep[@name='2. Vanilla replacers']/optionalFileGroups")
    require(desktop_vanilla_groups is not None, "Missing desktop vanilla replacers step")
    desktop_molotov_group = ET.SubElement(desktop_vanilla_groups, "group", {"name": "Molotov cocktail replacer", "type": "SelectAny"})
    add_patch_plugin(ET.SubElement(desktop_molotov_group, "plugins", {"order": "Explicit"}),
                     "Molotov Cocktail Replacer (1K - 2K)", molotov_desc, "SanoMolotov", "SanoMolotov.png")

    desktop_drinks_plugins = steps.find("./installStep[@name='3. New drinks']/optionalFileGroups/group/plugins")
    require(desktop_drinks_plugins is not None, "Missing desktop new drinks plugins")
    add_patch_plugin(desktop_drinks_plugins, "Stories from Nuka-World", stories_desc, "StoriesFromNukaWorld", "StoriesFromNukaWorld.jpg")

    desktop_water_plugins = steps.find("./installStep[@name='4. Purified water replacer']/optionalFileGroups/group/plugins")
    require(desktop_water_plugins is not None, "Missing desktop purified water plugins")
    add_patch_plugin(desktop_water_plugins, "Purified and Dirty Water Bottle Replacer (1K - 2K)", water_desc, "SanoWater", "SanoWater.png")

    # VR patches
    vr_vanilla_groups = steps.find("./installStep[@name='2. VR vanilla replacers']/optionalFileGroups")
    require(vr_vanilla_groups is not None, "Missing VR vanilla replacers step")
    vr_molotov_group = ET.SubElement(vr_vanilla_groups, "group", {"name": "Molotov cocktail replacer", "type": "SelectAny"})
    add_patch_plugin(ET.SubElement(vr_molotov_group, "plugins", {"order": "Explicit"}),
                     "Molotov Cocktail Replacer (1K - 2K)", molotov_desc, "SanoMolotov", "SanoMolotov.png")

    vr_drinks_plugins = steps.find("./installStep[@name='3. VR new drinks']/optionalFileGroups/group/plugins")
    require(vr_drinks_plugins is not None, "Missing VR new drinks plugins")
    add_patch_plugin(vr_drinks_plugins, "Stories from Nuka-World", stories_desc, "StoriesFromNukaWorld", "StoriesFromNukaWorld.jpg")

    vr_water_step = ET.SubElement(steps, "installStep", {"name": "4. VR purified water replacer"})
    ET.SubElement(ET.SubElement(vr_water_step, "visible"), "flagDependency", {"flag": "Runtime", "value": "vr"})
    vr_water_groups = ET.SubElement(vr_water_step, "optionalFileGroups", {"order": "Explicit"})
    vr_water_group = ET.SubElement(vr_water_groups, "group", {"name": "Choose one purified water option", "type": "SelectExactlyOne"})
    vr_water_plugins = ET.SubElement(vr_water_group, "plugins", {"order": "Explicit"})
    keep_water = ET.SubElement(vr_water_plugins, "plugin", {"name": "Keep existing purified water bottle"})
    ET.SubElement(keep_water, "description").text = "Keep the purified water bottle already provided by your game or mod list."
    ET.SubElement(keep_water, "files")
    ET.SubElement(ET.SubElement(keep_water, "typeDescriptor"), "type", {"name": "Recommended"})
    add_patch_plugin(vr_water_plugins, "Purified and Dirty Water Bottle Replacer (1K - 2K)", water_desc, "SanoWater", "SanoWater.png")

    ET.indent(module)
    payload[MODULE] = b'<?xml version="1.0" encoding="utf-8"?>\n' + ET.tostring(module, encoding="utf-8") + b"\n"
    payload[INFO] = replace_once(original[INFO], b"<Version>2.3.1</Version>",
                                 b"<Version>" + ver_bytes + b"</Version>")

    # Verify every folder/file/image referenced by ModuleConfig.xml exists in payload.
    parsed_module = ET.fromstring(payload[MODULE])
    for elem in parsed_module.iter():
        if elem.tag in ("folder", "file", "image"):
            ref = (elem.get("source") or elem.get("path")).replace("\\", "/")
            require(ref in payload or any(name.startswith(ref + "/") for name in payload),
                    f"Missing FOMOD reference in ModuleConfig.xml: {ref}")

    readme = replace_once(original[README], b"Dynamic Bottle Liquids 2.3.1 for Fallout 4",
                          b"Dynamic Bottle Liquids " + ver_bytes + b" for Fallout 4")
    readme = replace_once(readme, OLD_VR_README, VR_README)
    payload[README] = payload[VR_DOCS + README] = readme
    if DESKTOP_DOCS + README in payload:
        payload[DESKTOP_DOCS + README] = readme

    changelog = CHANGELOG_ENTRY + original[CHANGELOG]
    payload[CHANGELOG] = payload[VR_DOCS + CHANGELOG] = changelog
    if DESKTOP_DOCS + CHANGELOG in payload:
        payload[DESKTOP_DOCS + CHANGELOG] = changelog

    notices = replace_once(original[NOTICES], b"Dynamic Bottle Liquids 2.3.1 by",
                           b"Dynamic Bottle Liquids " + ver_bytes + b" by")
    payload[NOTICES] = notices
    if DESKTOP_DOCS + NOTICES in payload:
        payload[DESKTOP_DOCS + NOTICES] = notices

    payload[MANIFEST] = (json.dumps(checksums(payload), indent=2) + "\n").encode()

    module = parsed_module
    require(module.findtext("moduleName") == f"Dynamic Bottle Liquids {RELEASE_VERSION} (OG / NG / AE / VR)",
            "Unexpected moduleName")
    require(ET.fromstring(payload[INFO]).findtext("Version") == RELEASE_VERSION, "Unexpected info.xml Version")

    all_infos = list(infos) + extra_infos
    temp_out = OUT.with_suffix(".zip.tmp")
    with ZipFile(temp_out, "w", compression=ZIP_DEFLATED, compresslevel=9) as archive:
        for info in all_infos:
            archive.writestr(copy(info), payload[info.filename])
    with ZipFile(temp_out) as archive:
        require(archive.testzip() is None, "Corrupt ZIP entry detected")
        require(set(archive.namelist()) == payload.keys(), "ZIP entry set mismatch")
        require({name: archive.read(name) for name in archive.namelist()} == payload, "ZIP readback mismatch")
    os.replace(temp_out, OUT)

    print(f"Verified {len(payload)} installer files: 4 desktop {RELEASE_VERSION} DLLs ({len(desktop_shaders)} shaders) "
          f"and 1 VR {RELEASE_VERSION} DLL ({len(vr_built_shaders)} stereo shaders).")
    print(f"Package: {OUT}")
    print(f"SHA-256: {digest(OUT.read_bytes())}")


if __name__ == "__main__":
    main()
