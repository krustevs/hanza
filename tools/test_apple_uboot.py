"""Optional QEMU-only reproduction of the manual U-Boot diagnostic entry."""

from pathlib import Path
import os
import selectors
import shutil
import subprocess
import sys
import tempfile
import time

BUILD = Path("build/apple-silicon")
PAYLOAD = BUILD / "esp/EFI/HANZA"


def require(condition, detail):
    if not condition:
        raise SystemExit(detail)


def run(firmware):
    with tempfile.TemporaryDirectory(dir=BUILD) as work:
        disk = Path(work) / "nvme.img"
        shutil.copyfile(BUILD / "hanza.img", disk)
        fat = f"{disk}@@1048576"
        # A disposable local copy with only the two files used in a trial.
        subprocess.run(["mdel", "-i", fat, "::/EFI/BOOT/BOOTAA64.EFI",
                        "::/EFI/HANZA/load.efi"], check=True)
        for name in ("diagnose.efi", "hanza.kernel"):
            image = subprocess.check_output(["mtype", "-i", fat, f"::/EFI/HANZA/{name}"])
            require(image == (PAYLOAD / name).read_bytes(), f"Wrong {name} in test volume")
        # Move the sole partition entry to slot four without changing the FAT.
        with disk.open("r+b") as f:
            mbr = bytearray(f.read(512))
            require(mbr[450] == 0xef and not any(mbr[462:510]), "Unexpected test MBR")
            mbr[494:510] = mbr[446:462]
            mbr[446:462] = bytes(16)
            f.seek(0)
            f.write(mbr)
        cmd = ["qemu-system-aarch64", "-machine", "virt,virtualization=on",
               "-cpu", "cortex-a72", "-accel", "tcg", "-bios", firmware, "-m", "512M",
               "-display", "none", "-serial", "stdio", "-monitor", "none", "-net", "none",
               "-no-reboot", "-drive", f"if=none,id=test,format=raw,readonly=on,file={disk}",
               "-device", "nvme,drive=test,serial=QEMUTEST"]
        path = BUILD / "uboot.log"
        with path.open("wb") as log, selectors.DefaultSelector() as sel, subprocess.Popen(
            cmd, stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.STDOUT
        ) as vm:
            sel.register(vm.stdout, selectors.EVENT_READ)

            def send(data):
                vm.stdin.write(data)
                vm.stdin.flush()

            def until(marker):
                deadline = time.monotonic() + 25
                data = bytearray()
                while marker not in data:
                    require(sel.select(max(0, deadline - time.monotonic())), f"Timeout, see {path}")
                    chunk = os.read(vm.stdout.fileno(), 4096)
                    require(chunk, f"Early QEMU exit, see {path}")
                    log.write(chunk)
                    data.extend(chunk)
                return data

            try:
                until(b"stop autoboot")
                send(b" ")
                until(b"=> ")
                send(b"nvme scan\r")
                until(b"=> ")
                for key, reason in ((b"\r", 3), (b"\x1b", 21)):
                    send(b"fatload nvme 0:4 $kernel_addr_r /EFI/HANZA/diagnose.efi\r")
                    size = (PAYLOAD / "diagnose.efi").stat().st_size
                    require(f"{size} bytes read".encode() in until(b"=> "), "fatload failed")
                    send(b"bootefi $kernel_addr_r\r")
                    data = until(b"Esc: return to firmware")
                    require(b"Hanza diagnose.efi | read only | never boots | NO-GO" in data and
                            b"hanza.kernel loaded | ELF + CRC PASS" in data, "Wrong EFI entry")
                    report = bytearray(data)
                    send(key)
                    while key == b"\r" and b"Enter: next page" in data:
                        data = until(b"Esc: return to firmware")
                        report.extend(data)
                        send(key)
                    require(b"ExitBootServices" not in report and b"Hanza load.efi" not in report,
                            "Unexpected loader prompt")
                    if key == b"\r":
                        require(b"Enter: finish" in report and b"EFI map v" in report and
                                b"DT memory base=" in report and b"DT virt=1" in report,
                                f"Incomplete QEMU DT walk, see {path}")
                        if b"FDT nonconforming" in report:
                            require(b"DTSpec FAIL: nonzero padding bytes seen=" in report and
                                    b".padding offset=" in report, "Missing DTSpec warning")
                    require(f"Application failed, r = {reason}".encode() in until(b"=> "),
                            f"Unexpected return, see {path}")
                    send(b"echo still-alive\r")
                    require(until(b"=> ").count(b"still-alive") >= 2, "U-Boot did not respond")
                send(b"poweroff\r")
                require(vm.wait(timeout=10) == 0, "QEMU did not power off")
                print("PASS: virtual NVMe 0:4, fatload + bootefi, NO-GO, Enter/Esc and U-Boot return")
            finally:
                if vm.poll() is None:
                    vm.terminate()


if __name__ == "__main__":
    run(sys.argv[1])
