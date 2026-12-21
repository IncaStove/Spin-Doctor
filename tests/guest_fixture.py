# SPDX-License-Identifier: GPL-2.0-or-later
from pathlib import Path
from struct import pack_into
from subprocess import run
from sys import argv
from tempfile import TemporaryDirectory
from zipfile import ZIP_DEFLATED, ZipFile

# A DOS COM fixture sets VGA mode 13h, writes a colour to video memory and waits.
# It occupies the runtime's WIN.COM entry so the same import and boot path runs offline.
COM = bytes.fromhex("b8 13 00 cd 10 b8 00 a0 8e c0 31 ff b0 0e aa eb fe")

def zip_entries(path, mapping):
    with ZipFile(path, "w", compression=ZIP_DEFLATED) as out:
        for name, content in mapping.items():
            out.writestr(name, content)


def installer(files):
    # The PKWare DCL sample stream from blast.c decodes to AIAIAIAIAIAIA.
    stream = bytes.fromhex("00 04 82 24 25 8f 80 7f")
    payload = bytearray(59)
    records = bytearray()
    for name in files:
        name = name.encode("ascii")
        record = bytearray(30) + name
        pack_into("<III", record, 3, 13, len(stream), len(payload))
        pack_into("<H", record, 23, len(record))
        record[29] = len(name)
        records.extend(record)
        payload.extend(stream)
    pack_into("<II", payload, 0, 0x8C655D13, 0x02013a)
    pack_into("<H", payload, 12, len(files))
    pack_into("<I", payload, 41, len(payload))
    pack_into("<H", payload, 49, 1)
    directory = bytearray(6)
    pack_into("<HH", directory, 0, len(files), len(directory))
    return payload + directory + records


def ultimate_iso(path):
    def record(sector, size, name, flags=0):
        length = 33 + len(name) + (len(name) % 2 == 0)
        data = bytearray(length)
        data[0] = length
        pack_into("<I", data, 2, sector)
        pack_into(">I", data, 6, sector)
        pack_into("<I", data, 10, size)
        pack_into(">I", data, 14, size)
        data[25] = flags
        pack_into("<H", data, 28, 1)
        pack_into(">H", data, 30, 1)
        data[32] = len(name)
        data[33:33+len(name)] = name
        return data

    sector = 2048
    image = bytearray(21*sector)
    descriptor = 16*sector
    image[descriptor:descriptor+7] = b"\x01CD001\x01"
    image[descriptor+128:descriptor+132] = b"\x00\x08\x08\x00"
    terminal = 17*sector
    image[terminal:terminal+7] = b"\xffCD001\x01"
    root = record(18,sector,b"\x00",2)
    image[descriptor+156:descriptor+156+len(root)] = root
    listing = root + record(18,sector,b"\x01",2)
    archives = [
        ("XUSD.Z", ["USD.EXE","CWXGRAFX.BIN","CWXTITLE.BIN","LEVELS.CLL"]),
        ("WING.Z", ["WING.DLL","WINGDE.DLL","WINGDIB.DRV","WINGPAL.WND"]),
    ]
    for index, (archive, files) in enumerate(archives, start=19):
        packed = installer(files)
        listing.extend(record(index,len(packed),archive.encode("ascii")+b";1"))
        image[index*sector:index*sector+len(packed)] = packed
    image[18*sector:18*sector+len(listing)] = listing
    path.write_bytes(image)


with TemporaryDirectory(prefix="spin-guest-", dir=Path.cwd()) as work:
    work = Path(work)
    runtime = work / "runtime.zip"
    zip_entries(runtime, {
        "WINDOWS/WIN.COM": COM,
        "WINDOWS/PROGMAN.EXE": b"fixture",
        "WINDOWS/SYSTEM/SVGA256.DRV": b"fixture",
        "INIBACK/SYSTEM.INI": b"[boot]\r\n",
        "INIBACK/WIN.INI": b"[WinG]\r\n",
    })
    for mode, executable in [("ultimate", "USD.EXE"), ("clockwerx", "CLOCKWRX.EXE")]:
        if len(argv) > 2 and mode == "ultimate":
            continue
        game = work / (mode + ".zip")
        if len(argv) > 2:
            game = Path(argv[2]).resolve()
        else:
            zip_entries(game, {
                executable: b"fixture",
                "CWXGRAFX.BIN": b"fixture",
                "CWXTITLE.BIN": b"fixture",
                "LEVELS.CLL": b"fixture",
                "WING.DLL": b"fixture",
            })
        flags = [mode] if mode == "clockwerx" else []
        destination = work / mode
        run([argv[1], str(game), str(runtime), str(destination), *flags], check=True)
        with ZipFile(destination / "game.zip") as image:
            assert image.read("WINDOWS/WIN.COM") == COM
            assert b"C:\\SPINDOC\\" + executable.encode() in image.read("DOSBOX.BAT")
            assert "SPINDOC/" + executable in image.namelist()
            assert image.testzip() is None
    if len(argv) == 2:
        iso = work/"ultimate.iso"
        ultimate_iso(iso)
        direct = work/"ultimate-direct"
        run([argv[1],str(iso),str(runtime),str(direct)],check=True)
        with ZipFile(direct/"game.zip") as image:
            assert image.read("SPINDOC/USD.EXE")==b"AIAIAIAIAIAIA"
            assert image.read("WINDOWS/SYSTEM/WING.DLL")==b"AIAIAIAIAIAIA"
            assert image.testzip() is None
        before = (direct/"game.zip").read_bytes()
        run([argv[1],str(iso),"",str(direct)],check=True)
        assert (direct/"game.zip").read_bytes()==before
        truncated = work/"truncated.iso"
        truncated.write_bytes(iso.read_bytes()[:19*2048+100])
        invalid = run([argv[1],str(truncated),"",str(direct)],capture_output=True)
        assert invalid.returncode != 0
        assert (direct/"game.zip").read_bytes()==before
