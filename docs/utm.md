# Hanza in UTM on Apple silicon

🇺🇸 **English** / [🇷🇺 Русский](utm.ru.md)

## Daily use

Select **Hanza** in UTM and press **Play**. After the firmware splash,
the window shows the greeting from `boot/uefi/main.c`. Press **Enter** in
the guest window to shut it down. The application waits for keyboard
input through UEFI and disables the boot watchdog while it waits.

After changing the code, wait for **Stopped**, then run this command
from the repository root.

```sh
make utm
```

Wait for `Hanza updated`, then press **Play** again. No import or manual
file copy is needed. A paused or suspended VM must be resumed and shut
down before an update.

## What gets updated

1. Make rebuilds the ARM64 EFI application when its sources change.
2. `make image` puts it at `/EFI/BOOT/BOOTAA64.EFI` on the FAT32 EFI
   System Partition of `build/hanza.img`. The 64 MiB raw disk uses an
   MBR with one partition of type `0xef`. The build needs no mounts or
   administrator privileges.
3. `make utm` includes those steps. It checks the VM state by UUID,
   converts the image to a temporary QCOW2 disk with `qemu-img`, compares
   its contents with the raw disk and checks the state again. It then
   replaces only `Data/hanza.qcow2` inside the VM package. The settings
   and UEFI variables stay in place.

Keep this boot disk read-only in UTM. Updates replace its entire contents.
Use a separate disk for any future persistent guest data. The updater
refuses disks with backing files, snapshots or a different virtual size.
Keep any VM with snapshots intact and use a dedicated development VM for
updates.

## One-time setup on another Mac

With Xcode Command Line Tools, Homebrew and Python 3 available, run

```sh
brew install lld qemu mtools
brew install --cask utm
make image
```

The following settings were tested with UTM 5.0.9. The updater needs
`utmctl` with `status` and `snapshot list` support on the shell's PATH.

1. In UTM choose **Create a New Virtual Machine → Virtualize → Other**.
   Select one core and 512 MiB RAM. Use **Drive Image**, browse to
   `build/hanza.img`, and leave **UEFI Boot** on. Skip shared folders.
2. Name the machine **Hanza**. Check that the summary shows QEMU,
   ARM64 (`aarch64`) and the `virt` machine. Save it and open its settings.
3. Under **VirtIO Drive** confirm that UTM imported `hanza.qcow2` and
   enable **Read Only**. Use **virtio-ramfb** for the display with
   **Nearest Neighbor** upscaling. Hardware virtualization is enabled.
   Automatic resizing, sound, networking and clipboard sharing are optional
   and disabled in the tested setup.
4. Save the settings. Use **Move** in UTM to place the VM outside its
   private app container at `~/Virtual Machines/Hanza.utm`. Keep the
   shortcut in the library. Confirm `utmctl status Hanza` prints `stopped`.
5. Run `make utm` and press **Play**. If the package lives elsewhere,
   supply its path locally, for example
   `make utm UTM_VM="$HOME/VMs/Hanza.utm"`.

## Terminal and automated checks

`make run` boots the raw image directly in QEMU. Press Enter after the
greeting or use Ctrl+A followed by lowercase X to quit QEMU. The serial
output is in `build/serial.log`. If QEMU cannot find its firmware, pass
`FIRMWARE=/path/to/edk2-aarch64-code.fd` to Make.

`make test` starts a separate headless QEMU, waits up to 30 seconds for
the expected serial text, sends an unrelated key, then sends Enter and
allows 10 seconds for shutdown. A failure returns a nonzero exit status.
Check `build/test-serial.log`. If the greeting changes intentionally,
update the expected bytes in `tools/test_boot.py` as well.

Both commands work independently of UTM. After a display or firmware
change, also check the actual UTM window. A serial test only checks text
on the serial console. `make clean` removes `build/` and leaves the
installed VM ready to boot.
