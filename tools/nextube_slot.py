#!/usr/bin/env python3
"""Flash an app image into one OTA slot of a Rotrics Nextube and/or select
which slot boots - without touching the bootloader, partition table, the
other app slot or the filesystem.

Flash layout of the stock device (fw 1.2.1, 16 MB):
    0x009000  nvs       20 KB
    0x00e000  otadata    8 KB   <- which slot boots
    0x010000  app0     4.5 MB   <- stock firmware
    0x490000  app1     4.5 MB   <- free, used for this project's firmware
    0x910000  spiffs   6.9 MB   (LittleFS: themes, audio, config.json)

Examples:
    nextube_slot.py --port /dev/ttyUSB0 flash app1 firmware.bin   # write + boot app1
    nextube_slot.py --port /dev/ttyUSB0 boot app0                 # back to stock fw
    nextube_slot.py --port /dev/ttyUSB0 status

esptool is taken from the PlatformIO package directory, else from the Python
environment (pip install esptool), unless --esptool is given.
"""
import argparse
import binascii
import os
import struct
import subprocess
import sys
import tempfile

SLOTS = {"app0": 0x010000, "app1": 0x490000}
SLOT_SIZE = 0x480000
OTADATA = 0x00E000
OTADATA_SIZE = 0x2000
SECTOR = 0x1000


def default_esptool():
    pio = os.environ.get("PLATFORMIO_CORE_DIR", os.path.expanduser("~/.platformio"))
    p = os.path.join(pio, "packages", "tool-esptoolpy", "esptool.py")
    return p if os.path.exists(p) else None


def esptool(args, ns):
    base = [sys.executable, ns.esptool] if ns.esptool else [sys.executable, "-m", "esptool"]
    cmd = [*base, "--chip", "esp32", "--port", ns.port, "--baud", str(ns.baud), *args]
    print("+", " ".join(cmd), flush=True)
    subprocess.run(cmd, check=True)


def ota_entry(seq):
    """esp_ota_select_entry_t: seq, label[20], state, crc32(seq)."""
    crc = binascii.crc32(struct.pack("<I", seq), 0xFFFFFFFF) & 0xFFFFFFFF
    return struct.pack("<I", seq) + b"\xff" * 20 + struct.pack("<II", 0xFFFFFFFF, crc)


def otadata_image(slot):
    # The bootloader boots slot (seq - 1) % 2 of the valid entry with the
    # highest seq. Writing a single fresh entry and erasing the other sector
    # makes the result independent of whatever was there before.
    seq = 1 if slot == "app0" else 2
    img = bytearray(b"\xff" * OTADATA_SIZE)
    img[0:32] = ota_entry(seq)
    return bytes(img)


def parse_otadata(blob):
    best = None
    for sec in (0, SECTOR):
        seq = struct.unpack("<I", blob[sec:sec + 4])[0]
        crc = struct.unpack("<I", blob[sec + 28:sec + 32])[0]
        ok = seq not in (0, 0xFFFFFFFF) and \
            crc == binascii.crc32(struct.pack("<I", seq), 0xFFFFFFFF) & 0xFFFFFFFF
        if ok and (best is None or seq > best):
            best = seq
    return None if best is None else ("app0", "app1")[(best - 1) % 2]


def check_image(path):
    data = open(path, "rb").read()
    if len(data) > SLOT_SIZE:
        sys.exit(f"{path}: {len(data)} bytes does not fit into a {SLOT_SIZE} byte slot")
    if data[:1] != b"\xe9":
        sys.exit(f"{path}: not an ESP32 app image (magic byte != 0xE9)")
    return data


def cmd_flash(ns):
    check_image(ns.image)
    with tempfile.NamedTemporaryFile(suffix=".otadata.bin", delete=False) as f:
        f.write(otadata_image(ns.slot))
        ota = f.name
    try:
        args = ["write_flash", hex(SLOTS[ns.slot]), ns.image]
        if not ns.no_boot:
            args += [hex(OTADATA), ota]
        esptool(args, ns)
    finally:
        os.unlink(ota)


def cmd_boot(ns):
    with tempfile.NamedTemporaryFile(suffix=".otadata.bin", delete=False) as f:
        f.write(otadata_image(ns.slot))
        ota = f.name
    try:
        esptool(["write_flash", hex(OTADATA), ota], ns)
    finally:
        os.unlink(ota)


def cmd_status(ns):
    with tempfile.TemporaryDirectory() as d:
        out = os.path.join(d, "otadata.bin")
        esptool(["read_flash", hex(OTADATA), hex(OTADATA_SIZE), out], ns)
        slot = parse_otadata(open(out, "rb").read())
    print(f"boot slot: {slot or 'none valid -> bootloader falls back to app0'}")


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--port", default="/dev/ttyUSB0")
    ap.add_argument("--baud", type=int, default=921600)
    ap.add_argument("--esptool", default=default_esptool(),
                    help="path to esptool.py (default: PlatformIO's copy, else `python -m esptool`)")
    sub = ap.add_subparsers(dest="cmd", required=True)
    f = sub.add_parser("flash", help="write an app image into a slot (and boot it)")
    f.add_argument("slot", choices=SLOTS)
    f.add_argument("image")
    f.add_argument("--no-boot", action="store_true", help="only write, keep current boot slot")
    b = sub.add_parser("boot", help="select the slot that boots")
    b.add_argument("slot", choices=SLOTS)
    sub.add_parser("status", help="show the selected boot slot")
    ns = ap.parse_args()
    if not ns.esptool:
        import importlib.util
        if importlib.util.find_spec("esptool") is None:
            sys.exit("esptool not found: pip install esptool, or pass --esptool")
    try:
        {"flash": cmd_flash, "boot": cmd_boot, "status": cmd_status}[ns.cmd](ns)
    except subprocess.CalledProcessError as e:
        sys.exit(f"esptool failed (exit code {e.returncode}); see its output above")


if __name__ == "__main__":
    main()
