"""Boot a fresh QEMU process, check serial output and exercise EFI shutdown."""

from pathlib import Path
import subprocess
import sys
import time


TARGETS = {"arm64": "ARM64", "x86_64": "x86-64"}


def main(arch, command):
    target = TARGETS[arch]
    log = Path("build") / arch / "test-serial.log"
    greeting = (
        f"Hanza\r\nHello from {target} UEFI!\r\n\r\nPress Enter to shut down.\r\n"
    ).encode("ascii")
    with log.open("wb") as output, subprocess.Popen(
        command, stdin=subprocess.PIPE, stdout=output, stderr=subprocess.STDOUT
    ) as vm:
        try:
            deadline = time.monotonic() + 30
            while greeting not in log.read_bytes():
                if vm.poll() is not None:
                    raise SystemExit(f"QEMU exited before the greeting. See {log}")
                if time.monotonic() >= deadline:
                    raise SystemExit(f"Timed out waiting for the greeting. See {log}")
                time.sleep(0.1)

            vm.stdin.write(b"x")
            vm.stdin.flush()
            time.sleep(1)
            if vm.poll() is not None or not log.read_bytes().endswith(greeting):
                raise SystemExit(f"Greeting did not stay visible. See {log}")
            vm.stdin.write(b"\r")
            vm.stdin.flush()
            if vm.wait(timeout=10) != 0:
                raise SystemExit(f"QEMU failed during shutdown. See {log}")
        except (BrokenPipeError, subprocess.TimeoutExpired) as error:
            raise SystemExit(f"EFI shutdown failed. See {log}") from error
        finally:
            if vm.poll() is None:
                vm.kill()
    print(f"PASS: {target} UEFI greeting, keyboard wait and shutdown")


if __name__ == "__main__":
    main(sys.argv[1], sys.argv[2:])
