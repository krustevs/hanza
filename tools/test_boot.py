"""Exercise the real loader, kernel serial I/O and guest poweroff in QEMU."""

from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import time


TARGETS = {"arm64": "ARM64", "x86_64": "x86-64"}
ENTRY = b"Hanza kernel entered\r\n"


def boot(command, image, log, expected, *, reject=False):
    drive = f"if=virtio,readonly=on,format=raw,file={image}"
    with log.open("wb") as output, subprocess.Popen(
        [*command, "-drive", drive, "-serial", "stdio", "-monitor", "none"],
        stdin=subprocess.PIPE, stdout=output, stderr=subprocess.STDOUT
    ) as vm:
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
    expected = loader + b"hanza.kernel loaded\r\n" + ENTRY + b"Press Enter to shut down.\r\n"
    boot(command, image, build / "test-serial.log", expected)
    print(f"PASS: {target} load.efi, hanza.kernel entry, serial input and shutdown")

    # Keep the real ELF and program headers, truncate the declared segment.
    with tempfile.TemporaryDirectory(dir=build) as work:
        broken = Path(work) / "bad.img"
        shutil.copyfile(image, broken)
        kernel = Path("EFI/HANZA/hanza.kernel")
        truncated = Path(work) / kernel.name
        truncated.write_bytes((build / "esp" / kernel).read_bytes()[:120])
        subprocess.run(["mcopy", "-o", "-i", f"{broken}@@1048576", truncated, f"::/{kernel}"],
                       check=True, timeout=30)
        boot(command, broken, build / "test-reject.log",
             loader + b"Cannot load hanza.kernel\r\n", reject=True)
    print(f"PASS: {target} load.efi rejected a truncated hanza.kernel")


if __name__ == "__main__":
    main(sys.argv[1], sys.argv[2:])
