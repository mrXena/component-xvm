# component-xvm

<p align="left">
  <a href="https://github.com/mrXena/component-xvm/stargazers"><img src="https://img.shields.io/github/stars/mrXena/component-xvm?style=flat-square&logo=github&label=GitHub%20Stars" alt="GitHub stars"></a>
  <a href="https://github.com/mrXena/component-xvm/network/members"><img src="https://img.shields.io/github/forks/mrXena/component-xvm?style=flat-square&logo=github&label=GitHub%20Forks" alt="GitHub forks"></a>
  <a href="https://github.com/mrXena/component-xvm/actions/workflows/ci.yml"><img src="https://github.com/mrXena/component-xvm/actions/workflows/ci.yml/badge.svg?branch=main" alt="CI"></a>
  <a href="LICENSE"><img src="https://img.shields.io/badge/License-Apache--2.0-blue?style=flat-square" alt="License"></a>
  <img src="https://img.shields.io/badge/Language-C11-00599C?style=flat-square" alt="C11">
  <img src="https://img.shields.io/badge/Python-3.11+-3776AB?style=flat-square&logo=python&logoColor=white" alt="Python 3.11+">
</p>

[简体中文](README.md) | English

An optional [mrX](https://github.com/mrXena/mrX) component providing an extensible,
step-scheduled virtual machine framework (XVM). Guests interact with the host
through syscall and exception events, and instruction-set architectures (ISAs)
are registered at runtime. The core package `xvm` provides the scheduling
framework, MMIO mapping, the debug layer and a GDB Remote Serial Protocol stub.
ISA backends are separate packages: this repository currently ships the
`xvm-isa-riscv32` package under `isa/riscv32`, providing RV32IM, machine-mode
CSR/trap handling, external interrupt injection, optional RV32C compressed
instructions and tight-loop predecode acceleration.

[Features](#features) · [Installation and configuration](#installation-and-configuration) · [Quick start](#quick-start) · [Behavior and limitations](#behavior-and-limitations) · [Documentation](#documentation) · [Local checks and CI](#local-checks-and-ci)

## Features

| Application need              | Entry                              | Notes                                                                     |
|-------------------------------|------------------------------------|---------------------------------------------------------------------------|
| Create and run a VM           | [mr_xvm.h](#quick-start)           | Bind an ISA, load a read-only image and writable RAM, execute by budget   |
| Host/guest interaction        | `mr_xvm_execute()`                 | Returns syscall, exception, exit or budget-exhausted events               |
| Memory-mapped peripherals     | `mr_xvm_mmio_register()`           | Optional MMIO callbacks, up to `MR_CFG_XVM_MMIO_NUM` regions              |
| Breakpoints, stepping, pause  | [docs/debug.md](docs/debug.md)     | Address breakpoint table and probe step gate without modifying the guest  |
| Remote debugging              | [docs/gdb.md](docs/gdb.md)         | GDB RSP adapter; the host only supplies byte transport callbacks          |
| Custom instruction sets       | `mr_xvm_isa_register()`            | Implement `mr_xvm_isa_ops_t` and register it at runtime                   |
| RISC-V 32-bit guests          | `mr_xvm_init(xvm, "riscv32", ...)` | RV32IM, optional RV32C, CSR/trap, external interrupts and loop acceleration |

## Installation and configuration

Prepare Python 3.11+ and Git and run in the mrX `develop` root. The example uses
`main`; pin the full commit ID in production projects. Install the required core
package `xvm` first, then install only the ISA packages you need. The current
ISA package is `xvm-isa-riscv32` at repository path `isa/riscv32`:

```bash
python -m pip install -r scripts/requirements.txt
python scripts package install https://github.com/mrXena/component-xvm.git --ref main
python scripts package install https://github.com/mrXena/component-xvm.git --path isa/riscv32 --ref main
python scripts package status --check
python scripts kconfig
```

The core package and each ISA package are installed and removed independently:
projects that only need the framework or a custom ISA can skip
`xvm-isa-riscv32`, in which case the `"riscv32"` backend and its Kconfig options
are unavailable. The bundled GCC toolchain in `isa/riscv32/Compiler/` and the
guest firmware template in `isa/riscv32/Project/` stay in this component
repository only; package installation does not copy them into mrX.

Enable `Use XVM` and the required features under the `XVM: Virtual machine` menu.
All options default to off. The CMake target `mrX::mrx` automatically collects
sources under `components/xvm/`; when maintaining a project manually, add the
`.c` files under that directory recursively and add mrX's `include/` directory
to the header search path. Without an ISA package only the core sources are
compiled.

### Configuration options

| Option                                      | Type | Default | Description                                                                 |
|---------------------------------------------|------|---------|-----------------------------------------------------------------------------|
| `MR_USE_COMPONENT_XVM`                      | bool | n       | XVM core master switch                                                      |
| `MR_CFG_XVM_SYSCALL_PARAM_NUM`              | int  | 7       | Syscall event parameter pointer slots, 1~64                                 |
| `MR_USE_COMPONENT_XVM_MMIO`                 | bool | n       | Enable MMIO peripheral region mapping                                       |
| `MR_CFG_XVM_MMIO_NUM`                       | int  | 8       | Maximum MMIO regions per VM instance, 1~64                                  |
| `MR_USE_COMPONENT_XVM_DEBUG`                | bool | n       | Enable debug breakpoint table and probe step gate                           |
| `MR_CFG_XVM_BREAKPOINT_NUM`                 | int  | 16      | Breakpoint slots per VM, 1~64                                               |
| `MR_USE_COMPONENT_XVM_GDB`                  | bool | n       | Enable the GDB RSP adapter (requires debug)                                 |
| `MR_CFG_XVM_GDB_PACKET_SIZE`                | int  | 512     | GDB receive packet buffer size in bytes, 272~8192                           |
| `MR_CFG_XVM_GDB_REPLY_SIZE`                 | int  | 512     | GDB reply buffer size in bytes, 272~8192                                    |
| `MR_USE_COMPONENT_XVM_RISCV32`              | bool | n       | Enable the RISC-V 32-bit ISA backend (requires `xvm-isa-riscv32`), registered as `"riscv32"` |
| `MR_USE_COMPONENT_XVM_RISCV32_C`            | bool | n       | Enable the RV32C compressed instruction extension                           |
| `MR_USE_COMPONENT_XVM_RISCV32_LOOP_ACCEL`   | bool | y       | Enable tight-loop predecode acceleration (requires RISCV32)                 |
| `MR_CFG_XVM_RISCV32_LOOP_CACHE_SIZE`        | int  | 32      | Maximum instructions per predecoded loop block, 5~64                        |
| `MR_CFG_XVM_RISCV32_LOOP_MISS_SIZE`         | int  | 4       | Loop negative-cache entries, 1~16                                           |
| `MR_USE_COMPONENT_XVM_RISCV32_LOOP_SHARED`  | bool | y       | Use the shared loop pool; disable for per-instance private slots            |
| `MR_CFG_XVM_RISCV32_LOOP_POOL_SIZE`         | int  | 32      | Shared loop pool header slots, 4~64                                         |
| `MR_CFG_XVM_RISCV32_LOOP_ARENA_SIZE`        | int  | 256     | Shared loop micro-op arena capacity, 64~1024                                |
| `MR_CFG_XVM_RISCV32_LOOP_PRIVATE_SLOTS`     | int  | 1       | Private loop slots per instance when shared pool is off, 1~2                |

Alternatively declare the core package and the required ISA packages in the
project `packages.toml` and run `python scripts package sync`:

```toml
[packages]
xvm = { git = "https://github.com/mrXena/component-xvm.git", ref = "main" }
xvm-isa-riscv32 = { git = "https://github.com/mrXena/component-xvm.git", path = "isa/riscv32", ref = "main" }
```

Uninstall with `python scripts package uninstall xvm-isa-riscv32` and
`python scripts package uninstall xvm` as needed, then rerun
`python scripts kconfig`.

## Quick start

Generate guest firmware with the template and toolchain in the companion ISA
package. Edit `isa/riscv32/Project/User/main.c`, for example to issue syscall 1:

```c
#include "Core/riscv32.h"
#include "Lib/syscall.h"

int main(void) {
    return syscall1(1, 9); /* triggers MR_XVM_SYSCALL; host reply returns in a0 */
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

void run_guest(void) {
    mr_uint8_t data[2048];
    mr_xvm_t xvm;
    mr_xvm_event_t event = {0};

    if (mr_xvm_init(&xvm, "riscv32", data, sizeof(data)) != 0) {
        return;
    }
    /* entry matches the linker.ld RAM origin; data begins with RISCV32 core_t */
    if (mr_xvm_load(&xvm, guest_image, GUEST_IMAGE_SIZE, 0x20000000UL) != 0) {
        mr_xvm_del(&xvm);
        return;
    }

    for (;;) {
        mr_xvm_return_t er = mr_xvm_execute(&xvm, &event, 100);
        if (er == MR_XVM_SYSCALL) {
            /* event.syscall.nr comes from A7; param[0..6] from A0~A6 */
            *event.syscall.ret = 42;
            mr_xvm_resume(&xvm);
            continue;
        }
        break; /* MR_XVM_NONE / MR_XVM_EXCEPT / MR_XVM_EXIT */
    }
    mr_xvm_del(&xvm);
}
```

- `mr_xvm_init()` initializes a static VM and binds an ISA, returning `-MR_ENOENT` if the ISA is missing; `mr_xvm_create()` allocates the object and RAM on the heap.
- `mr_xvm_load()` clears RAM, resets the ISA, clears breakpoints and enters `RUNNING`; `mr_xvm_execute()` drives the guest within the step budget and returns `MR_XVM_SYSCALL`, `MR_XVM_EXCEPT`, `MR_XVM_EXIT` or `MR_XVM_NONE`.
- RISCV32 uses `A7` as the syscall number (0 exits) and `A0~A6` as `event.syscall.param[0..6]`. After the host writes `*event.syscall.ret` and calls `mr_xvm_resume()`, the next execution writes that value back to `A0`.
- Register access uses `mr_xvm_reg_load()` / `mr_xvm_reg_store()` (RISCV32: 0~31 are `x0~x31`, 32 is `PC`); memory access uses `mr_xvm_datamem_load()` / `store()` / `map()`.

See [docs/xvm.md](docs/xvm.md) for the full API summary, state machine, MMIO,
loop cache and custom ISA documentation.

## Behavior and limitations

- **Separate image and RAM**: `image` is stored as a host pointer without copying and must stay valid while running. RISCV32 maps `[0, image_size)` read-only; the beginning of `data` holds CPU/CSR shadow state and the remainder is mapped writable from `entry`.
- **Single-executor lock**: `mr_xvm_load()` and `mr_xvm_execute()` are serialized by a CAS lock. The lock does not protect `reg_*`, `datamem_*`, `interrupt` or debug interfaces; ensure the VM is paused or externally serialized when calling them.
- **Object lifetime**: when a VM is shared across contexts and might be deleted concurrently, call `mr_xvm_get()` before use and `mr_xvm_put()` afterwards.
- **Unlocked debug and GDB**: the debug layer and GDB session have no internal locks and must be driven serially with `mr_xvm_execute()` by the host.
- **Security scope**: XVM limits guests to explicitly mapped regions but is not declared a secure sandbox for malicious code; do not assume strong isolation for arbitrary untrusted input.

## Documentation

- [Virtual machine (XVM)](docs/xvm.md): state machine, return events, memory layout, MMIO, API summary and internals
- [Debugger (Debug)](docs/debug.md): probe step gate, breakpoint table and callback constraints
- [GDB stub (Gdb)](docs/gdb.md): RSP command support, session states and transport contract
- [RISC-V32 ISA toolchain and firmware template](isa/riscv32/README.md): bundled GCC, linker script, startup code and sample project
- [mrX integration guide](https://github.com/mrXena/mrX/blob/develop/document/usage.md) · [Package manager](https://github.com/mrXena/mrX/blob/develop/document/scripts/package/package.md)

## Local checks and CI

Use MinGW-w64 GCC (`win64` / `win32`) or MSYS2 CLANG64 (`win64-sanitizers`) on
Windows. Tests read this repository's working tree, install it into an isolated
framework snapshot and include uncommitted changes. From the repository root:

```bash
python -m pip install -r ../mrX/scripts/requirements.txt
python ci/run.py --list
python ci/run.py --mrx ../mrX --job win64
```

`tests/xvm.c` covers core lifecycle, RV32IM/RV32C instructions, CSR/trap,
interrupts, MMIO, loop acceleration, the debug layer and the GDB stub. CI installs
both the core package `xvm` and the ISA package `xvm-isa-riscv32`, but never
installs `Compiler/` or `Project/` from `isa/riscv32`. GitHub Actions runs
`win64` on pull requests and `win64`, `win32` and `win64-sanitizers` on pushes,
manual runs and the daily schedule.
Toolchains and caches are described in
[mrX CI](https://github.com/mrXena/mrX/blob/develop/ci/README.md); this component's
verification guide is in [ci/README.md](ci/README.md).
