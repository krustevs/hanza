"""Boot only the separate accident image. Verify the halt and quit via QMP."""

from pathlib import Path
import re
import socket
import subprocess
import sys
import time

from test_boot import HEX, TARGETS, check_sync, monitor


def check_screen(request, build):
    shot = build / "accident.png"
    request("screendump", filename=str(shot), format="png")
    # Sample the actual virtual screen, including the guest's channel order.
    raw = build / "screen.ppm"
    request("screendump", filename=str(raw), format="ppm")
    header, dimensions, limit, pixels = raw.read_bytes().split(b"\n", 3)
    raw.unlink()
    width, height = map(int, dimensions.split())
    if (header != b"P6" or limit != b"255" or len(pixels) != width * height * 3 or
            not pixels.startswith(bytes.fromhex("10141a")) or
            pixels.count(bytes.fromhex("ff633f")) < 500 or
            pixels.count(bytes.fromhex("f6f5f2")) < 200):
        raise SystemExit(f"Missing accident screen or incorrect colors: {shot}")
    print(f"PASS: {width}x{height} framebuffer, see {shot}")


def boot(arch, command, display):
    build = Path("build") / arch / "accident"
    mode = "display" if display else "serial"
    log = build / f"{mode}.log"
    arm = arch == "arm64"
    devices = (["-device", "ramfb", "-device", "qemu-xhci", "-device", "usb-kbd"]
               if arm else ["-device", "VGA"])
    host, guest = socket.socketpair()
    host.settimeout(10)
    with host, guest, host.makefile("rwb") as stream, log.open("wb") as output, subprocess.Popen(
        [*command, *(devices if display else []), "-m", "512M", "-no-reboot",
         "-drive", f"if=virtio,readonly=on,format=raw,file={build / 'hanza.img'}",
         "-serial", "stdio", "-chardev", f"socket,id=check,fd={guest.fileno()}",
         "-mon", "chardev=check,mode=control"],
        pass_fds=(guest.fileno(),), stdin=subprocess.PIPE, stdout=output, stderr=subprocess.STDOUT
    ) as vm:
        guest.close()
        try:
            request = monitor(stream)
            deadline = time.monotonic() + 35
            entered = False
            while not (data := log.read_bytes()).endswith(b"System halted.\r\n"):
                if vm.poll() is not None or time.monotonic() > deadline:
                    raise SystemExit(f"Guest did not halt as expected. See {log}")
                if display and not entered and b"Press Enter to start the kernel." in data:
                    request("send-key", keys=[{"type": "qcode", "data": "ret"}])
                    entered = True
                time.sleep(0.1)
            match = re.search(rb"Unarmed test image=" + HEX + rb"\r\n\r\nHANZA ACCIDENT\r\n", data)
            if (not match or data.count(b"HANZA ACCIDENT") != 1 or entered != display or
                    b"IRQ source=" in data or b"unexpected return" in data or b"Press Enter to shut down" in data):
                raise SystemExit(f"Wrong fatal path. See {log}")
            base = int(match[1], 16)
            offsets = check_sync(arch, build / "hanza.kernel", base, data,
                                 1 << 38, (1 << 38) + 4096, fatal=mode)
            halt = base + offsets["halt_loop"]
            snapshots = []
            for delay in (0.4, 1):
                time.sleep(delay)
                regs = request("human-monitor-command", **{"command-line": "info registers"})
                pc = re.search(r"\b(?:RIP|PC)\s*=\s*([0-9a-fA-F]+)", regs)
                snapshots.append(regs)
                (build / f"{mode}-registers.log").write_text("\n".join(snapshots))
                if (not pc or int(pc[1], 16) not in (halt, halt + (4 if arm else 1)) or
                        not request("query-status")["running"] or log.read_bytes() != data):
                    raise SystemExit(f"CPU did not stay in the halt loop. See {log} and registers")
            if display:
                check_screen(request, build)
            request("quit")
            if vm.wait(timeout=10) != 0:
                raise SystemExit(f"QEMU quit failed. See {log}")
            print(f"PASS: {TARGETS[arch]} {mode}, unarmed fault, HANZA ACCIDENT, "
                  f"halt loop {halt:#x}, QMP quit. See {log}")
        finally:
            if vm.poll() is None:
                vm.terminate()  # Only our disposable child on test failure.


if __name__ == "__main__":
    boot(sys.argv[1], sys.argv[2:], False)
    boot(sys.argv[1], sys.argv[2:], True)
