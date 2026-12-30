# component-xvm

<p align="left">
  <a href="https://github.com/mrXena/component-xvm/stargazers"><img src="https://img.shields.io/github/stars/mrXena/component-xvm?style=flat-square&logo=github&label=GitHub%20Stars" alt="GitHub stars"></a>
  <a href="https://github.com/mrXena/component-xvm/network/members"><img src="https://img.shields.io/github/forks/mrXena/component-xvm?style=flat-square&logo=github&label=GitHub%20Forks" alt="GitHub forks"></a>
  <a href="https://github.com/mrXena/component-xvm/actions/workflows/ci.yml"><img src="https://github.com/mrXena/component-xvm/actions/workflows/ci.yml/badge.svg?branch=main" alt="CI"></a>
  <a href="LICENSE"><img src="https://img.shields.io/badge/License-Apache--2.0-blue?style=flat-square" alt="License"></a>
  <img src="https://img.shields.io/badge/Language-C99-00599C?style=flat-square" alt="Language">
  <img src="https://img.shields.io/badge/Python-3.11+-3776AB?style=flat-square&logo=python&logoColor=white" alt="Python">
</p>

[简体中文](README.md) | English

An optional [mrX](https://github.com/mrXena/mrX) component providing an
extensible,
step-scheduled virtual machine framework (XVM). Guests interact with the host
through syscall and exception events, and instruction-set architectures (ISAs)
are registered at runtime. The core package `xvm` provides the scheduling
framework, MMIO mapping, the debug layer and a GDB Remote Serial Protocol stub.
ISA backends are separate packages: this repository currently ships the
`xvm-isa-riscv32` package under `isa/riscv32`, providing RV32IM, machine-mode
CSR/trap handling, external interrupt injection, optional RV32C compressed
instructions and tight-loop predecode acceleration.

[Features](#features) · [Installation and configuration](#installation-and-configuration) · [Quick start](#quick-start) · [Behavior and limitations](#behavior-and-limitations) · [Troubleshooting](#troubleshooting) · [Local checks and CI](#local-checks-and-ci)

## Architecture

```text
Application -> mr_xvm_execute(step) -> SYSCALL / EXCEPT / EXIT / NONE events
                     |
              src/xvm.c        state machine, CAS executor lock, event packaging
              src/isa/isa.c    runtime ISA registry
                     |
       isa/riscv32 (xvm-isa-riscv32 package)
       RV32IM / RV32C fetch-decode-execute, CSR/trap, external IRQ, loop predecode
                     |
       read-only image [0, image_size) + writable RAM (from entry) + optional MMIO
```

## Repository layout

```text
component-xvm/
├── include/        # mr_xvm.h with ISA/MMIO/debug/GDB headers and Kconfig
├── src/            # core scheduler, ISA registry, debug layer and GDB stub
├── isa/riscv32/    # xvm-isa-riscv32 package: backend sources + Compiler/ toolchain + Project/ firmware template
├── scripts/vidlc/  # VIDL → C
├── documents/      # XVM, VIDL, GDB
├── tests/          # XVM, VIDL, RV32
├── ci/run.py       # local check entry point
└── package.toml    # xvm
```

## Features

| Application need             | Entry                               | Notes                                                                        |
|------------------------------|-------------------------------------|------------------------------------------------------------------------------|
| Create and run a VM          | `mr_xvm_init()` / `mr_xvm_create()` | Bind an ISA, load a read-only image and writable RAM, execute by step budget |
| Host/guest interaction       | `mr_xvm_execute()`                  | Returns syscall, exception, exit or budget-exhausted events                  |
| Memory-mapped peripherals    | `mr_xvm_mmio_register()`            | Optional MMIO callbacks, up to `MR_CFG_XVM_MMIO_NUM` regions                 |
| Breakpoints, stepping, pause | [Debugger](documents/debug.md)           | Address breakpoint table and probe step gate without modifying the guest     |
| Remote debugging             | [GDB RSP stub](documents/gdb.md)         | GDB RSP adapter; the host only supplies byte transport callbacks             |
| Custom instruction sets      | `mr_xvm_isa_register()`             | Implement `mr_xvm_isa_ops_t` and register it at runtime                      |
| RISC-V 32-bit guests         | `"riscv32"` backend                 | RV32IM, optional RV32C, CSR/trap, external interrupts and loop acceleration  |

## Installation and configuration

Prepare Python 3.11+ and Git and run in the mrX `develop` root. The example uses
`main`; pin the full commit ID in production projects. The core package `xvm`
and each ISA package are installed and removed independently: projects that
only need the framework or a custom ISA can skip `xvm-isa-riscv32`, in which
case the `"riscv32"` backend and its Kconfig options are unavailable.

```bash
python -m pip install -r scripts/requirements.txt
python scripts package install https://github.com/mrXena/component-xvm.git --ref main
python scripts package install https://github.com/mrXena/component-xvm.git --path isa/riscv32 --ref main
python scripts package status --check
python scripts kconfig
```

Enable `Use XVM` under `XVM: Virtual machine` and select `Use RISC-V32` for RV32
firmware. Choose how to handle syscalls with `Use XVM syscall marshalling`:

- **VIDL (enabled by default):** run `python scripts vidlc syscall.vidl` before
  building. Interfaces use `group` blocks with `@id(...)` actions; host callbacks use
  `MR_XVM_SYSCALL(group, action)`. The generator writes both host bindings and guest
  `Include/Call/<group>.h` and `User/Call/<group>.c` files; use `--guest-inc-dir` and
  `--guest-src-dir` to select the guest project roots. The optional
  `--stub-dir User/Syscall` creates host callback
  templates and never replaces existing implementations. For a new project without
  interfaces, `python scripts vidlc --empty` generates an empty host interface and
  overwrites existing host bindings.
- **Manual handling:** disable marshalling, read `event.syscall` and write back
  the result directly. You can skip code generation.

The CMake target `mrX::mrx` collects sources under `components/xvm/` and
`components/xvmgen/`. Guest projects must add the `--guest-inc-dir` root (default
`Include`) to their include path and compile `Call/*.c` below `--guest-src-dir`
(default `User`). For manual host builds, add the relevant `.c` files
and mrX's `include/` search path. Disable `MR_USE_COMPONENT_XVM_MARSHAL`
for the quick start below, which handles syscalls manually. See the
[VIDL compiler guide](documents/vidlc.md) for complete examples, array semantics and
error handling.

### Configuration options

| Option                                     | Type | Default | Description                                                                                  |
|--------------------------------------------|------|---------|----------------------------------------------------------------------------------------------|
| `MR_USE_COMPONENT_XVM`                     | bool | n       | XVM core master switch                                                                       |
| `MR_USE_COMPONENT_XVM_MARSHAL`             | bool | y       | Enable syscall marshalling and `mr_xvm_syscall()`; requires generated bindings                |
| `MR_CFG_XVM_SYSCALL_PARAM_NUM`             | int  | 7       | Syscall parameter slots: 3–64 with marshalling enabled, 1–64 otherwise                        |
| `MR_USE_COMPONENT_XVM_MMIO`                | bool | n       | Enable MMIO peripheral region mapping                                                        |
| `MR_CFG_XVM_MMIO_NUM`                      | int  | 8       | Maximum MMIO regions per VM instance, 1~64                                                   |
| `MR_USE_COMPONENT_XVM_DEBUG`               | bool | n       | Enable debug breakpoint table and probe step gate                                            |
| `MR_CFG_XVM_BREAKPOINT_NUM`                | int  | 16      | Breakpoint slots per VM, 1~64                                                                |
| `MR_USE_COMPONENT_XVM_GDB`                 | bool | n       | Enable the GDB RSP adapter (requires debug)                                                  |
| `MR_CFG_XVM_GDB_PACKET_SIZE`               | int  | 512     | GDB receive packet buffer size in bytes, 272~8192                                            |
| `MR_CFG_XVM_GDB_REPLY_SIZE`                | int  | 512     | GDB reply buffer size in bytes, 272~8192                                                     |
| `MR_USE_COMPONENT_XVM_RISCV32`             | bool | n       | Enable the RISC-V 32-bit ISA backend (requires `xvm-isa-riscv32`), registered as `"riscv32"` |
| `MR_USE_COMPONENT_XVM_RISCV32_C`           | bool | n       | Enable the RV32C compressed instruction extension                                            |
| `MR_USE_COMPONENT_XVM_RISCV32_LOOP_ACCEL`  | bool | y       | Enable tight-loop predecode acceleration (requires RISCV32)                                  |
| `MR_CFG_XVM_RISCV32_LOOP_CACHE_SIZE`       | int  | 32      | Maximum instructions per predecoded loop block, 5~64                                         |
| `MR_CFG_XVM_RISCV32_LOOP_MISS_SIZE`        | int  | 4       | Loop negative-cache entries, 1~16                                                            |
| `MR_USE_COMPONENT_XVM_RISCV32_LOOP_SHARED` | bool | y       | Use the shared loop pool; disable for per-instance private slots                             |
| `MR_CFG_XVM_RISCV32_LOOP_POOL_SIZE`        | int  | 32      | Shared loop pool header slots, 4~64                                                          |
| `MR_CFG_XVM_RISCV32_LOOP_ARENA_SIZE`       | int  | 256     | Shared loop micro-op arena capacity, 64~1024                                                 |
| `MR_CFG_XVM_RISCV32_LOOP_PRIVATE_SLOTS`    | int  | 1       | Private loop slots per instance when shared pool is off, 1~2                                 |

Alternatively declare the core package and the required ISA packages in the
project `packages.toml` and run `python scripts package sync`:

```toml
[packages]
xvm = { git = "https://github.com/mrXena/component-xvm.git", ref = "main" }
xvm-isa-riscv32 = { git = "https://github.com/mrXena/component-xvm.git", path = "isa/riscv32", ref = "main" }
```

Uninstall with `python scripts package uninstall xvm-isa-riscv32` and
`python scripts package uninstall xvm` as needed, then rerun
`python scripts kconfig`. Generated files are retained. For older bindings and
callback templates, see the [VIDL upgrade instructions](documents/vidlc.md).

After installation the offline reference is `components/xvm/README.md`. The
bundled GCC toolchain in `isa/riscv32/Compiler/` and the guest firmware template
in `isa/riscv32/Project/` stay in this component repository only; package
installation does not copy them into mrX.

## Quick start

Generate guest firmware with the template and toolchain in the companion ISA
package. Edit `isa/riscv32/Project/User/main.c`, for example to issue syscall 1:

```c
#include "Core/riscv32.h"
#include "Lib/syscall.h"

int main(void) {
    return syscall1(1, 9); /* triggers MR_XVM_RETURN_SYSCALL; host reply returns in a0 */
}
```

Build the firmware from `isa/riscv32/Project` (RV32IM by default; use
`firmware-c` when `MR_USE_COMPONENT_XVM_RISCV32_C` is enabled), then convert the
binary into a header for the host project with `Tools/bin2c.py`:

```bat
cd isa\riscv32\Project
StartBuild.bat firmware
python Tools\bin2c.py Firmware\Project.bin guest_image.h
```

`StartBuild.bat` uses the bundled `Compiler/riscv-none-elf-gcc` to produce
`Project/Firmware/Project.bin`; `guest_image.h` provides `guest_image[]` and
`GUEST_IMAGE_SIZE`. The template linker script places FLASH at `0x00000000` and
RAM at `0x20000000`.

Call `mr_user_init()` first (the `"riscv32"` backend registers itself through a
user initcall at `MR_INIT_LEVEL_MODULE`), then initialize and run the VM:

```c
#include <mrX/components/xvm/mr_xvm.h>
#include "guest_image.h" /* generated from Firmware/Project.bin */

#define GUEST_RAM_BASE                  (0x20000000UL)
#define GUEST_RAM_SIZE                  (2048U)

void run_guest(void) {
    mr_xvm_return_t exec_ret;
    mr_xvm_event_t event;
    mr_uint8_t data[GUEST_RAM_SIZE];
    mr_xvm_t xvm;
    mr_err_t ret;

    /* Initialize XVM */
    ret = mr_xvm_init(&xvm, "riscv32", data, GUEST_RAM_SIZE);
    if (ret != 0) {
        return;
    }

    /* Load guest image, PC starts at the reset vector 0 */
    ret = mr_xvm_load(&xvm, guest_image, GUEST_IMAGE_SIZE, GUEST_RAM_BASE);
    if (ret != 0) {
        mr_xvm_del(&xvm);
        return;
    }

    /* Execute XVM */
    while (1) {
        exec_ret = mr_xvm_execute(&xvm, &event, 100);
        if (exec_ret != MR_XVM_RETURN_SYSCALL) {
            /* MR_XVM_RETURN_NONE / MR_XVM_RETURN_EXCEPT / MR_XVM_RETURN_EXIT */
            break;
        }

        /* Handle syscall: event.syscall.nr comes from A7, param[0..6] from A0~A6 */
        *event.syscall.ret = 42;
        mr_xvm_resume(&xvm);
    }

    /* Delete XVM */
    mr_xvm_del(&xvm);
}
```

- `mr_xvm_init()` initializes a static VM and binds an ISA, returning
  `-MR_ENOENT` if the ISA is missing; `mr_xvm_create()` allocates the object and
  RAM on the heap.
- `mr_xvm_load()` clears RAM, resets the ISA, clears breakpoints and enters
  `RUNNING`; `mr_xvm_execute()` drives the guest within the step budget and
  returns `MR_XVM_RETURN_SYSCALL`, `MR_XVM_RETURN_EXCEPT`, `MR_XVM_RETURN_EXIT` or `MR_XVM_RETURN_NONE`.
- RISCV32 uses `A7` as the syscall number (0 exits) and `A0~A6` as
  `event.syscall.param[0..6]`. After the host writes `*event.syscall.ret` and
  calls `mr_xvm_resume()`, the next execution writes that value back to `A0`.
- Register access uses `mr_xvm_reg_load()` / `mr_xvm_reg_store()` (RISCV32: 0~31
  are `x0~x31`, 32 is `PC`); memory access uses `mr_xvm_datamem_load()` /
  `store()` / `map()`.

See [documents/xvm.md](documents/xvm.md) for the full API summary, state machine, MMIO,
loop cache and custom ISA documentation.

## Behavior and limitations

- **Separate image and RAM**: `image` is stored as a host pointer without
  copying and must stay valid while running. RISCV32 maps `[0, image_size)`
  read-only; the beginning of `data` holds CPU/CSR shadow state and the
  remainder is mapped writable from `entry`.
- **Step budget**: the `step` of `mr_xvm_execute()` is the budget of this
  execution loop rather than a strict count of retired instructions; external
  interrupts and guest trap entries also consume it. Calls outside the `RUNNING`
  state return `MR_XVM_RETURN_NONE` immediately.
- **Single-executor lock**: `mr_xvm_load()` and `mr_xvm_execute()` are
  serialized by a CAS lock. The lock does not protect `reg_*`, `datamem_*`,
  `interrupt` or debug interfaces; ensure the VM is paused or externally
  serialized when calling them.
- **Unlocked debug and GDB**: the debug layer and GDB session have no internal
  locks and must be driven serially with `mr_xvm_execute()` by the host.
- **Object lifetime**: when a VM is shared across contexts and might be deleted
  concurrently, call `mr_xvm_get()` before use and `mr_xvm_put()` afterwards.
- **Asynchronous syscalls**: when XVM runs on a different thread or workqueue
  from asynchronous services such as RPC, pause the VM after receiving
  `MR_XVM_RETURN_SYSCALL` and queue the request in a wait context; write the response
  back after the service completes and call `mr_xvm_resume()`. Register the
  context and wait state before submitting the request, never block inside XVM
  work waiting for completion, and do not reload the image or delete the VM
  while the `event.syscall` pointers are still in use.
- **Security scope**: XVM limits guests to explicitly mapped regions but is not
  declared a secure sandbox for malicious code; do not assume strong isolation
  for arbitrary untrusted input.

## Troubleshooting

- `mr_xvm_init()` returns `-MR_ENOENT`: the ISA is not registered. Check that
  `xvm-isa-riscv32` is installed and `MR_USE_COMPONENT_XVM_RISCV32` is enabled,
  and that `mr_user_init()` ran before creating the VM (the built-in ISA
  registers itself through a user initcall).
- `mr_xvm_load()` fails or hits the `entry >= image_size` assertion: image and
  RAM regions must not overlap. The template linker script places FLASH at
  `0x00000000` and RAM at `0x20000000`; pass the RAM origin as `entry`.
- Writing guest memory returns `-MR_EPERM`: the image region `[0, image_size)`
  is read-only. Cross-region `datamem_*` access is truncated at the current
  mapping boundary; advance in segments by the returned byte count.
- The VM stops making progress after a syscall: `MR_XVM_RETURN_SYSCALL` pauses the VM.
  Write `*event.syscall.ret` and call `mr_xvm_resume()` to continue; syscall
  number 0 is reserved for exit and returns `MR_XVM_RETURN_EXIT` directly.
- Breakpoints or GDB do not work: the debug layer and GDB stub have no internal
  locks and must be driven serially with `mr_xvm_execute()`. GDB packet buffers
  default to 512 bytes (minimum 272); adjust `MR_CFG_XVM_GDB_PACKET_SIZE` and
  `MR_CFG_XVM_GDB_REPLY_SIZE` for larger packets.
- Loop acceleration underperforms: tight-loop predecode is enabled by default
  and uses the global shared pool. For alternating dual hot loops, set
  `MR_CFG_XVM_RISCV32_LOOP_PRIVATE_SLOTS` to 2, or disable
  `MR_USE_COMPONENT_XVM_RISCV32_LOOP_SHARED` to use per-instance private slots.

## Local checks and CI

Use MinGW-w64 GCC (`win64` / `win32`) or MSYS2 CLANG64 (`win64-sanitizers`, with
ASan / UBSan enabled) on Windows. The `xvm` suite in `tests/xvm.c` covers core
lifecycle, the ISA registry, RV32IM/RV32C instructions, CSR/trap, external
interrupts, MMIO, loop predecode acceleration and end-to-end debug and GDB
behavior. Tests read this repository's working tree, install it into an isolated
framework snapshot and include uncommitted changes; CI installs both the core
package and the ISA package, but never installs `Compiler/` or `Project/` from
`isa/riscv32`.

Run from this repository with the mrX `develop` checkout at `../mrX` and the
required toolchain on PATH:

```bash
python -m pip install -r ../mrX/scripts/requirements.txt
python ci/run.py --list
python ci/run.py --mrx ../mrX --job win64
```

GitHub Actions runs `win64` and `win64-no-marshal` on pull requests. Pushes,
manual runs and the daily schedule also run `win32` and `win64-sanitizers`. Toolchains and
caches are described in
[mrX CI](https://github.com/mrXena/mrX/blob/develop/ci/README.md); this
component's verification details and failure triage are in
[ci/README.md](https://github.com/mrXena/component-xvm/blob/main/ci/README.md).

## Documentation

- [Package and documentation index](documents/README.md)
- [Virtual machine manual](documents/xvm.md) · [Debugger](documents/debug.md) · [GDB stub](documents/gdb.md) · [ISA toolchain and firmware template](https://github.com/mrXena/component-xvm/blob/main/isa/riscv32/README.md) · [Test sources](https://github.com/mrXena/component-xvm/blob/main/tests/xvm.c)
- [mrX · Integration](https://github.com/mrXena/mrX/blob/develop/documents/usage.md) · [Packages](https://github.com/mrXena/mrX/blob/develop/documents/scripts/package/package.md) · [Framework tests](https://github.com/mrXena/mrX/blob/develop/documents/tests/test.md)
- [Test matrix and tools](https://github.com/mrXena/component-xvm/blob/main/ci/README.md) · [GitHub Actions](https://github.com/mrXena/component-xvm/actions/workflows/ci.yml)

## License

[Apache-2.0](LICENSE)
