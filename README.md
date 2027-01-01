# Hanza
An experimental ARM64 operating system kernel.

## Run the first ARM64 UEFI application

Requires Make, Clang, lld-link and qemu-system-aarch64 with the EDK II
firmware (edk2-aarch64-code.fd). On macOS with Xcode Command Line Tools,
Homebrew packages `lld` and `qemu` provide the remaining tools.

Run `make` to build `build/esp/EFI/BOOT/BOOTAA64.EFI`, or `make run` to
build and boot it on QEMU virt. The application prints two lines and
returns to the firmware. No kernel is loaded yet.

```text
Hanza
Hello from ARM64 UEFI!
```

The firmware menu may clear the screen immediately. Press Ctrl+A, then X
(lowercase) to exit QEMU. Check the serial log with
`grep -A1 '^Hanza' build/serial.log`. Run `make clean` to remove build output.
