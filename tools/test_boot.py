"""Exercise the real loader, kernel serial I/O and guest poweroff in QEMU."""

import json
from pathlib import Path
import re
import shutil
import socket
import subprocess
import sys
import tempfile
import time


TARGETS = {"arm64": "ARM64", "x86_64": "x86-64"}
ENTRY = b"Hanza kernel entered\r\n"
PROMPT = b"Press Enter to shut down.\r\n"
HEX = rb"(0x[0-9a-f]+)"
HVMM = re.compile(
    rb"HVMM previous=" + HEX + rb" root=" + HEX + rb" active=" + HEX +
    rb" image=" + HEX + rb" bitmap=" + HEX +
    rb"\r\nHVMM va=" + HEX + rb" alias=" + HEX + rb" pa=" + HEX + rb" read=" + HEX +
    rb"\r\nHVMM remap_pa=" + HEX + rb" read=" + HEX +
    rb" original=intact readonly=ok unmap=absent restored=(\d+)\r\n"
)
REPORT = re.compile(
    rb"PMM usable_KiB=(\d+) ranges=(\d+) reserved_ranges=(\d+) block_bytes=(\d+) free=(\d+)\r\n"
    rb"PMM allocated=(0x[0-9a-f]+) (0x[0-9a-f]+) (0x[0-9a-f]+) free=(\d+)\r\n"
    rb"PMM reused=(0x[0-9a-f]+) unaligned=reject double_free=reject\r\n"
    rb"PMM exhausted=reject reserved=ok restored=(\d+)\r\n"
    + HVMM.pattern + re.escape(PROMPT)
)


def check_memory(log, loader, mib):
    output = log.read_bytes()
    prefix = loader + b"hanza.kernel loaded\r\n" + ENTRY
    _, found, report = output.partition(prefix)
    match = REPORT.fullmatch(report)
    if not found or not match:
        raise SystemExit(f"Missing or malformed kernel report. See {log}")
    (kib, ranges, reserved, block, total, a, b, c, left, reused, restored,
     previous, root, active, image, bitmap, va, alias, first, value, second, other, final) = (
        int(value, 0) for value in match.groups()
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
    return total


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

        def read(pa, size):
            dump = Path(tmp) / "physical.bin"
            request("pmemsave", val=pa, size=size, filename=str(dump))
            data = dump.read_bytes()
            if len(data) != size:
                raise SystemExit(f"Short physical read at {pa:#x}")
            return data

        if "QMP" not in receive():
            raise SystemExit("Missing QEMU monitor greeting")
        request("qmp_capabilities")
        # No more allocations after the probe returns its two frames.
        observed = [int.from_bytes(read(pa + 0x800, 8), "little") for pa in (first, second)]
        if observed != [value, other]:
            raise SystemExit(f"Wrong physical contents {observed}. See {log}")
        if read(image, length) != kernel[:length] or any(read(bitmap, (total + 7) // 8)):
            raise SystemExit(f"Changed kernel image or busy PMM bits. See {log}")
        pool = read(root, 32 * 4096)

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

    if leaf(va) or leaf(alias):
        raise SystemExit(f"HVMM leaf still present. See {log}")
    for address in (image, bitmap, root):
        entry = leaf(address)
        if not (entry & 1) or entry & 0x0000fffffffff000 != address & ~4095:
            raise SystemExit(f"Lost identity mapping at {address:#x}. See {log}")
        if build.name == "arm64":
            writable, nx = not (entry & (1 << 7)), bool(entry & (1 << 53))
        else:
            writable, nx = bool(entry & 2), bool(entry & (1 << 63))
        if writable != (address != image) or nx != (address != image):
            raise SystemExit(f"Incorrect write/execute permissions at {address:#x}. See {log}")
    print(f"PASS: QEMU physical {first + 0x800:#x}={observed[0]:#x}, "
          f"{second + 0x800:#x}={observed[1]:#x}, both leaves clear, "
          "kernel intact, bitmap clear, RX/RW-NX")


def boot(command, image, log, expected, *, reject=False):
    drive = f"if=virtio,readonly=on,format=raw,file={image}"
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
        print(f"PASS: {target} {mib} MiB, boot, {total} blocks, PMM, HVMM, serial input and shutdown")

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


if __name__ == "__main__":
    main(sys.argv[1], sys.argv[2:])
