"""Check the standalone payload and its actual EDK II handoff, without Apple hardware."""

from pathlib import Path
import re
import shutil
import socket
import struct
import subprocess
import sys
import tempfile
import time

from test_boot import monitor

BUILD = Path("build/apple-silicon")
DISK = BUILD / "hanza.img"
ESP = BUILD / "esp"
KERNEL = ESP / "EFI/HANZA/hanza.kernel"
LOADER = ESP / "EFI/HANZA/load.efi"
MESSAGE = b"Hanza kernel entered / Apple Silicon"
PROMPT = b"Press Enter for final checks and ExitBootServices."


def check(ok, detail):
    if not ok:
        raise SystemExit(detail)


def payload():
    fallback = ESP / "EFI/BOOT/BOOTAA64.EFI"
    files = {fallback, LOADER, KERNEL}
    check({p for p in ESP.rglob("*") if p.is_file()} == files, "Unexpected ESP tree")
    with DISK.open("rb") as image:
        mbr = image.read(512)
        image.seek(1048576)
        bpb = image.read(512)
    check(mbr[450] == 0xef and struct.unpack_from("<I", mbr, 454)[0] == 2048 and
          mbr[510:] == bpb[510:] == b"\x55\xaa" and bpb[82:90] == b"FAT32   ",
          "Expected an MBR FAT32 ESP at 1 MiB")
    fat = f"{DISK}@@1048576"
    listing = subprocess.check_output(["mdir", "-i", fat, "-b", "-s", "::/"]).decode()
    check({line for line in listing.splitlines() if not line.endswith("/")} ==
          {f"::/{p.relative_to(ESP)}" for p in files}, "Unexpected FAT contents")
    for p in files:
        copy = subprocess.check_output(["mtype", "-i", fat, f"::/{p.relative_to(ESP)}"])
        check(copy == p.read_bytes(), f"Incorrect payload on FAT: {p}")

    pe = LOADER.read_bytes()
    off = struct.unpack_from("<I", pe, 60)[0]
    signature, machine, count = struct.unpack_from("<4sHH", pe, off)
    opt = off + 24
    entry = struct.unpack_from("<I", pe, opt + 16)[0]
    table = opt + struct.unpack_from("<H", pe, off + 20)[0]
    check(pe == fallback.read_bytes() and pe[:2] == b"MZ" and signature == b"PE\0\0" and
          machine == 0xaa64 and pe[opt:opt + 2] == b"\x0b\x02" and
          pe[opt + 68:opt + 70] == b"\x0a\0", "Expected PE32+ AArch64 EFI application")
    for i in range(count):
        size, rva, raw, start, flags = struct.unpack_from("<IIII12xI", pe, table + i * 40 + 8)
        if flags & 0x20000000 and rva <= entry < rva + min(size, raw) and start + raw <= len(pe):
            break
    else:
        raise SystemExit("EFI entry is outside executable code")
    check(MESSAGE not in pe and MESSAGE.decode().encode("utf-16-le") not in pe,
          "Kernel marker leaked into EFI")

    elf = KERNEL.read_bytes()
    offsets = {row[4]: int(row[0], 16) for row in
               map(str.split, (BUILD / "kernel.map").read_text().splitlines()) if len(row) == 5}
    kind, arch, version, pc, phoff = struct.unpack_from("<HHIQQ", elf, 16)
    segment = struct.unpack_from("<IIQQQQQQ", elf, 64)
    length = segment[5]
    check(elf[:7] == b"\x7fELF\x02\x01\x01" and (kind, arch, version, phoff) == (3, 183, 1, 64)
          and struct.unpack_from("<HHH", elf, 52) == (64, 56, 1) and
          segment == (1, 5, 0, 0, 0, length, length, 4096) and
          120 <= pc == offsets["kernel_entry"] < length <= len(elf) and pc % 4 == 0 and
          MESSAGE in elf[:length], "Invalid kernel segment or entry")
    objects = set(re.findall(r"([^ /]+\.o):", (BUILD / "kernel.map").read_text()))
    check(objects == {"apple.o", "display.o"}, f"Unexpected kernel objects: {objects}")
    for path in (LOADER, KERNEL):
        code = subprocess.check_output([shutil.which("llvm-objdump") or "objdump",
                                        "-d", path], text=True)
        check(not re.search(r"\b(hvc|smc|daifclr|icc_\w+|cnt\w+_el\d|"
                            r"serial_\w+|irq_\w+|power_off|wait_second|"
                            r"0x0?(?:9000000|80[01ab]0000))\b", code, re.I),
              f"Unexpected platform instructions in {path}")
    print(f"PASS: EFI files on FAT32, PE entry {entry:#x}, ELF entry {pc:#x}, isolated smoke path")
    return elf[:length], offsets


def screen(request, name, segment, offsets):
    request("screendump", filename=str(BUILD / f"{name}-kernel.png"), format="png")
    raw = BUILD / f"{name}.ppm"
    request("screendump", filename=str(raw), format="ppm")
    header, dimensions, limit, pixels = raw.read_bytes().split(b"\n", 3)
    raw.unlink()
    width, height = map(int, dimensions.split())
    scale = min(width // (8 * len(MESSAGE)), height // 20)
    left = (width - (6 * len(MESSAGE) - 1) * scale) // 2
    check(header == b"P6" and limit == b"255" and scale, "Invalid screendump")
    expected = bytearray(width * height * 3)

    def square(x, y, side, gray):
        row = bytes([gray]) * (3 * side)
        for line in range(y, y + side):
            index = 3 * (line * width + x)
            expected[index:index + len(row)] = row

    # Compare against the original optional grid, independent of the packed ELF data.
    source = Path("local-display/sprite.txt")
    above = 0
    if source.is_file():
        grid = source.read_text(encoding="ascii").splitlines()
        palette = (0, 0x40, 0xba, 0x75, 0xff)
        art = min(width // (3 * len(grid[0])), height // (3 * len(grid)))
        above = len(grid) * art + height // 14
        x0 = (width - len(grid[0]) * art) // 2
        y0 = (height - above - 7 * scale) // 2
        for y, row in enumerate(grid):
            for x, cell in enumerate(row):
                if cell != "0":
                    square(x0 + x * art, y0 + y * art, art, palette[int(cell)])

    top = (height - above - 7 * scale) // 2 + above
    for i, letter in enumerate(MESSAGE):
        pos = offsets["glyphs"] + letter * 7
        rows = segment[pos:pos + 7]
        check(letter == 32 or any(rows), f"Missing glyph {chr(letter)}")
        for y, row in enumerate(rows):
            for x in range(5):
                if row & (16 >> x):
                    square(left + (6 * i + x) * scale, top + y * scale, scale, 255)
    check(pixels == expected, "Virtual screen does not match the expected kernel display")


def boot(command, name, segment, offsets, disk=DISK, reject=None):
    log = BUILD / f"{name}.log"
    devices = [] if name == "no-gop" else ["-device", "ramfb", "-device", "qemu-xhci",
                                           "-device", "usb-kbd"]
    host, guest = socket.socketpair()
    host.settimeout(10)
    with host, guest, host.makefile("rwb") as stream, log.open("wb") as output, subprocess.Popen(
        [*command, *devices, "-m", "512M", "-no-reboot", "-serial", "stdio",
         "-drive", f"if=virtio,readonly=on,format=raw,file={disk}",
         "-chardev", f"socket,id=check,fd={guest.fileno()}", "-mon", "chardev=check,mode=control"],
        pass_fds=(guest.fileno(),), stdin=subprocess.PIPE, stdout=output, stderr=subprocess.STDOUT
    ) as vm:
        guest.close()
        try:
            request = monitor(stream)
            deadline = time.monotonic() + 35
            while (reject or PROMPT) not in (data := log.read_bytes()):
                check(vm.poll() is None and time.monotonic() < deadline, f"Boot failed: {log}")
                time.sleep(0.1)
            match = re.search(rb"Apple Silicon EFI preflight - EL([12]), 4 KiB", data)
            check(match and MESSAGE not in data, f"Bad EFI preflight: {log}")
            el = int(match[1])
            if reject:
                check(PROMPT not in data, f"Unexpected handoff prompt: {log}")
            else:
                check(name != "el2" or el == 2, "Expected an EL2 test")
                request("screendump", filename=str(BUILD / f"{name}-efi.png"), format="png")
                request("send-key", keys=[{"type": "qcode", "data": "ret"}])
                for delay in (1, 0.5):
                    time.sleep(delay)
                    regs = request("human-monitor-command", **{"command-line": "info registers"})
                    (BUILD / f"{name}-registers.log").write_text(regs)
                    pc, state = (int(re.search(rf"\b{k}=([0-9a-fA-F]+)", regs)[1], 16)
                                 for k in ("PC", "PSTATE"))
                    base = (pc - offsets["smoke_halt"]) & ~4095
                    check(pc - base in (offsets["smoke_halt"], offsets["smoke_halt"] + 4) and
                          state & 0x3df == (0x3c1 | el << 2) and request("query-status")["running"]
                          and log.read_bytes() == data, f"Expected masked WFI in kernel: {log}")
                dump = BUILD / f"{name}-segment.bin"
                request("pmemsave", val=base, size=len(segment), filename=str(dump))
                check(dump.read_bytes() == segment, "Guest PC does not belong to the loaded ELF")
                screen(request, name, segment, offsets)
            request("quit")
            check(vm.wait(timeout=10) == 0, "QEMU quit failed")
            result = reject.decode() if reject else "ELF in RAM, full framebuffer, masked halt"
            print(f"PASS: QEMU EDK II {name}, EL{el}, {result}")
        finally:
            if vm.poll() is None:
                vm.terminate()  # Only this disposable test child.


if __name__ == "__main__":
    segment, offsets = payload()
    command = sys.argv[1:]
    boot(command, "display", segment, offsets)
    el2 = command.copy()
    el2[el2.index("-machine") + 1] = "virt,virtualization=on"
    el2[el2.index("-accel") + 1] = "tcg"
    el2[el2.index("-cpu") + 1] = "cortex-a72"
    boot(el2, "el2", segment, offsets)
    boot(command, "no-gop", segment, offsets, reject=b"Apple Silicon requires GOP")
    with tempfile.TemporaryDirectory(dir=BUILD) as tmp:
        disk = Path(tmp) / "wrong.img"
        shutil.copyfile(DISK, disk)
        wrong = Path(tmp) / "hanza.kernel"
        wrong.write_bytes(KERNEL.read_bytes().replace(MESSAGE, b"?" * len(MESSAGE)))
        subprocess.run(["mcopy", "-o", "-i", f"{disk}@@1048576", wrong,
                        "::/EFI/HANZA/hanza.kernel"], check=True)
        boot(command, "wrong-kernel", segment, offsets, disk, b"Cannot load hanza.kernel")
