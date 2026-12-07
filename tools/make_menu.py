"""Build the ESL-flagged SE/AE settings quest, its startup sequence and SkyUI strings."""
from argparse import ArgumentParser
from pathlib import Path
from struct import pack

MENU_TITLE = "Swordwake"

def z(text):
    return text.encode("ascii") + b"\0"


def vm(text):
    data = text.encode("ascii")
    return pack("<H",len(data)) + data


def record(kind, form, fields, flags=0):
    body = b"".join(pack("<4sH",tag,len(value))+value for tag,value in fields)
    return pack("<4sIIIIHH",kind,len(body),flags,form,0,44,0) + body


def group(kind, records):
    body = b"".join(records)
    return pack("<4sI4sIII",b"GRUP",24+len(body),kind,0,0,0) + body


def build(root):
    root.mkdir(parents=True, exist_ok=True)
    masters = ("Skyrim.esm","SkyUI_SE.esp")
    prefix = len(masters) << 24
    quest_id = prefix | 0x800
    # VMAD object format 2: unused, reference-alias index, form ID.
    script = vm("SHLEIF_Menu") + pack("<BH",0,1) + vm("ModName") + bytes((2,1)) + vm(MENU_TITLE)
    player = pack("<HHIHHH",0,0,quest_id,5,2,1) + vm("SKI_PlayerLoadGameAlias") + pack("<BH",0,0)
    vmad = pack("<HHH",5,2,1) + script + pack("<BHHH",2,0,0,1) + player
    quest = record(b"QUST", quest_id, [
        (b"EDID",z("SHLEIF_SettingsQuest")), (b"VMAD",vmad), (b"FULL",z(MENU_TITLE)),
        (b"DNAM",pack("<HBBII",0x101,0,0,0,0)), (b"NEXT",b""), (b"ANAM",pack("<I",1)),
        (b"ALST",bytes(4)), (b"ALID",z("PlayerAlias")), (b"FNAM",bytes(4)), (b"ALFR",pack("<I",0x14)),
        (b"VTCK",bytes(4)), (b"ALED",b"")])
    setting = record(b"GLOB",prefix | 0x801,[(b"EDID",z("SHLEIF_TrailStyle")),(b"FNAM",b"s"),(b"FLTV",pack("<f",0))])
    header = [(b"HEDR",pack("<fII",1.70,4,0x802)),(b"CNAM",z(MENU_TITLE))]
    for master in masters:
        header.extend([(b"MAST",z(master)),(b"DATA",bytes(8))])
    (root/"SHLEIF.esp").write_bytes(record(b"TES4",0,header,0x200)+group(b"GLOB",[setting])+group(b"QUST",[quest]))
    (root/"Seq").mkdir(exist_ok=True)
    (root/"Seq"/"SHLEIF.seq").write_bytes(pack("<I",quest_id))
    strings = ("Trail Effect", "Silver Veil", "Ember Arc", "Rime Edge",
               "Choose a trail for your right-hand sword or greatsword. Your choice is stored in the current save.")
    folder = root/"Interface"/"Translations"
    folder.mkdir(parents=True,exist_ok=True)
    keys = ("Effect","Silver","Ember","Rime","EffectHelp")
    # SkyUI uses the game's language suffix. Supply English for every supported suffix.
    table = "".join(f"$SHLEIF_{key}\t{text}\r\n" for key, text in zip(keys, strings))
    for lang in ("english","ukrainian","russian","french","german","italian","spanish","polish","japanese",
                 "czech","chinese","korean","portuguese","spanishmexican"):
        (folder/f"SHLEIF_{lang}.txt").write_bytes(b"\xff\xfe"+table.encode("utf-16-le"))


if __name__ == "__main__":
    args = ArgumentParser(description=__doc__)
    args.add_argument("output",type=Path)
    build(args.parse_args().output)
