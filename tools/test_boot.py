"""Exercise the real loader, kernel serial I/O and guest poweroff in QEMU."""

import json
from pathlib import Path
import re
import shutil
import socket
import struct
import subprocess
import sys
import tempfile
import time


TARGETS = {"arm64": "ARM64", "x86_64": "x86-64"}
ENTRY = b"Hanza kernel entered\r\n"
PROMPT = b"Press Enter to shut down.\r\n"
CONTEXT_FAILURE = b"Context self-test failed steps=4\r\n"
CONTINUED = b"SYNC continued registers=ok stack=ok flags=ok masked=ok\r\n"
HEX = rb"(0x[0-9a-f]+)"
HVMM = re.compile(
    rb"HVMM previous=" + HEX + rb" root=" + HEX + rb" active=" + HEX +
    rb" image=" + HEX + rb" bitmap=" + HEX +
    rb"\r\nHVMM va=" + HEX + rb" alias=" + HEX + rb" pa=" + HEX + rb" read=" + HEX +
    rb"\r\nHVMM remap_pa=" + HEX + rb" read=" + HEX +
    rb" original=intact readonly=ok unmap=absent restored=(\d+)\r\n"
)
IRQ = re.compile(
    rb"IRQ source=(\S+) reference_hz=(\d+) reload=(\d+) masked_ticks=(\d+) masked_irqs=0\r\n"
    rb"((?:IRQ tick=[^\r\n]+\r\n){8})"
    rb"IRQ stopped_ticks=(\d+) stopped_irqs=0 spurious=0 registers=ok stack=ok flags=ok masked=ok\r\n"
)
TICK = re.compile(rb"IRQ tick=(\d+) id=(\d+) elapsed=(\d+) progress=(\d+) pc=" + HEX +
                  rb" sp=" + HEX + rb" status=" + HEX)
CONTEXT = re.compile(rb"CTX (boot|A|B) record=" + HEX + rb" pc=" + HEX + rb" sp=" + HEX +
                     rb" local=" + HEX + rb" seed=" + HEX)
ORDER = re.compile(rb"CTX order=ABABABAB boot=returned registers=ok canaries=ok "
                   rb"masked=ok timer=off free=(\d+)")
REPORT = re.compile(
    rb"PMM usable_KiB=(\d+) ranges=(\d+) reserved_ranges=(\d+) block_bytes=(\d+) free=(\d+)\r\n"
    rb"PMM allocated=(0x[0-9a-f]+) (0x[0-9a-f]+) (0x[0-9a-f]+) free=(\d+)\r\n"
    rb"PMM reused=(0x[0-9a-f]+) unaligned=reject double_free=reject\r\n"
    rb"PMM exhausted=reject reserved=ok restored=(\d+)\r\n"
    rb"(?:SYNC [^\r\n]+\r\n){8}" + re.escape(CONTINUED)
    + HVMM.pattern + rb"((?:IRQ [^\r\n]+\r\n){10})(?:CTX [^\r\n]+\r\n){4}" + re.escape(PROMPT)
)


def symbols(kernel):
    # ld.lld's map gives symbol offsets within the position-independent ELF.
    lines = kernel.with_suffix(".kernel.map").read_text().splitlines()
    return {row[-1]: int(row[0], 16) for row in map(str.split, lines)
            if len(row) == 5 and row[0] != "VMA"}


def check_sync(arch, kernel, base, output, va, alias, root=None, fatal=None):
    arm = arch == "arm64"
    offsets = symbols(kernel)
    trap = "breakpoint_site" if arm else "breakpoint_resume"
    if offsets["breakpoint_resume"] - offsets["breakpoint_site"] != (4 if arm else 1):
        raise SystemExit("Incorrect breakpoint instruction length")
    fault = "DATA ABORT" if arm else "PAGE FAULT"
    read = (fault + " - UNMAPPED READ", "probe_absent", 0x25 if arm else 14,
            0x96000007 if arm else 0)
    write = (fault + " - WRITE DENIED", "probe_readonly", 0x25 if arm else 14,
             0x9600004f if arm else 3)
    brk = ("BRK", trap, 0x3c, 0xf2000009) if arm else ("INT3", trap, 3, None)
    expected = [(read, va), (read, alias), (write, alias + 0x800), (read, va),
                (read, alias), (read, va), (read, alias), (brk, None)]
    lines = [s[5:] for s in output.split(b"\r\n") if s.startswith(b"SYNC ")]
    if not lines or lines.pop() != CONTINUED[5:-2]:
        raise SystemExit("Missing post-return register and stack check")
    if fatal is not None:
        expected.append((read, va) if fatal == "display" else (brk, None))
        lines.append(output.split(b"HANZA ACCIDENT\r\n")[-1].split(b"\r\n")[0])
    if len(lines) != len(expected):
        raise SystemExit(f"Incorrect number of exceptions: {lines}")
    for line, ((reason, name, code, detail), address) in zip(lines, expected):
        prefix = f"{TARGETS[arch]} {reason} code={code:#x}"
        if detail is not None:
            prefix += f" detail={detail:#x}"
        prefix += f" pc={base + offsets[name]:#x}"
        if address is not None:
            prefix += f" address={address:#x}"
        match = re.fullmatch(re.escape(prefix.encode()) + rb" sp=" + HEX + rb" status=" + HEX, line)
        if not match:
            raise SystemExit(f"Expected {prefix} with SP and status, got {line!r}")
        sp, status = (int(v, 16) for v in match.groups())
        if name == trap and ((arm and status >> 28 & 15 != 6) or
                             (not arm and (status & 0x401 != 0x401 or sp % 16 != 8))):
            raise SystemExit(f"Incorrect breakpoint flags or SP: {line!r}")
        if root and not root - 16384 <= sp < root:
            raise SystemExit(f"Exception outside the kernel stack: {line!r}")
        if (arm and (sp % 16 or status & 0x3df != 0x3c5)) or (not arm and status & 0x200):
            raise SystemExit(f"Incorrect saved state: {line!r}")
    return offsets


def check_irq(arch, offsets, base, root, report):
    arm = arch == "arm64"
    match = IRQ.fullmatch(report)
    if not match:
        raise SystemExit(f"Invalid IRQ report: {report!r}")
    source, hz, reload, masked, samples, stopped = match.groups()
    hz, reload, masked, stopped = map(int, (hz, reload, masked, stopped))
    if arm:
        valid = source in (b"GICv2/CNTV", b"GICv3/CNTV") and reload == hz // 100
    else:
        valid = source == b"xAPIC/PM" and hz == 3579545
    if not valid or not reload or min(masked, stopped) < 2 * hz // 100:
        raise SystemExit(f"Incorrect clock or quiet windows: {report!r}")

    previous, work = 0, -1
    for i, line in enumerate(samples.splitlines(), 1):
        tick = TICK.fullmatch(line)
        if not tick:
            raise SystemExit(f"Malformed tick: {line!r}")
        n, irq, elapsed, progress, pc, sp, status = (int(v, 0) for v in tick.groups())
        if (n != i or irq != (27 if arm else 64) or progress <= work or
                not base + offsets["irq_begin"] <= pc < base + offsets["irq_end"] or
                not root - 16384 <= sp < root or
                (arm and (sp % 16 or status & 0xf00003df != 0x60000345)) or
                (not arm and (sp % 8 or status & 0x601 != 0x601))):
            raise SystemExit(f"Wrong IRQ or interrupted context: {line!r}")
        # Scheduling can delay delivery, especially on TCG. Bound cumulative
        # rate rather than insisting on evenly spaced host timestamps.
        if not previous < elapsed <= hz or elapsed * 400 < 3 * n * hz:
            raise SystemExit(f"IRQ timing outside bounds: {line!r}")
        previous, work = elapsed, progress
    print(f"PASS: {source.decode()} 8 IRQs in {1000 * previous / hz:.2f} ms, "
          "interrupted work, masked expiry and stopped timer")


def check_memory(log, loader, mib):
    output = log.read_bytes()
    prefix = loader + b"hanza.kernel loaded\r\n" + ENTRY
    _, found, report = output.partition(prefix)
    match = REPORT.fullmatch(report)
    if not found or not match:
        raise SystemExit(f"Missing or malformed kernel report. See {log}")
    (kib, ranges, reserved, block, total, a, b, c, left, reused, restored,
     previous, root, active, image, bitmap, va, alias, first, value, second, other, final) = (
        int(value, 0) for value in match.groups()[:-1]
    )
    if not (
        0 < ranges <= total and reserved > 0 and block == 4096
        and mib * 512 < kib <= mib * 1024 and kib * 1024 == total * block
        and a < b < c < 2**64 and all(addr % block == 0 for addr in (a, b, c))
        and left == total - 3 and reused == b and restored == total == final
        and previous != root == active and root and root % block == 0
        and first == a and second == b and len({va, alias, first, second, root, image, bitmap}) == 7
        and va % block == alias % block == 0 and 0 < va < alias < 2**47
        and value == 0x48414e5a41303031 and other == 0x48414e5a41303032
    ):
        raise SystemExit(f"Inconsistent memory accounting. See {log}")
    offsets = check_sync(log.parent.name, log.parent / "esp/EFI/HANZA/hanza.kernel",
                         image, report, va, alias, root)
    check_irq(log.parent.name, offsets, image, root, match.groups()[-1])
    return total


def monitor(stream):
    def receive():
        while True:
            reply = json.loads(stream.readline())
            if "event" not in reply:
                return reply

    def request(command, **args):
        payload = {"execute": command, "arguments": args}
        stream.write(json.dumps(payload).encode() + b"\n")
        stream.flush()
        reply = receive()
        if "return" not in reply:
            raise SystemExit(f"Monitor {command} failed: {reply}")
        return reply["return"]

    if "QMP" not in receive():
        raise SystemExit("Missing QEMU monitor greeting")
    request("qmp_capabilities")
    return request


def check_context(log, root, image, total, memory, leaf, tables):
    """Cross-check the report against the linked PCs and live guest RAM."""
    offsets = symbols(log.parent / "esp/EFI/HANZA/hanza.kernel")
    lines = [line for line in log.read_bytes().splitlines() if line.startswith(b"CTX ")]
    if len(lines) != 4 or not (end := ORDER.fullmatch(lines[-1])) or int(end[1]) != total:
        raise SystemExit(f"Wrong context order or PMM count. See {log}")
    arm = log.parent.name == "arm64"
    count = 11 if arm else 6
    boot = root - 16384
    stack_pages = []
    records, pcs = [], set()
    for i, name in enumerate((b"boot", b"A", b"B")):
        match = CONTEXT.fullmatch(lines[i])
        if not match or match[1] != name:
            raise SystemExit(f"Malformed context: {lines[i]!r}")
        record, pc, sp, local, seed = (int(x, 16) for x in match.groups()[1:])
        expected = 0xace0000000000000 + (i << 48) + ((4 if i else 0) << 32) + i
        resume = image + offsets["resume_" + name.decode().lower()]
        if (record % 8 or not boot <= record <= root - (count + 2) * 8 or
                pc != resume or sp % 16 or local % 8 or seed != expected):
            raise SystemExit(f"Bad saved context: {lines[i]!r}")
        words = struct.unpack_from(f"<{count + 2}Q", memory, record - boot)
        if words != (sp, pc, *range(seed, seed + count)):
            raise SystemExit(f"Incorrect saved register set for {name!r}. See {log}")
        records.append(record)
        pcs.add(pc)
        if not i:
            if not boot <= sp < local < root:
                raise SystemExit(f"Invalid boot return frame. See {log}")
            continue  # The boot probe has already popped its frame.
        page = sp & ~4095
        if (not root + 2 * 4096 <= page < boot + len(memory) or page in tables or
                not page + 16 <= sp < sp + 16 <= local <= page + 4096 - 24):
            raise SystemExit(f"Wrong stack bounds or table overlap: {lines[i]!r}")
        stack_pages.append(page)
        flags = (3 | 3 << 8 | 1 << 10 | 3 << 53) if arm else (3 | 1 << 63)
        if (leaf(page) & ~(0 if arm else 0x60)) != page | flags:
            raise SystemExit(f"Stack is not identity mapped RW/NX: {page:#x}")
        guard = 0xcafe5afeabbac000 + i
        for address, value in ((page, guard), (page + 4088, guard ^ (2**64 - 1)),
                               (sp, sp), (sp + 8, seed), (local, seed)):
            if struct.unpack_from("<Q", memory, address - boot)[0] != value:
                raise SystemExit(f"Damaged {name!r} stack at {address:#x}. See {log}")
    stride = (count + 2) * 8
    if (len(pcs) != 3 or records != [records[0] + i * stride for i in range(3)] or
            stack_pages[1] != stack_pages[0] + 4096):
        raise SystemExit(f"Incorrect context layout or duplicate continuation. See {log}")
    print(f"PASS: QMP ABABABAB, stacks {stack_pages[0]:#x}/{stack_pages[1]:#x} RW/NX, "
          f"locals, canaries, three continuations and {count} saved GPRs each")


def check_physical(channel, log):
    """Read guest physical memory independently while the guest waits for Enter."""
    match = HVMM.search(log.read_bytes())
    if not match:
        raise SystemExit(f"Missing HVMM report. See {log}")
    (_, root, _, image, bitmap, va, alias, first, value, second, other, total) = (
        int(v, 0) for v in match.groups()
    )
    build = log.parent
    kernel = (build / "esp/EFI/HANZA/hanza.kernel").read_bytes()
    length = int.from_bytes(kernel[96:104], "little")  # Single ELF64 p_filesz.
    channel.settimeout(5)
    with channel.makefile("rwb") as stream, tempfile.TemporaryDirectory(dir=build) as tmp:
        request = monitor(stream)

        def read(pa, size):
            dump = Path(tmp) / "physical.bin"
            request("pmemsave", val=pa, size=size, filename=str(dump))
            data = dump.read_bytes()
            if len(data) != size:
                raise SystemExit(f"Short physical read at {pa:#x}")
            return data

        # No more allocations after the probe returns its two frames.
        observed = [int.from_bytes(read(pa + 0x800, 8), "little") for pa in (first, second)]
        if observed != [value, other]:
            raise SystemExit(f"Wrong physical contents {observed}. See {log}")
        if read(image, length) != kernel[:length] or any(read(bitmap, (total + 7) // 8)):
            raise SystemExit(f"Changed kernel image or busy PMM bits. See {log}")
        memory = read(root - 16384, 16384 + 32 * 4096)
        pool = memory[16384:]

    def leaf(address):
        table = root
        for shift in (39, 30, 21, 12):
            offset = table - root + ((address >> shift) & 511) * 8
            entry = int.from_bytes(pool[offset:offset + 8], "little")
            if shift == 12:
                return entry
            table = entry & 0x0000fffffffff000
            if not (entry & 1 and root < table < root + len(pool)):
                raise SystemExit(f"Invalid HVMM table path. See {log}")

    # In a headless boot the only device pages are the UART (on virt)
    # and the exact controller registers for the interface in use.
    arm = build.name == "arm64"
    devices = {0xfee00000, 0xfec00000}
    if arm:
        v3 = b"IRQ source=GICv3/" in log.read_bytes()
        devices = {0x9000000, 0x8000000} | ({0x80a0000, 0x80b0000} if v3 else {0x8010000})

    tables = set()

    def device_pages(table, shift, prefix):
        tables.add(table)
        start = table - root
        for i in range(512):
            offset = start + 8 * i
            entry = int.from_bytes(pool[offset:offset + 8], "little")
            if not entry:
                continue
            va = prefix | (i << shift)
            pa = entry & 0x0000fffffffff000
            if shift > 12:
                if not (entry & 1 and root < pa < root + len(pool)):
                    raise SystemExit(f"Invalid intermediate table. See {log}")
                yield from device_pages(pa, shift - 9, va)
            elif va in devices or (entry & (0x1c if arm else 0x98)):
                flags = (3 | 4 | 1024 | 3 << 53) if arm else (3 | 0x18 | 1 << 63)
                if (entry & ~(0 if arm else 0x60)) != va | flags:
                    raise SystemExit(f"Wrong device mapping at {va:#x}. See {log}")
                yield va

    if set(device_pages(root, 39, 0)) != devices:
        raise SystemExit(f"Unexpected device page set. See {log}")
    check_context(log, root, image, total, memory, leaf, tables)
    if leaf(va) or leaf(alias):
        raise SystemExit(f"HVMM leaf still present. See {log}")
    info = root - 5 * 4096
    for address in (image, bitmap, root, info, root + 4096, *range(root - 16384, root, 4096)):
        entry = leaf(address)
        if not (entry & 1) or entry & 0x0000fffffffff000 != address & ~4095:
            raise SystemExit(f"Lost identity mapping at {address:#x}. See {log}")
        if build.name == "arm64":
            writable, nx = not (entry & (1 << 7)), bool(entry & (1 << 53))
        else:
            writable, nx = bool(entry & 2), bool(entry & (1 << 63))
        if writable != (address not in (image, info)) or nx != (address != image):
            raise SystemExit(f"Incorrect write/execute permissions at {address:#x}. See {log}")
    print(f"PASS: QEMU physical {first + 0x800:#x}={observed[0]:#x}, "
          f"{second + 0x800:#x}={observed[1]:#x}, both leaves clear, "
          "kernel intact, bitmap clear, RX/RO-NX/RW-NX")


def boot(command, image, log, expected, *, reject=False):
    drive = f"if=virtio,readonly=on,format=raw,file={image}"
    # Preserve independent CPU evidence on TCG. QEMU's diagnostic text
    # format is version-specific, so the assertions use the saved guest PCs.
    if not reject and "tcg" in command:
        command = [*command, "-d", "int", "-D", str(log.with_suffix(".int.log"))]
    host, guest = socket.socketpair()
    monitor = ["-chardev", f"socket,id=verify,fd={guest.fileno()}",
               "-mon", "chardev=verify,mode=control"]
    with host, guest, log.open("wb") as output, subprocess.Popen(
        [*command, "-drive", drive, "-serial", "stdio", *monitor],
        pass_fds=(guest.fileno(),),
        stdin=subprocess.PIPE, stdout=output, stderr=subprocess.STDOUT
    ) as vm:
        guest.close()
        try:
            deadline = time.monotonic() + 30
            while expected not in log.read_bytes():
                if vm.poll() is not None:
                    raise SystemExit(f"QEMU exited before the expected message. See {log}")
                if time.monotonic() >= deadline:
                    raise SystemExit(f"Timed out waiting for {expected!r}. See {log}")
                time.sleep(0.1)

            if reject:
                if ENTRY in log.read_bytes() or b"hanza.kernel loaded" in log.read_bytes():
                    raise SystemExit(f"Invalid kernel accepted. See {log}")
                # This disposable guest has returned to the firmware boot manager.
                return

            if expected == CONTEXT_FAILURE:
                data = log.read_bytes()
                if (ENTRY not in data or CONTINUED not in data or PROMPT in data or
                        b"CTX " in data or vm.wait(timeout=10) != 0):
                    raise SystemExit(f"Incorrect context failure path. See {log}")
                return

            check_physical(host, log)
            vm.stdin.write(b"x")
            vm.stdin.flush()
            time.sleep(1)
            if vm.poll() is not None or not log.read_bytes().endswith(expected):
                raise SystemExit(f"Kernel prompt did not stay visible. See {log}")
            vm.stdin.write(b"\r")
            vm.stdin.flush()
            if vm.wait(timeout=10) != 0:
                raise SystemExit(f"QEMU failed during shutdown. See {log}")
        except (BrokenPipeError, subprocess.TimeoutExpired) as error:
            raise SystemExit(f"Kernel shutdown failed. See {log}") from error
        finally:
            if vm.poll() is None:
                vm.terminate()


def main(arch, command):
    target = TARGETS[arch]
    build = Path("build") / arch
    image = build / "hanza.img"
    loader = f"Hanza load.efi ({target})\r\n".encode("ascii")
    previous = 0
    for mib in (256, 512):
        log = build / ("test-serial.log" if mib == 512 else f"test-serial-{mib}.log")
        guest = [*command, "-m", f"{mib}M"]
        boot(guest, image, log, PROMPT)
        total = check_memory(log, loader, mib)
        if total <= previous:
            raise SystemExit(f"More guest RAM did not increase the free block count. See {log}")
        previous = total
        print(f"PASS: {target} {mib} MiB, boot, {total} blocks, PMM, HVMM, 7 faults, "
              "breakpoint, registers/stack/flags/masks, serial input and shutdown")

    # Keep the real ELF and program headers, truncate the declared segment.
    with tempfile.TemporaryDirectory(dir=build) as work:
        broken = Path(work) / "bad.img"
        shutil.copyfile(image, broken)
        kernel = Path("EFI/HANZA/hanza.kernel")
        truncated = Path(work) / kernel.name
        truncated.write_bytes((build / "esp" / kernel).read_bytes()[:120])
        subprocess.run(["mcopy", "-o", "-i", f"{broken}@@1048576", truncated, f"::/{kernel}"],
                       check=True, timeout=30)
        boot(guest, broken, build / "test-reject.log",
             loader + b"Cannot load hanza.kernel\r\n", reject=True)
        print(f"PASS: {target} load.efi rejected a truncated hanza.kernel")

        # Reuse only the disposable disk. B flips the high bit of a saved
        # register on the second round. A must fail before its third turn.
        fault = build / "context-fault/hanza.kernel"
        subprocess.run(["mcopy", "-o", "-i", f"{broken}@@1048576", fault, f"::/{kernel}"],
                       check=True, timeout=30)
        boot(guest, broken, build / "context-fault/serial.log", CONTEXT_FAILURE)
        print(f"PASS: {target} damaged register detected after ABAB, guest powered off")


if __name__ == "__main__":
    main(sys.argv[1], sys.argv[2:])
