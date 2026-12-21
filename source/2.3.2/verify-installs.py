"""Smoke-test the default and each optional FOMOD selection using the release loader."""

from pathlib import Path
import subprocess
import tempfile
from xml.etree import ElementTree as ET
from zipfile import ZipFile

from package import OUT as PACKAGE, ROOT, VR_DLL, UI_DLLS, PLUGIN, NEW_FILES

BUILD = (ROOT / "build").resolve()
SETTINGS = Path("F4SE/Plugins/DynamicBottleLiquids")
LEGACY = ROOT.parents[1] / ".diagnostics/known-patch-groups/settings/UserSettings/glass-reflection-test1-tuning.json"
VR_PROFILE_TEST = (ROOT / "build-vr/Release/ProfileTests.exe").resolve()
VR_BUDGET_TEST = (ROOT / "build-vr/Release/Budget256Tests.exe").resolve()


def smoke(archive, paths, runtime, title, directory, *, full=False, legacy=False):
    for mode, source, destination, _ in sorted(paths, key=lambda item: item[3]):
        sources = [source] if mode == "file" else [
            name for name in archive.namelist() if name.startswith(source + "/")
        ]
        for name in sources:
            relative = Path(destination) if mode == "file" else Path(destination, name[len(source) + 1:])
            if not full and relative.suffix.casefold() != ".json":
                continue
            target = directory / relative
            assert target.resolve().is_relative_to(directory)
            target.parent.mkdir(parents=True, exist_ok=True)
            target.write_bytes(archive.read(name))
    if full:
        adapters = [source for mode, source, dest, _ in paths if mode == "file" and dest == PLUGIN]
        if runtime == "desktop":
            assert len(adapters) == 1 and adapters[0] in UI_DLLS.values()
            runtime_dll = adapters[0]
        else:
            assert not adapters
            runtime_dll = VR_DLL
        plugin = directory / PLUGIN
        assert list(directory.rglob("*.dll")) == [plugin]
        assert plugin.read_bytes() == archive.read(runtime_dll)
        for name in NEW_FILES.values():
            assert (directory / name).is_file(), name
    assert (directory / NEW_FILES["F4SE/Plugins/DynamicBottleLiquids/profiles/vanilla-molotov.json"]).is_file()
    settings = directory / SETTINGS
    user = settings / "UserSettings"
    user.mkdir(exist_ok=True)
    (user / "migration-v1.complete").touch()
    executable = BUILD / "ReleaseSmokeTests.exe" if runtime == "desktop" else VR_PROFILE_TEST
    command = [str(executable), str(settings)]
    if full and runtime == "desktop":
        command.append(str(settings / "shaders"))
    report = subprocess.run(command, check=True, capture_output=True, text=True)
    print(f"{title}: {report.stdout.strip()}", flush=True)
    if full and runtime == "desktop":
        subprocess.run([str(BUILD / "ShieldStateTests.exe"), str(settings / "shaders")], check=True)
    if full and runtime == "vr":
        subprocess.run([str(VR_BUDGET_TEST), str(settings), str(settings / "shaders")], check=True)
    if legacy:
        subprocess.run([str(BUILD / "StartupProfilesTests.exe"), str(settings), str(LEGACY)], check=True)


def rules(node):
    return [
        (item.tag, item.attrib["source"], item.attrib["destination"], int(item.get("priority", "0")))
        for item in node.findall("files/*")
    ]


def selections(module, runtime):
    steps = module.findall("./installSteps/installStep")
    runtime_options = steps[0].findall("./optionalFileGroups/group/plugins/plugin")
    core = rules(next(choice for choice in runtime_options if choice.findtext("./conditionFlags/flag") == runtime))
    default = []
    alternatives = []
    for step in steps[1:]:
        flag = step.find("./visible/flagDependency[@flag='Runtime']")
        assert flag is not None
        if flag.get("value") != runtime:
            continue
        for group in step.findall("./optionalFileGroups/group"):
            choices = group.findall("./plugins/plugin")
            selected = [choice for choice in choices if choice.find("typeDescriptor/type").get("name") in
                        ("Required", "Recommended")]
            if group.get("type") == "SelectExactlyOne":
                assert len(selected) == 1
            default.append([rule for choice in selected for rule in rules(choice)])
            alternatives.extend((len(default) - 1, choice) for choice in choices if choice not in selected)
    dlc = []
    for pattern in module.findall("./conditionalFileInstalls/patterns/pattern"):
        flag = pattern.find("./dependencies/flagDependency[@flag='Runtime']")
        dependency = pattern.find("./dependencies/fileDependency")
        assert flag is not None and dependency is not None
        if flag.get("value") == runtime and dependency.get("file") == "DLCNukaWorld.esm":
            dlc.extend(rules(pattern))
    core_with_defaults = core + [rule for group in default for rule in group]
    cases = [("default", core_with_defaults, True, False)]
    if dlc:
        cases.append(("default with Nuka-World", core_with_defaults + dlc, False, True))
    for index, choice in alternatives:
        selected = [rule for i, group in enumerate(default) if i != index for rule in group]
        choice_rules = rules(choice)
        is_ui = any(source in UI_DLLS.values() for _, source, _, _ in choice_rules)
        cases.append((choice.get("name"), core + selected + choice_rules + dlc, is_ui, False))
    return cases


def main():
    with ZipFile(PACKAGE) as archive:
        module = ET.fromstring(archive.read("fomod/ModuleConfig.xml"))
        for runtime in ("desktop", "vr"):
            cases = selections(module, runtime)
            for title, paths, full, legacy in cases:
                with tempfile.TemporaryDirectory(dir=BUILD, prefix="install-check-") as temporary:
                    directory = Path(temporary).resolve()
                    assert directory.parent == BUILD
                    smoke(archive, paths, runtime, f"{runtime} {title}", directory, full=full, legacy=legacy)
            print(f"PASS: {len(cases)} {runtime} installer selections")


if __name__ == "__main__":
    main()
