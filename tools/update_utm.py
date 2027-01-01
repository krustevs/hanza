"""Refresh the read-only boot disks of stopped Hanza development VMs."""

import argparse
from contextlib import ExitStack
import json
import os
from pathlib import Path
import plistlib
import subprocess
import tempfile


# Build directory -> UTM name, QEMU architecture, machine, UEFI fallback file.
TARGETS = {
    "arm64": ("Hanza", "aarch64", "virt", "BOOTAA64.EFI"),
    "x86_64": ("Hanza x86-64", "x86_64", "q35", "BOOTX64.EFI"),
}


def output(*args):
    return subprocess.check_output(args, text=True, timeout=30).strip()


def require_stopped(name, uuid):
    state = output("utmctl", "status", uuid)
    if state != "stopped":
        raise SystemExit(f"{name} is {state}. Shut it down with Enter before updating.")


def check_vm(arch, image):
    name, architecture, machine, _ = TARGETS[arch]
    default = Path.home() / "Virtual Machines" / f"{name}.utm"
    if arch == "arm64":
        default = os.environ.get("UTM_VM", default)
    bundle = Path(os.environ.get(f"UTM_VM_{arch.upper()}", default)).expanduser()
    config = plistlib.loads((bundle / "config.plist").read_bytes())
    disk = bundle / "Data" / "hanza.qcow2"
    if (
        config["Backend"] != "QEMU"
        or config["Information"]["Name"] != name
        or config["System"]["Architecture"] != architecture
        or config["System"]["Target"] != machine
        or not config["QEMU"]["UEFIBoot"]
        or (arch == "x86_64" and config["QEMU"]["Hypervisor"])
    ):
        raise SystemExit(f"Expected the {name} {architecture} {machine} QEMU/UEFI VM at {bundle}")
    drives = [d for d in config["Drive"] if d.get("ImageName") == disk.name]
    if (
        disk.parent.is_symlink()
        or disk.is_symlink()
        or len(drives) != 1
        or not drives[0].get("ReadOnly")
    ):
        raise SystemExit(f"Expected a read-only {disk}. See docs/utm.md")

    uuid = config["Information"]["UUID"]
    require_stopped(name, uuid)
    info = json.loads(output("qemu-img", "info", "-f", "qcow2", "--output=json", disk))
    if info["virtual-size"] != image.stat().st_size:
        raise SystemExit(f"{name}: boot disk size differs from the build.")
    if (
        info.get("backing-filename")
        or info.get("snapshots")
        or output("utmctl", "snapshot", "list", uuid)
    ):
        raise SystemExit(f"{name}: cannot replace a disk with backing files or snapshots.")
    return uuid, disk


def prepare(arch, stack):
    name, _, _, filename = TARGETS[arch]
    build = Path("build") / arch
    image = build / "hanza.img"
    uuid, disk = check_vm(arch, image)

    # Check the actual ESP at the 1 MiB offset used by image.sh before converting.
    loader = Path("EFI/HANZA/load.efi")
    kernel = Path("EFI/HANZA/hanza.kernel")
    fallback = Path("EFI/BOOT") / filename
    if (build / "esp" / fallback).read_bytes() != (build / "esp" / loader).read_bytes():
        raise SystemExit(f"{filename} differs from load.efi.")
    for path in (fallback, loader, kernel):
        payload = subprocess.check_output(
            ["mtype", "-i", f"{image}@@1048576", f"::/{path}"], timeout=30
        )
        if payload != (build / "esp" / path).read_bytes():
            raise SystemExit(f"{image} does not contain the expected {path}.")

    work = stack.enter_context(tempfile.TemporaryDirectory(dir=disk.parent))
    new = Path(work) / disk.name
    output("qemu-img", "convert", "-f", "raw", "-O", "qcow2", image, new)
    output("qemu-img", "compare", "-f", "raw", "-F", "qcow2", image, new)
    return name, uuid, new, disk


def update(arches):
    # Prepare and verify every requested disk before replacing the first one.
    with ExitStack() as stack:
        pending = [prepare(arch, stack) for arch in arches]
        for name, uuid, new, disk in pending:
            require_stopped(name, uuid)
            new.replace(disk)
            print(f"{name} updated.")
    print("Ready. Press Play in UTM.")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("arches", nargs="+", choices=TARGETS)
    args = parser.parse_args()
    try:
        update(args.arches)
    except (OSError, KeyError, ValueError, plistlib.InvalidFileException,
            subprocess.SubprocessError) as error:
        raise SystemExit(f"UTM update failed: {error}. See docs/utm.md") from error
