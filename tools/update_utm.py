"""Replace only the read-only boot disk of a stopped Hanza development VM."""

import json
import os
from pathlib import Path
import plistlib
import subprocess
import sys
import tempfile


def output(*args):
    return subprocess.check_output(args, text=True, timeout=30).strip()


def require_stopped(uuid):
    state = output("utmctl", "status", uuid)
    if state != "stopped":
        raise SystemExit(f"Hanza is {state}. Shut it down with Enter before updating.")


def update(image):
    default = Path.home() / "Virtual Machines" / "Hanza.utm"
    bundle = Path(os.environ.get("UTM_VM", default)).expanduser()
    config = plistlib.loads((bundle / "config.plist").read_bytes())
    disk = bundle / "Data" / "hanza.qcow2"
    if (
        config["Backend"] != "QEMU"
        or config["Information"]["Name"] != "Hanza"
        or config["System"]["Architecture"] != "aarch64"
        or not config["QEMU"]["UEFIBoot"]
    ):
        raise SystemExit(f"Expected the Hanza ARM64 QEMU/UEFI VM at {bundle}")
    if disk.is_symlink() or not any(
        drive.get("ImageName") == disk.name and drive.get("ReadOnly")
        for drive in config["Drive"]
    ):
        raise SystemExit("Expected a read-only hanza.qcow2 drive. See docs/utm.md")

    uuid = config["Information"]["UUID"]
    require_stopped(uuid)
    info = json.loads(output("qemu-img", "info", "-f", "qcow2", "--output=json", disk))
    if info["virtual-size"] != image.stat().st_size:
        raise SystemExit("Boot disk size differs from the build. Check the VM drive.")
    if (
        info.get("backing-filename")
        or info.get("snapshots")
        or output("utmctl", "snapshot", "list", uuid)
    ):
        raise SystemExit("Cannot replace a disk with backing files or VM snapshots.")

    # Build on the destination volume so a failed conversion leaves the VM intact.
    with tempfile.TemporaryDirectory(dir=disk.parent) as work:
        new = Path(work) / disk.name
        output("qemu-img", "convert", "-f", "raw", "-O", "qcow2", image, new)
        output("qemu-img", "compare", "-f", "raw", "-F", "qcow2", image, new)
        require_stopped(uuid)
        new.replace(disk)
    print("Hanza updated. Press Play in UTM.")


if __name__ == "__main__":
    try:
        update(Path(sys.argv[1]))
    except (OSError, KeyError, ValueError, plistlib.InvalidFileException,
            subprocess.SubprocessError) as error:
        raise SystemExit(f"UTM update failed: {error}. See docs/utm.md") from error
