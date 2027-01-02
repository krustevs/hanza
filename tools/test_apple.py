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
DIAG = ESP / "EFI/HANZA/diagnose.efi"
MESSAGE = b"Hanza kernel entered / Apple Silicon"
PROMPT = b"Enter: final checks and ExitBootServices   Esc: cancel"
NEXT = b"Enter: next page"
FINISH = b"Enter: finish"
WITNESS = rb"Witness ([0-9a-f]{16})"
UNSUPPORTED = (1 << 63) | 3
ABORTED = (1 << 63) | 21
SCENARIOS = 24  # Through CHANGED_PAD, indexed as in apple_parent.c.
RECHECKS = 2  # Pitch or padding changed after the smoke prompt.
REPORTS = SCENARIOS - RECHECKS  # The final diagnostic tests Esc.


def check(ok, detail):
    if not ok:
        raise SystemExit(detail)


def payload():
    fallback = ESP / "EFI/BOOT/BOOTAA64.EFI"
    files = {fallback, LOADER, KERNEL, DIAG}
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

    check(DIAG.read_bytes() == fallback.read_bytes() != LOADER.read_bytes(),
          "The fallback must be diagnostic only")
    linkage = (BUILD / "diagnose.efi.map").read_text()
    check("diagnose.obj" in linkage and not re.search(r"main\.obj|enter\.obj|enter_kernel|smoke_stop",
                                                      linkage), "Unsafe diagnostic linkage")
    objects = set(re.findall(r"(\S+\.obj)\s*$", linkage, re.M))
    check(objects == {f"{name}.obj" for name in
                      "diagnose image memory_map apple fdt layout preflight report".split()},
          f"Unexpected diagnostic objects: {objects}")
    for app in (DIAG, LOADER):
        pe = app.read_bytes()
        off = struct.unpack_from("<I", pe, 60)[0]
        signature, machine, count = struct.unpack_from("<4sHH", pe, off)
        opt = off + 24
        entry = struct.unpack_from("<I", pe, opt + 16)[0]
        table = opt + struct.unpack_from("<H", pe, off + 20)[0]
        check(pe[:2] == b"MZ" and signature == b"PE\0\0" and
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
    for path in (DIAG, LOADER, KERNEL):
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


def witness(request, data, name, negative):
    address = int(re.search(WITNESS, data)[1], 16)
    dump = BUILD / f"{name}-returns.bin"
    request("pmemsave", val=address, size=SCENARIOS * 2 * 56, filename=str(dump))
    records = list(struct.iter_unpack("<7Q", dump.read_bytes()))
    # Two slots per scenario, diagnosis first. No smoke launch for REPORT
    # and no diagnostic for the final post-confirmation mutations.
    expected = {0: UNSUPPORTED, 1: UNSUPPORTED} if negative else {
        **{i: UNSUPPORTED for i in range(2 * SCENARIOS) if i != 1 and (i < 2 * REPORTS or i % 2)},
        0: 0, 2 * REPORTS - 2: ABORTED, 2 * REPORTS - 1: ABORTED}
    for index, status in expected.items():
        # Actual StartImage status, EBS calls, outstanding page/pool/protocol
        # balances, post-return allocation with files closed and one read-only open.
        check(records[index] == (status, 0, 0, 0, 0, 1, 1),
              f"{name} scenario {index}: bad firmware return {records[index]}")


def boot(command, name, segment, offsets, disk, reject=None):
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
            deadline = time.monotonic() + 65
            pages = confirmed = 0
            while True:
                data = log.read_bytes()
                check(vm.poll() is None and time.monotonic() < deadline, f"Boot failed: {log}")
                if name == "fallback" and b"start failed: Unsupported" in data.split(FINISH)[-1] and pages:
                    break
                if re.search(WITNESS, data) and (reject or data.count(PROMPT) == RECHECKS + 2):
                    break
                if data.count(NEXT) + data.count(FINISH) > pages:
                    if not pages and devices:
                        request("screendump", filename=str(BUILD / f"{name}-diag.png"), format="png")
                    pages += 1
                    if data.count(b"Hanza diagnose.efi") == REPORTS:
                        request("send-key", keys=[{"type": "qcode", "data": "esc"}])
                    else:
                        vm.stdin.write(b"\r")
                        vm.stdin.flush()
                elif data.count(PROMPT) > confirmed:
                    check(confirmed < RECHECKS + 1, f"Unexpected smoke prompt: {log}")
                    if not confirmed:
                        request("send-key", keys=[{"type": "qcode", "data": "x"}])
                        time.sleep(0.35)
                        check(log.read_bytes() == data, "A non-Enter key advanced preflight")
                    request("send-key", keys=[{"type": "qcode", "data": "ret" if confirmed else "esc"}])
                    confirmed += 1
                time.sleep(0.15)
            el = 2 if name == "el2" else 1
            check(f"EL{el} MMU=on TTBR0=4 KiB CPU=PASS".encode() in data and MESSAGE not in data,
                  f"Bad CPU report: {log}")
            if name == "fallback":
                check(b"Hanza diagnose.efi" in data and b"NO-GO" in data and PROMPT not in data,
                      "Unmodified fallback must return without handoff")
            else:
                witness(request, data, name, reject)
            if reject:
                check(data.count(reject) >= 2 and PROMPT not in data and b"NO-GO" in data,
                      f"Missing diagnostic or smoke rejection: {log}")
            elif name != "fallback":
                for token in (b"PASS | virtual checks", b"DT memreserve", b"DT framebuffer", b"DT reserved-memory",
                              b"FDT absent", b"FDT invalid", b"FDT unsupported", b"FDT unreadable",
                              b"bounds/overflow=FAIL", b"X2R10G10B10 unsupported",
                              b"EFI reserved=FAIL", b"NO-GO: final checks failed"):
                    check(token in data, f"Missing {token!r}: {log}")
                pairs = data.split(b"Hanza diagnose.efi")[1:]
                reports = [r.split(b"Hanza load.efi")[0] for r in pairs]
                check(len(reports) == REPORTS and all(PROMPT not in r and b"never boots" in r
                                                       for r in reports), f"Unsafe report: {log}")
                for index, needles in {
                    0: [b"EFI reserved=PASS", b"mappings=PASS", b"reservation=PASS"],
                    2: [b"code=header.magic offset=0", b"reservation=SKIPPED"],
                    3: [b"code=header.size offset=4"],
                    4: [b"code=prop.length offset=54 hex depth=1"],
                    5: [b"code=header.compat offset=18"],
                    6: [b"stage=header EFI-RAM"],
                    8: [b"mode=FAIL bounds EFI reserved=SKIPPED"],
                    9: [b"mode=FAIL bitmask EFI reserved=PASS", b"mappings=SKIPPED mode"],
                    10: [b"wrong-type=1", b"mappings=SKIPPED EFI-coverage"],
                    11: [b"row vs 4*GOP=FAIL", b"reservation=FAIL"],
                    13: [b"DT virt=0 j615=1 t8122=1", b"/chosen simple=1 active=1",
                         b"row vs 4*GOP=PASS format=PASS", b"GOP/EFI hits=0",
                         b"gap=300000", b"EFI reserved=FAIL", b"mappings=SKIPPED mode",
                         b"reservation=SKIPPED"],
                    14: [b"FDT nonconforming", b"First prop.padding offset=ff hex depth=3",
                         b"nonzero padding bytes seen=1", b"DT virt=1", b"reservation=SKIPPED",
                         b"DT/GOP base=PASS size=PASS dimensions=PASS", b"EFI reserved=PASS",
                         b"mappings=SKIPPED virtual-profile"],
                    15: [b"stage=config.duplicate"],
                    16: [b"FDT valid", b"canonical17=0", b"reservation=FAIL"],
                    17: [b"FDT unreadable", b"stage=blob EFI-RAM", b"reservation=SKIPPED"],
                    18: [b"FDT nonconforming", b"DTSpec FAIL: nonzero padding bytes seen=4",
                         b"First prop.padding offset=77 hex depth=1", b"DT virt=0 j615=1 t8122=1",
                         b"apple-simple=1", b"DT FB 2880x1800 row bytes=11520 x2r10g10b10",
                         b"DT stride*height=13c6800 hex vs reg=equal", b"DT memreserve entries=2",
                         b"DT reserved-memory status=disabled no-map=1 reusable=0 reg-tuples=2",
                         b"DT reserved-memory status=okay no-map=0 reusable=1 reg-tuples=0",
                         b"bytes=300000 GOP=partial", b"bytes=13c6800 GOP=exact",
                         b"row vs 4*GOP=PASS format=PASS", b"mode=FAIL bitmask EFI reserved=FAIL",
                         b"mappings=SKIPPED mode", b"GOP/EFI hits=0 overlap=0 eligible=0",
                         b"GOP/EFI gap=13c6800 wrong-type=0 unsafe-attrs=0", b"reservation=SKIPPED"],
                    19: [b"FDT invalid", b"First prop.padding offset=77 hex depth=1",
                         b"code=token.missing-end offset=2c8 hex depth=0", b"GOP/EFI hits=0"],
                    20: [b"FDT nonconforming", b"First node.padding offset=4f hex depth=0",
                         b"DT virt=1", b"reservation=SKIPPED", b"EFI reserved=PASS",
                         b"mappings=SKIPPED virtual-profile"],
                }.items():
                    for needle in needles:
                        check(needle in reports[index], f"Scenario {index} missing {needle!r}: {log}")
                for index in (14, 18, 19, 20):
                    loader = pairs[index].partition(b"Hanza load.efi")[2]
                    check(b"NO-GO | returning" in loader and PROMPT not in loader and
                          b"never boots | NO-GO" in reports[index], f"Unsafe case {index}: {log}")
                check(all(s not in reports[19] for s in (b"DT virt=", b"DT FB ", b"DT memreserve",
                                                         b"DT/GOP", b"DT reserved-memory")),
                      f"Partial evidence after structural failure: {log}")
                check(confirmed == RECHECKS + 1 and data.count(FINISH) == REPORTS - 1 and
                      data.count(b"NO-GO: final checks failed") == RECHECKS and data.count(NEXT),
                      f"Missing confirmation or diagnostic page: {log}")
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
            result = "diagnostic fallback returned" if name == "fallback" else (
                reject.decode() if reject else f"{SCENARIOS + REPORTS - 1} returns, read-only opens, "
                "cancel, recheck, ELF, pixels and masked halt")
            print(f"PASS: QEMU EDK II {name}, EL{el}, {result}", flush=True)
        finally:
            if vm.poll() is None:
                vm.terminate()  # Only this disposable test child.


if __name__ == "__main__":
    segment, offsets = payload()
    command = sys.argv[1:]
    boot(command, "fallback", segment, offsets, DISK)
    with tempfile.TemporaryDirectory(dir=BUILD) as tmp:
        disk = Path(tmp) / "observed.img"
        shutil.copyfile(DISK, disk)
        subprocess.run(["mcopy", "-o", "-i", f"{disk}@@1048576", BUILD / "parent.efi",
                        "::/EFI/BOOT/BOOTAA64.EFI"], check=True)
        boot(command, "display", segment, offsets, disk)
        el2 = command.copy()
        el2[el2.index("-machine") + 1] = "virt,virtualization=on"
        el2[el2.index("-accel") + 1] = "tcg"
        el2[el2.index("-cpu") + 1] = "cortex-a72"
        boot(el2, "el2", segment, offsets, disk)
        boot(command, "no-gop", segment, offsets, disk, b"Apple Silicon requires GOP")
        wrong = Path(tmp) / "hanza.kernel"
        for name, bad in (("wrong-kernel", KERNEL.read_bytes().replace(MESSAGE, b"?" * len(MESSAGE))),
                          ("bad-elf", b"?" * 120)):
            wrong.write_bytes(bad)
            subprocess.run(["mcopy", "-o", "-i", f"{disk}@@1048576", wrong,
                            "::/EFI/HANZA/hanza.kernel"], check=True)
            boot(command, name, segment, offsets, disk, b"Cannot load hanza.kernel")
