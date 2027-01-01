<picture>
  <source media="(prefers-color-scheme: dark)" srcset="docs/assets/hanza-header-dark.png">
  <source media="(prefers-color-scheme: light)" srcset="docs/assets/hanza-header-light.png">
  <img alt="Hanza kernel" src="docs/assets/hanza-header-light.png">
</picture>

🇺🇸 **English** / [🇷🇺 Русский](README.ru.md)

An experimental ARM64 operating system kernel.

## Run the first ARM64 UEFI application

Requires Make, Clang, lld-link, mtools and qemu-system-aarch64 with the EDK II
firmware (edk2-aarch64-code.fd). On macOS with Xcode Command Line Tools,
install the remaining tools with `brew install lld mtools qemu`.

| Command | Result |
| --- | --- |
| `make` | Compile and link `build/esp/EFI/BOOT/BOOTAA64.EFI`. |
| `make image` | Package the app in `build/hanza.img`, a 64 MiB raw disk with a FAT32 EFI System Partition. |
| `make utm` | Build and update the stopped [Hanza VM in UTM](docs/utm.md) on macOS. Press Play in UTM to boot it. |
| `make run` | Build and boot the disk read-only on QEMU virt in the terminal. |
| `make test` | Use Python 3 to check the greeting, keyboard wait and shutdown in headless QEMU. See `build/test-serial.log`. |

The application waits for Enter after printing the greeting. No kernel is loaded yet.

```text
Hanza
Hello from ARM64 UEFI!

Press Enter to shut down.
```

Press Enter to shut down the guest. To exit QEMU directly, press Ctrl+A
then X (lowercase). Check the serial log with
`grep -A1 '^Hanza' build/serial.log`. Run `make clean` to remove build output.
The UTM machine keeps its own boot disk outside the repository and survives
`make clean`. Only `make utm` updates that copy.
