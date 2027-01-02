# Hanza in UTM on Apple silicon

🇺🇸 **English** / [🇷🇺 Русский](utm.ru.md)

## Daily use

1. Press **Play** on **Hanza** (ARM64) or **Hanza x86-64** in UTM.
   Look for `Hanza load.efi (ARM64)` or `Hanza load.efi (x86-64)`,
   then `hanza.kernel loaded`. The [loader](../boot/uefi/main.c) has
   disabled the boot watchdog and is still using the firmware console.
2. Press **Enter** in the guest to start the kernel. This is the last
   keyboard input handled by UEFI. The loader obtains the final memory
   map and exits Boot Services.
3. After the PMM, HVMM, breakpoint, [timer IRQ](interrupts.md) and
   [context switch](context.md) checks,
   look for `Hanza HVMM ready`
   with an emerald bar divided into eight one-second segments. The
   [kernel](../kernel/main.c) draws directly into the framebuffer and
   shuts down the guest after eight seconds. It uses PSCI on ARM64
   and the q35 ACPI power register on x86-64. No second key is needed.

To see **HANZA ACCIDENT** safely, use the [separate QEMU images](exceptions.md).
The normal UTM machines use only the regular disks.

After editing the code, wait for both VMs to show **Stopped**. From the
repository root, run

```sh
make test && make test-apple-silicon && make utm
```

Wait for both update messages and `Ready` before pressing **Play**.
No reimport is needed. Resume paused or suspended VMs and shut them
down normally before updating. During development you can refresh one
VM with `make test-arm64 && make utm-arm64` or
`make test-x86_64 && make utm-x86_64`. The full check covers both.

## Optional local artwork

A clean checkout centers the text on both screens. To add your own pixel
art, create `local-display/sprite.txt` at the repository root. Write one
row per line, with 1–64 rows of equal width and 1–64 digits per row.
Use `0` for transparency, `1` for shadows, `2` for the main color,
`3` for accents and `4` for highlights. Use plain ASCII with LF line
endings and no spaces. The file is optional.

Run `make test && make test-apple-silicon && make utm` with both guests stopped. The [build step](../tools/sprite.awk)
packs two indices per byte into `build/sprite.h`. The [renderer](../kernel/display.c)
draws whole pixels above the ready message in emerald and white. The
accident screen uses warm colors to the right of the diagnostic text.
The same grid is used on both CPU architectures. No image library is required.

Git ignores `local-display/` and `build/`. A local boot disk, kernel or
screen capture can contain the artwork. Keep them private. `make clean`
leaves the input intact. Move the file out of the way and rebuild to
restore the text-only layout.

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
4. Run `make test && make test-apple-silicon && make utm`. Check both screens and the automatic
   shutdown in each VM as described above.
   For other package locations, supply `UTM_VM_ARM64` and/or
   `UTM_VM_X86_64` to Make. The old `UTM_VM` override applies only to
   ARM64 when `UTM_VM_ARM64` is unset.

```sh
make utm UTM_VM_ARM64="$HOME/VMs/Hanza.utm" UTM_VM_X86_64="$HOME/VMs/Hanza x86-64.utm"
```

## What gets updated

Clang targets `aarch64-windows-msvc` and `x86_64-windows-msvc` for the
UEFI calling conventions. The x86-64 build disables the red zone.
`lld-link` produces `load.efi` without Windows libraries. Clang separately
compiles the kernel for `aarch64-none-elf` or `x86_64-none-elf`. `ld.lld`
links it as `hanza.kernel` in the [ELF64 layout](../kernel/kernel.ld).
Each 64 MiB raw image has one MBR partition of type `0xef`, a FAT32 EFI
System Partition starting at 1 MiB. The build uses mtools without mounting
a disk or requiring administrator access.

The updater checks the VM name, architecture, machine, UEFI, stopped state
by UUID and read-only drive. It rejects snapshots, backing files and
size mismatches. It checks that the fallback copy matches `load.efi` and
compares all three files on the image with the matching build.

- `/EFI/BOOT/BOOTAA64.EFI` or `/EFI/BOOT/BOOTX64.EFI`
- `/EFI/HANZA/load.efi`
- `/EFI/HANZA/hanza.kernel`

The updater converts each image to a temporary QCOW2 file and compares
it with the raw disk.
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

The terminal targets run without a graphical framebuffer. The kernel
prints `Hanza kernel entered`, the [PMM report](../README.md#physical-memory-experiment),
the [exception checks](exceptions.md), the
[HVMM report](../README.md#hvmm-virtual-memory-experiment), the
[timer samples](interrupts.md) and the [context trace](context.md). It then polls the serial port for
**Enter** and powers off. In this mode no key
is required in the loader.

`make test` runs [synthetic memory tests](../tools/test_memory.c) on
the host and [four headless QEMU boots](../tools/test_boot.py) per
architecture. The first two use 256 and 512 MiB of RAM. Each allows 30
seconds for the boot messages, checks the block counts, addresses, reuse,
exhaustion and restoration, and verifies that more RAM yields more blocks
across the two runs. While the guest waits, the test uses QEMU's monitor to
read both physical samples, compare the loaded segment with the kernel file,
check the PMM bitmap and inspect the new tables. It checks RX and RW/NX
permissions and verifies that the boot record is read-only and non-executable.
Both temporary entries must be clear. The test also checks device page
attributes and the interrupted loop, timing and quiet windows. The samples are still in free blocks
because the guest makes no further allocations.
The test sends `x`, checks that the kernel prompt
stays visible, sends Enter and allows 10 seconds for shutdown. The third
keeps only the first 120 bytes of `hanza.kernel` on a temporary disk
copy. The loader must report `Cannot load hanza.kernel` without entering
the kernel. The test then terminates that temporary QEMU process.
The fourth boot uses a kernel that corrupts a saved register. Check
`context-fault/serial.log` for the expected failure after four turns.

Two more [disposable QEMU boots](../tools/test_accident.py) per architecture
check a fatal breakpoint without a screen and a fatal read with a virtual
screen. See the [accident guide](exceptions.md) for the logs and screenshot.

Failures return a nonzero status. See `test-serial-256.log`, `test-serial.log` and
`test-reject.log` under `build/arm64/` or `build/x86_64/`. Interactive
runs use `serial.log`. The QEMU screen check does not exercise UTM itself.
After display, firmware or VM configuration changes, also check the
affected UTM windows and complete the Enter sequence above.
