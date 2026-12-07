"""Create the Data-level SHLEIF mod ZIP from built and staged release files."""
import argparse
import os
import re
import struct
from pathlib import Path, PureWindowsPath
from zipfile import ZIP_DEFLATED, ZipFile


ROOT = Path(__file__).resolve().parents[1]
STYLES = ("Silver", "Ember", "Rime")
LANGUAGES = ("english", "ukrainian", "russian", "french", "german", "italian",
             "spanish", "polish", "japanese", "czech", "chinese", "korean",
             "portuguese", "spanishmexican")


def clean_pex(data):
    if data[:4] != bytes.fromhex("fa57c0de"):
        raise ValueError("Expected a Skyrim PEX file")
    offset = 16
    fields = []
    for _ in range(3):
        size, = struct.unpack_from(">H", data, offset)
        offset += 2
        if offset + size > len(data):
            raise ValueError("Truncated PEX metadata")
        fields.append(data[offset:offset + size])
        offset += size
    name = PureWindowsPath(fields[0].decode("utf-8")).name.encode("utf-8")
    if name.lower() != b"shleif_menu.psc":
        raise ValueError("Unexpected PEX source name")
    public = (name, b"SHLEIF", b"Build")
    header = b"".join(struct.pack(">H", len(field)) + field for field in public)
    return data[:16] + header + data[offset:]


def check_privacy(name, data):
    forbidden = {str(ROOT), ROOT.as_posix(), str(Path.home()), Path.home().as_posix()}
    for variable in ("USERNAME", "COMPUTERNAME"):
        value = os.environ.get(variable, "")
        if len(value) > 3 and name.lower().endswith((".dll", ".pex")):
            forbidden.add(value)
    folded = data.lower()
    for value in forbidden:
        for encoding in ("utf-8", "utf-16-le", "utf-16-be"):
            if value.encode(encoding).lower() in folded:
                raise ValueError(f"Local authoring information found in {name}")
    if name.lower().endswith((".dll", ".pex")):
        narrow = folded.replace(b"\x00", b"")
        if re.search(rb"[a-z]:[\\/]users[\\/]", narrow):
            raise ValueError(f"User profile path found in {name}")


def game_files(stage, dll, deps):
    payload = {"SHLEIF.esp": (stage/"SHLEIF.esp").read_bytes(),
               "Seq/SHLEIF.seq": (stage/"Seq/SHLEIF.seq").read_bytes(),
               "Scripts/SHLEIF_Menu.pex": clean_pex((stage/"Scripts/SHLEIF_Menu.pex").read_bytes()),
               "SKSE/Plugins/SHLEIF.dll": dll.read_bytes(),
               "SKSE/Plugins/SHLEIF.ini": (ROOT/"src/SHLEIF.ini").read_bytes()}
    paths = [f"Interface/Translations/SHLEIF_{lang}.txt" for lang in LANGUAGES]
    meshes = ["BladeProbe"] + [s + variant for s in STYLES for variant in ("", "Air", "Echo1", "Echo2")]
    textures = (*STYLES, "BladeProbe", "Smoke", "Filing", "Cinder", "Heat", "IceShard", "FrostMist")
    paths.extend(f"meshes/SHLEIF/{mesh}.nif" for mesh in meshes)
    paths.extend(f"textures/SHLEIF/{texture}.dds" for texture in textures)
    payload.update((path, (stage/path).read_bytes()) for path in paths)
    licenses = {"COPYING.txt": ROOT/"COPYING.txt", "EXCEPTIONS.md": ROOT/"EXCEPTIONS.md",
                "SHLEIF.txt": ROOT/"NOTICE.txt", "MinHook.txt": deps/"minhook/LICENSE.txt",
                "CommonLibSSE-MIT.txt": deps/"CommonLibSSE-NG/licenses/LICENSE-MIT.txt",
                "hde64.txt": deps/"CommonLibSSE-NG/licenses/LICENSE-hde64.txt"}
    for package in ("commonlib-shared", "directxmath", "directxtk", "fmt", "rapidcsv", "spdlog", "xbyak"):
        licenses[package + ".txt"] = deps/"installed/x64-windows-static-md/share"/package/"copyright"
    payload.update(("SHLEIF-Licenses/" + name, path.read_bytes()) for name, path in licenses.items())
    return payload


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path)
    parser.add_argument("--stage", type=Path, default=ROOT/"build/stage")
    parser.add_argument("--dll", type=Path, default=ROOT/"build/plugin/Release/SHLEIF.dll")
    parser.add_argument("--deps", type=Path, default=ROOT/"build/deps")
    args = parser.parse_args()
    files = game_files(args.stage, args.dll, args.deps)
    for name, data in files.items():
        check_privacy(name, data)
    args.output.parent.mkdir(exist_ok=True, parents=True)
    temp = args.output.with_suffix(".zip.tmp")
    with ZipFile(temp, "w", ZIP_DEFLATED, compresslevel=9) as archive:
        for name, data in sorted(files.items()):
            archive.writestr(name, data)
    with ZipFile(temp) as archive:
        if archive.testzip() or any(archive.read(n) != data for n, data in files.items()):
            raise ValueError("ZIP verification failed")
    temp.replace(args.output)
    print(f"Verified {len(files)} files in {args.output.name}")


if __name__ == "__main__":
    main()
