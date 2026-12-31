# component-xvm

<p align="left">
  <a href="https://github.com/mrXena/component-xvm/stargazers"><img src="https://img.shields.io/github/stars/mrXena/component-xvm?style=flat-square&logo=github&label=GitHub%20Stars" alt="GitHub stars"></a>
  <a href="https://github.com/mrXena/component-xvm/network/members"><img src="https://img.shields.io/github/forks/mrXena/component-xvm?style=flat-square&logo=github&label=GitHub%20Forks" alt="GitHub forks"></a>
  <a href="https://github.com/mrXena/component-xvm/actions/workflows/ci.yml"><img src="https://img.shields.io/github/actions/workflow/status/mrXena/component-xvm/ci.yml?branch=main&style=flat-square&label=CI" alt="CI"></a>
  <a href="LICENSE"><img src="https://img.shields.io/badge/License-Apache--2.0-blue?style=flat-square" alt="License"></a>
  <img src="https://img.shields.io/badge/Language-C99-00599C?style=flat-square" alt="Language">
  <img src="https://img.shields.io/badge/Python-3.11+-3776AB?style=flat-square&logo=python&logoColor=white" alt="Python">
</p>

[简体中文](README.md) | English

**component-xvm** is an optional extensible virtual machine component for [mrX](https://github.com/mrXena/mrX). The host allocates guest memory, schedules execution in step batches, and handles syscalls, MMIO, and exceptions—running the same RV32 image on both MCUs and PCs.

## Architecture Overview

```text
  +-------------------------------+   +-------------------------------+
  | Host Application (mrX)        |   | Guest Firmware (RV32)         |
  | mr_xvm_execute(vm, ev, step)  |   | main()                        |
  +---------------+---------------+   +---------------+---------------+
                  |                                   |
                  v                                   v
  +-------------------------------------------------------------------+
  |               component-xvm (installed to components/)            |
  |  +--------------------------+----------------------------------+  |
  |  | XVM core (xvm)           | ISA: "riscv32" (xvm-isa-riscv32) |  |
  |  | Lifecycle / MMIO / Debug | RV32IM / RV32IMC / CSR / IRQ     |  |
  |  +--------------------------+----------------------------------+  |
  +---------------+---------------+---------------+-------------------+
                  |               |               |
           SYSCALL (ECALL)   MMIO (load/store)   GDB (RSP stub)
                  v               v               v
            Host service     Device model    Debug probe / client
```

## Key Features

- **Cooperative Step Scheduling**: Static or dynamic instances pause automatically on syscalls so the host can service I/O or schedule other tasks before calling `mr_xvm_resume()`.
- **RV32 Backend**: RV32IM, optional RV32C, machine-mode CSRs, exceptions, interrupts, and loop acceleration (`xvm-isa-riscv32`).
- **Two Syscall Modes**: Raw parameter-slot syscalls or [VIDL](documents/vidlc.md)-generated guest wrappers and host dispatchers.
- **MMIO & Custom ISA Extensions**: Register MMIO address ranges and custom ISA backends by name.
- **Debug Probe & GDB Stub**: Address breakpoints, single-stepping, register/memory inspection, and RSP over host UART or TCP.

## Directory Structure

```text
component-xvm/
├── include/         # Public XVM headers and Kconfig
├── src/             # Execution control, ISA registry, debug probe, GDB stub
├── isa/riscv32/     # RV32 backend package, guest Project/, and Compiler/
├── scripts/vidlc/   # VIDL interface compiler plugin
├── documents/       # Manuals and interface docs (Chinese)
├── tests/           # C tests, VIDL specs, and Python tests
├── ci/              # Cross-repo CI runner
└── package.toml     # Core install manifest (package xvm)
```

## Quick Start

- **Prerequisites**: Python 3.11+, Git, and an initialized `mrX` workspace (building the guest firmware requires the cross-compiler included in `isa/riscv32/Compiler/`).
- **Working directory**: Run steps 1–3 from the **`mrX/` root directory**, assuming `component-xvm/` sits next to `mrX/`.

### 1. Install Host Tool Dependencies

```bash
python -m pip install -r scripts/requirements.txt
```

### 2. Install XVM Core and RV32 Backend

```bash
python scripts package install ../component-xvm
python scripts package install ../component-xvm --path isa/riscv32
```

> You can also install from Git or declare both in `packages.toml` and run `python scripts package sync` (see [Integration Guide](documents/usage.md#安装组件)):
>
> ```toml
> [packages]
> xvm = { git = "https://github.com/mrXena/component-xvm.git", ref = "main" }
> xvm-isa-riscv32 = { git = "https://github.com/mrXena/component-xvm.git", path = "isa/riscv32", ref = "main" }
> ```

### 3. Configure Kconfig

```bash
python scripts kconfig
```

Under `XVM: Virtual machine`, enable `Use XVM` and `Use RISC-V32`, then choose the syscall mode:

| Mode | `MR_USE_COMPONENT_XVM_MARSHAL` | Notes |
|:---|:---|:---|
| Raw syscall (example below) | Off (default) | Read/write `event.syscall` directly; no codegen needed |
| [VIDL interface](documents/vidlc.md) | **On** | Run `python scripts vidlc syscall.vidl` to generate bindings |

### 4. Build the Guest Image

Update `component-xvm/isa/riscv32/Project/User/main.c`:

```c
#include "Lib/syscall.h"

int main(void) {
    /* Call syscall #1 with arg 9; host adds 33 and guest exits with 42 */
    return syscall1(1, 9);
}
```

From Windows Command Prompt, build the firmware and convert it to a C header (copy `guest_image.h` next to your host source file):

```bat
cd ..\component-xvm\isa\riscv32\Project
StartBuild.bat firmware
python Tools\bin2c.py Firmware\Project.bin guest_image.h
```

### 5. Run the Guest on the Host

Call `mr_user_init()` once to register the ISA backend, then call `run_guest()` to execute the image and verify exit code `42` (full guide: [Running the Guest](documents/usage.md#运行客户机)):

```c
#include <mrX/components/xvm/mr_xvm.h>
#include "guest_image.h"

#define GUEST_RAM_BASE                  (0x20000000UL)

mr_err_t run_guest(void) {
    /* Guest RAM workspace */
    static mr_uint8_t data[4096];
    mr_xvm_return_t reason;
    mr_xvm_event_t event;
    mr_uint64_t code;
    mr_uint32_t i;
    mr_err_t ret;
    mr_xvm_t vm;

    /* 1. Initialize an RV32 VM instance */
    ret = mr_xvm_init(&vm, "riscv32", data, sizeof(data));
    if (ret != 0) {
        return ret;
    }

    /* 2. Load the guest image and set guest RAM base address */
    ret = mr_xvm_load(&vm, guest_image, GUEST_IMAGE_SIZE, GUEST_RAM_BASE);
    if (ret != 0) {
        goto _exit;
    }

    /* 3. Execute in step batches (up to 100 steps per batch) */
    for (i = 0; i < 100U; i++) {
        reason = mr_xvm_execute(&vm, &event, 100U);
        if (reason == MR_XVM_RETURN_NONE) {
            /* Step budget exhausted; keep scheduling */
            continue;
        }
        if (reason == MR_XVM_RETURN_EXIT) {
            /* 4. Guest exited; read and verify exit code from register 10 (a0) */
            ret = mr_xvm_reg_load(&vm, 10, &code);
            if ((ret == 0) && (code != 42U)) {
                ret = -MR_EIO;
            }
            goto _exit;
        }
        if (reason != MR_XVM_RETURN_SYSCALL || event.syscall.nr != 1U) {
            ret = -MR_EIO;
            goto _exit;
        }

        /* 5. Handle syscall #1: write (param[0] + 33) to ret and resume */
        *event.syscall.ret = *event.syscall.param[0] + 33U;
        ret = mr_xvm_resume(&vm);
        if (ret != 0) {
            goto _exit;
        }
    }
    ret = -MR_ETIMEDOUT;
_exit:
    /* 6. Release VM instance resources */
    mr_xvm_del(&vm);
    return ret;
}
```

> To pass structs, strings, or arrays, see [VIDL Quick Start](documents/vidlc.md#快速上手) for the `calc_add(9, 33)` version.

## Semantics & Limitations

- `MR_XVM_RETURN_NONE` means the step budget expired with no new event; keep scheduling, or check instance state and debug probe gates if no progress is made.
- RV32 boots from PC `0`; `entry` in `mr_xvm_load()` sets guest RAM base. Keep the image buffer valid and read-only while running.
- Serialize access to any single VM instance. Untrusted guest firmware requires additional isolation.

## Troubleshooting

| Symptom | Check |
|:---|:---|
| `mr_xvm_init()` returns `-MR_ENOENT` | Verify RV32 is installed and enabled, linker sections are kept, and `mr_user_init()` ran first |
| Missing `mr_xvmgen.h` or `mr_xvm_riscv32_marshal` | Disable `MR_USE_COMPONENT_XVM_MARSHAL` for raw syscalls, or generate and compile VIDL host bindings |
| Guest faults or times out | Check RAM size, linker script, image, and RV32C config; inspect reg 32 (PC) or [attach GDB](documents/gdb.md#连接-gdb) |

## Local Verification & CI

Run from this repository root with `mrX` checked out at `../mrX` and MinGW-w64 GCC installed:

```bash
python ci/run.py --check
python ci/run.py --mrx ../mrX --job win64
python ci/run.py --mrx ../mrX --job win64-no-marshal
```

## Documentation Navigation

| Category | Documents | Description |
|:---|:---|:---|
| **Getting Started** | [Docs Index](documents/README.md) · [Integration Guide](documents/usage.md) | Full install, build, run, and uninstall steps (Chinese) |
| **Core & Interfaces** | [Execution & Memory](documents/xvm.md) · [API Reference](documents/xvm.md#api-速查) · [RV32 Backend](https://github.com/mrXena/component-xvm/blob/main/isa/riscv32/README.md) | Lifecycle, MMIO, custom ISA, and backend details |
| **VIDL Compiler** | [VIDL Manual](documents/vidlc.md) · [Add Example](documents/vidlc.md#快速上手) · [Binding Tests](documents/vidlc-tests.md) | Interface syntax, codegen, and cross-compile tests |
| **Debugging** | [Debug Probe](documents/debug.md) · [GDB Remote Debug](documents/gdb.md) | Breakpoints, stepping, RSP stub, and attach guide |
| **Verification & CI** | [CI Matrix & Toolchains](https://github.com/mrXena/component-xvm/blob/main/ci/README.md) · [GitHub Actions](https://github.com/mrXena/component-xvm/actions/workflows/ci.yml) | Local verification jobs and CI status |

## License

This project is licensed under the [Apache-2.0](LICENSE) License.
