"""Boot a fresh QEMU process, check serial output and exercise EFI shutdown."""

from pathlib import Path
import subprocess
import sys
import time


LOG = Path("build/test-serial.log")
GREETING = b"Hanza\r\nHello from ARM64 UEFI!\r\n\r\nPress Enter to shut down.\r\n"


def main(command):
    with LOG.open("wb") as output, subprocess.Popen(
        command, stdin=subprocess.PIPE, stdout=output, stderr=subprocess.STDOUT
    ) as vm:
        try:
            deadline = time.monotonic() + 30
            while GREETING not in LOG.read_bytes():
                if vm.poll() is not None:
                    raise SystemExit(f"QEMU exited before the greeting. See {LOG}")
                if time.monotonic() >= deadline:
                    raise SystemExit(f"Timed out waiting for the greeting. See {LOG}")
                time.sleep(0.1)

            vm.stdin.write(b"x")
            vm.stdin.flush()
            time.sleep(1)
            if vm.poll() is not None or not LOG.read_bytes().endswith(GREETING):
                raise SystemExit(f"Greeting did not stay visible. See {LOG}")
            vm.stdin.write(b"\r")
            vm.stdin.flush()
            if vm.wait(timeout=10) != 0:
                raise SystemExit(f"QEMU failed during shutdown. See {LOG}")
        except (BrokenPipeError, subprocess.TimeoutExpired) as error:
            raise SystemExit(f"EFI shutdown failed. See {LOG}") from error
        finally:
            if vm.poll() is None:
                vm.kill()
    print("PASS: ARM64 UEFI greeting, keyboard wait and shutdown")


if __name__ == "__main__":
    main(sys.argv[1:])
