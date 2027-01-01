# Hanza in UTM on Apple silicon

🇺🇸 **English** / [🇷🇺 Русский](utm.ru.md)

## Daily use

In UTM, press **Play** on **Hanza** for ARM64 or **Hanza x86-64** for
x86-64. After the firmware splash, look for `Hello from ARM64 UEFI!` or
`Hello from x86-64 UEFI!`. Press **Enter** in the guest window to shut
down. Both use [the same application](../boot/uefi/main.c), which disables
the boot watchdog while waiting for keyboard input.

After editing the code, wait for both VMs to show **Stopped**. From the
repository root, run

```sh
make test && make utm
```

Wait for both update messages and `Ready` before pressing **Play**.
No reimport is needed. Resume paused or suspended VMs and shut them
down normally before updating. During development you can refresh one
VM with `make test-arm64 && make utm-arm64` or
`make test-x86_64 && make utm-x86_64`. The full check covers both.

## One-time setup on another Mac

With Xcode Command Line Tools, Homebrew and Python 3 available, run

```sh
brew install lld qemu mtools
brew install --cask utm
make image
```

These settings were tested with UTM 5.0.9. The updater needs `utmctl`
with `status` and `snapshot list` support on the shell's PATH.
Keep any existing **Hanza** ARM64 VM in place and add only the missing VM.

| Setting | ARM64 | x86-64 |
| --- | --- | --- |
| Name | `Hanza` | `Hanza x86-64` |
| New VM | Virtualize → Other | Emulate → Other |
| QEMU architecture / machine | `aarch64` / `virt` | `x86_64` / `q35` |
| CPU / acceleration | Default / Hypervisor enabled | `max` / Hypervisor disabled (TCG) |
| Display | `virtio-ramfb` | `VGA` |
| Drive Image | `build/arm64/hanza.img` | `build/x86_64/hanza.img` |
| Package | `~/Virtual Machines/Hanza.utm` | `~/Virtual Machines/Hanza x86-64.utm` |

1. Create each VM using the matching column. Use one core, 512 MiB RAM,
   QEMU and **UEFI Boot**. Skip shared folders. Import the matching
   **Drive Image**. Save the VM and open its settings.
2. Set the boot drive to **VirtIO** and **Read Only**. Verify its name is
   `hanza.qcow2`. Check the CPU, machine, acceleration and display above.
   Enable the PS/2 controller for x86-64. Both tested displays use
   **Nearest Neighbor** upscaling. Automatic resizing, networking, sound
   and clipboard sharing are disabled.
3. Use **Move** in UTM to place the package outside the private app
   container at the path above. Keep the shortcut in the library.
   Check `utmctl list` for two distinct UUIDs and two stopped VMs.
4. Run `make test && make utm`. Boot each VM and check its greeting.
   For other package locations, supply `UTM_VM_ARM64` and/or
   `UTM_VM_X86_64` to Make. The old `UTM_VM` override applies only to
   ARM64 when `UTM_VM_ARM64` is unset.

```sh
make utm UTM_VM_ARM64="$HOME/VMs/Hanza.utm" UTM_VM_X86_64="$HOME/VMs/Hanza x86-64.utm"
```

## What gets updated

Clang targets `aarch64-windows-msvc` and `x86_64-windows-msvc` for the
UEFI calling conventions. The x86-64 build disables the red zone.
`lld-link` emits standalone EFI applications without Windows libraries.
Each 64 MiB raw image has one MBR partition of type `0xef`, a FAT32 EFI
System Partition starting at 1 MiB. The build uses mtools without mounting
a disk or requiring administrator access.

The updater checks the VM name, architecture, machine, UEFI, stopped state
by UUID and read-only drive. It rejects snapshots, backing files and
size mismatches. It compares `/EFI/BOOT/BOOTAA64.EFI` or
`/EFI/BOOT/BOOTX64.EFI` on the image with the matching build, converts
each image to a temporary QCOW2 file and compares it with the raw disk.
It prepares all requested disks first, then rechecks each VM's state just
before replacing its `Data/hanza.qcow2`. The updater leaves settings and
UEFI variables alone. Store persistent data on a separate drive. The
entire boot disk is replaced on each update.

## Terminal and automated checks

The [Make targets](../README.md) also work without UTM for builds and QEMU
runs. The reference configurations use one CPU, 512 MiB RAM and a read-only
VirtIO disk. Those values are test settings, independent of the guest code.

| Command | QEMU machine, CPU and acceleration | EDK II firmware |
| --- | --- | --- |
| `make run` | `virt`, `host`, HVF on Apple silicon | `edk2-aarch64-code.fd` via `-bios` |
| `make run-x86_64` | `q35`, `max`, TCG | `edk2-x86_64-code.fd` as read-only `pflash` |

If HVF is unavailable, use `make test-arm64 ARM64_ACCEL=tcg` or
`make run ARM64_ACCEL=tcg` for `cortex-a72`. For custom installations
set `QEMU` and `FIRMWARE` for ARM64, or `QEMU_X86_64` and
`FIRMWARE_X86_64` for x86-64. Make looks for the x86-64 firmware in
the directories reported by `qemu-system-x86_64 -L help`. To override
the search, pass its full path.

```sh
make test-x86_64 FIRMWARE_X86_64="$(brew --prefix qemu)/share/qemu/edk2-x86_64-code.fd"
```

`make test` runs [the boot check](../tools/test_boot.py) in a fresh
headless QEMU for each target. It allows 30 seconds for the expected
greeting, sends `x`, checks that the prompt stays visible, then sends
Enter and allows 10 seconds for shutdown. Failures return a nonzero
status. Check `test-serial.log` under `build/arm64/` or `build/x86_64/`.
Interactive runs use `serial.log` in the same directories. A serial test
does not check the graphical display. After changing display or firmware
settings, also check the corresponding UTM window.
