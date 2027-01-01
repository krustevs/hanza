<picture>
  <source media="(prefers-color-scheme: dark)" srcset="docs/assets/hanza-header-dark.png">
  <source media="(prefers-color-scheme: light)" srcset="docs/assets/hanza-header-light.png">
  <img alt="Hanza kernel" src="docs/assets/hanza-header-light.png">
</picture>

🇺🇸 **English** / [🇷🇺 Русский](README.ru.md)

Hanza is one experimental [microkernel](docs/adr/0001-microkernel.md)
project for [ARM64 and x86-64](docs/adr/0003-parallel-architectures.md).
ARM64 is the primary development target. Both builds currently boot the
same [UEFI application](boot/uefi/main.c). No kernel is loaded yet.

## Quick start on Apple silicon

With Xcode Command Line Tools, Homebrew and Python 3 available, run
these commands from the repository root.

```sh
brew install lld mtools qemu
make test
```

The tests boot both disks in QEMU. Each guest must print its own greeting,
ignore an unrelated key and power off on Enter. UTM is optional for these
tests. To see the greeting yourself, run `make run` or `make run-x86_64`.
Press **Enter** to shut down, or **Ctrl+A** then lowercase **x** to quit QEMU.

| Task | Both architectures | ARM64 | x86-64 |
| --- | --- | --- | --- |
| Build EFI applications | `make` | `make arm64` | `make x86_64` |
| Build boot disks | `make image` | `make image-arm64` | `make image-x86_64` |
| Boot in the terminal | — | `make run` or `make run-arm64` | `make run-x86_64` |
| Test in QEMU | `make test` | `make test-arm64` | `make test-x86_64` |
| Refresh stopped UTM VMs | `make utm` | `make utm-arm64` | `make utm-x86_64` |

## Boot targets

| Target | Output directory | File on the EFI partition | QEMU on Apple silicon |
| --- | --- | --- | --- |
| ARM64 | `build/arm64/` | `/EFI/BOOT/BOOTAA64.EFI` | `virt`, `host`, HVF |
| x86-64 | `build/x86_64/` | `/EFI/BOOT/BOOTX64.EFI` | `q35`, `max`, TCG |

Each directory contains its own `esp/` tree, `hanza.img` disk and, after
running or testing, `serial.log` or `test-serial.log`. Both guests use EDK II.
QEMU checks functionality. Physical hardware support and performance remain
unverified. See [hardware independence](docs/adr/0002-hardware-independence.md).

For the graphical VMs, follow the [UTM guide](docs/utm.md). With both VMs
stopped, run `make test && make utm`. Press **Play** on **Hanza** (ARM64)
or **Hanza x86-64**. Each keeps its own disk outside the repository.
`make clean` removes `build/` and leaves both VMs intact.
