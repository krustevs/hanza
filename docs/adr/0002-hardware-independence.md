# ADR-0002: Hardware independence and platform separation

🇺🇸 **English** / [🇷🇺 Русский](0002-hardware-independence.ru.md)

- Status: Accepted
- Date: 2026-12-31

## Context

Hanza initially targets the QEMU ARM64 `virt` platform, with the long-term possibility of supporting real ARM64 computers. The initial development platform must not dictate the architecture of the entire kernel.

## Decision

Separate platform-independent kernel logic, processor architecture-specific code, and platform-specific code behind well-defined interfaces.

The following principles apply:

- Do not embed physical addresses of specific devices in general-purpose kernel code.
- Do not assume a fixed amount of RAM or a fixed number of CPU cores.
- Isolate hardware-dependent code behind common interfaces.
- Discover available hardware and memory through boot information and platform-provided hardware descriptions, as applicable.
- Keep UEFI-specific boot code separate from the kernel. After exiting UEFI Boot Services, the kernel must be capable of operating without those services.
- Introduce hardware abstractions incrementally as concrete requirements arise.

QEMU is Hanza's first supported hardware platform, not the foundation of its architecture.

## Rationale

This separation reduces coupling to the initial virtual machine and makes future ports to other ARM64 platforms easier.

## Consequences

- Platform-specific device initialization and hardware access remain outside platform-independent kernel logic.
- Architecture and platform interfaces must be kept small and clearly defined.
- Supporting additional hardware will still require platform-specific boot, interrupt, and device support; portability does not mean automatic hardware compatibility.
