# ADR-0001: Microkernel architecture

🇺🇸 **English** / [🇷🇺 Русский](0001-microkernel.ru.md)

- Status: Accepted
- Date: 2026-12-31
- Updated: 2027-01-01 (target architectures, see [ADR-0003](0003-parallel-architectures.md))

## Context

Hanza is an experimental general-purpose operating system kernel targeting ARM64 and x86-64, with ARM64 as its primary development target (see [ADR-0003](0003-parallel-architectures.md)). Its architecture should be suitable for investigating performance, isolation, security, and fault tolerance without being constrained by compatibility with an existing operating system.

## Decision

Hanza will adopt a microkernel architecture.

The kernel will provide fundamental mechanisms such as thread scheduling, memory isolation, inter-process communication (IPC), system calls, interrupt handling, and access control. Higher-level services and device drivers should run in user space wherever practical.

IPC performance is a central design concern. Important performance decisions should be supported by measurements rather than assumptions.

Architectural purity is not an end in itself. If measurements demonstrate that a particular component requires a different placement, the decision may be revisited and documented in a subsequent ADR.

## Rationale

- Stronger isolation between operating system components.
- A smaller privileged code base.
- A foundation for fault recovery and modular updates.
- Freedom to investigate modern operating system design.

## Consequences

- Efficient IPC and explicit resource access mechanisms are essential.
- Building the service and driver infrastructure introduces additional complexity.
- Isolation enables but does not by itself guarantee recovery, security, or competitive performance.
