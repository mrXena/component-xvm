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

**XVM** is an optional virtual machine component for [mrX](https://github.com/mrXena/mrX). The host allocates memory for guest firmware, runs it in bounded batches and handles system calls, exceptions and exit events. An MCU and a PC can run the same RV32 image.

[Quick Start](#quick-start) · [Documentation](documents/README.md) · [Local checks and CI](#local-checks-and-ci)

## Architecture Overview

```text
Host application                              Guest firmware
  mr_xvm_execute(xvm, event, step)               main()
            |                                      |
       XVM core  ---- ISA: "riscv32" --------> RV32IM / RV32IMC
            |                                      |
       Host service <---- SYSCALL ---------------- ECALL
       Device model <---- MMIO ------------------- load / store
       GDB client   <---- RSP stub + debug probe
```

The host calls `mr_xvm_execute()` to run each batch. A system call pauses the guest. The host handles the request and decides when to call `mr_xvm_resume()`. Other instances can run while a device response is pending.

## Key Features

| Task | Interface | Capabilities |
|---|---|---|
| Run firmware | [XVM core](documents/xvm.md) | Static or dynamic instances, image loading, step budgets, pause and resume |
| Execute RISC-V code | [RV32 backend](https://github.com/mrXena/component-xvm/blob/main/isa/riscv32/README.md) | RV32IM, optional RV32C, machine-mode CSRs, traps, PLIC, CLINT and loop acceleration |
| Call host services | [VIDL compiler](documents/vidlc.md) | Generate host dispatch and guest wrappers, or handle raw events directly |
| Model devices or add an ISA | [MMIO and ISA](documents/xvm.md) | Register peripheral callbacks by address and ISA backends by name |
| Inspect a guest | [Debug probe](documents/debug.md) · [GDB](documents/gdb.md) | Address breakpoints, stepping, register and memory access over a host-provided transport |

## Directory Structure

```text
component-xvm/
├── include/         # Public headers and Kconfig
├── src/             # Execution, ISA registry, debug probe and GDB stub
├── isa/riscv32/     # Backend package, guest Project/ and Compiler/
├── scripts/vidlc/   # Host and guest C code generator
├── documents/       # Guides and API contracts
├── tests/           # C tests, VIDL fixtures and Python tests
├── ci/              # Integration test runner
└── package.toml     # Core package manifest
```

## Installation and configuration

Use Python 3.11+, Git and an [mrX checkout](https://github.com/mrXena/mrX/tree/develop) with support for `[scripts]` in package manifests. Keep both repositories side by side so that you can build the guest from the component checkout. Skip the first clone if you already have mrX.

```bash
git clone -b develop https://github.com/mrXena/mrX.git mrX
git clone -b main https://github.com/mrXena/component-xvm.git component-xvm
cd mrX
python -m pip install -r scripts/requirements.txt
python scripts package install ../component-xvm
python scripts package install ../component-xvm --path isa/riscv32
python scripts package status --check
python scripts kconfig
```

`xvm` supplies the core and the `vidlc` command. `xvm-isa-riscv32` registers the `"riscv32"` backend. A custom ISA can use the core alone. The guest project and cross compiler stay in the source checkout. See the [integration guide](documents/usage.md) for Git installation, version pinning and removal.

Under `XVM: Virtual machine`, enable `Use XVM` and `Use RISC-V32`. Choose how to handle system calls:

| Mode | `MR_USE_COMPONENT_XVM_MARSHAL` | Before building the host |
|---|---|---|
| Quick start below | **Off** | Handle `event.syscall` directly. No generated bindings required. |
| [VIDL](documents/vidlc.md) | On (default) | Run `python scripts vidlc syscall.vidl`, implement the callbacks and compile them into the host. |

Configure the platform port and initialization sections as described in the [mrX integration guide](https://github.com/mrXena/mrX/blob/develop/documents/usage.md). The `mrX::mrx` CMake target collects C sources under `components/`.

## Quick Start

The guest sends `9` to the host. The host adds `33`, and the guest exits with `42`.

### 1. Build the guest

Use this entry point in `isa/riscv32/Project/User/main.c` in the component checkout:

```c
#include "Lib/syscall.h"

int main(void) {
    return syscall1(1, 9);
}
```

From the **component-xvm root**, run these commands in Windows Command Prompt. The presets require CMake 3.20+ and `mingw32-make` and use the bundled RISC-V GCC by default.

```bat
cd isa\riscv32\Project
StartBuild.bat firmware
python Tools\bin2c.py Firmware\Project.bin guest_image.h
```

Place `guest_image.h` next to the host source below. It defines the `guest_image[]` byte array and `GUEST_IMAGE_SIZE`.

### 2. Run the host

Call `mr_user_init()` once during host startup, then call `run_guest()`. This example has a single static workspace and allows up to 100 batches of 100 steps each.

```c
#include <mrX/components/xvm/mr_xvm.h>
#include "guest_image.h"

#define GUEST_RAM_BASE                  (0x20000000UL)

mr_err_t run_guest(void) {
    static mr_uint8_t data[4096];
    mr_xvm_return_t reason;
    mr_xvm_event_t event;
    mr_uint64_t code;
    mr_uint32_t i;
    mr_err_t ret;
    mr_xvm_t vm;

    /* Load the guest */
    ret = mr_xvm_init(&vm, "riscv32", data, sizeof(data));
    if (ret != 0) {
        return ret;
    }
    ret = mr_xvm_load(&vm, guest_image, GUEST_IMAGE_SIZE, GUEST_RAM_BASE);
    if (ret != 0) {
        goto _exit;
    }

    /* Run one batch at a time */
    for (i = 0; i < 100U; i++) {
        reason = mr_xvm_execute(&vm, &event, 100U);
        if (reason == MR_XVM_RETURN_NONE) {
            continue;
        }
        if (reason == MR_XVM_RETURN_EXIT) {
            ret = mr_xvm_reg_load(&vm, 10, &code);
            if ((ret == 0) && (code != 42U)) {
                ret = -MR_EIO;
            }
            goto _exit;
        }
        if (reason != MR_XVM_RETURN_SYSCALL) {
            ret = -MR_EIO;
            goto _exit;
        }

#if defined(MR_USE_COMPONENT_XVM_MARSHAL)
        ret = mr_xvm_syscall(&vm, &event.syscall, MR_NULL);
        if (ret != 0) {
            goto _exit;
        }
#else
        if (event.syscall.nr != 1U) {
            ret = -MR_ENOSYS;
            goto _exit;
        }
        *event.syscall.ret = *event.syscall.param[0] + 33U;
#endif /* defined(MR_USE_COMPONENT_XVM_MARSHAL) */
        ret = mr_xvm_resume(&vm);
        if (ret != 0) {
            goto _exit;
        }
    }
    ret = -MR_ETIMEDOUT;
_exit:
    mr_xvm_del(&vm);
    return ret;
}
```

**Expected result:** `run_guest()` returns `0`. When `main` returns, the startup code exits with `a7 = 0` and leaves the exit code in `a0` (register 10). The host verifies `42` directly. No serial output is required.

To use the [VIDL example](documents/vidlc.md#快速上手), enable marshalling, generate the bindings, implement `calc.add` and rebuild the guest with `calc_add(9, 33)`. The same host loop handles both examples. The raw example and the default VIDL gateway both use syscall 1 with different arguments, so match the guest image to the host configuration.

## Behavior and limitations

- `MR_XVM_RETURN_NONE` means no new event was delivered. Schedule another batch after budget exhaustion; check the VM state and debug gate if it stops making progress. Interrupt and trap entry can consume steps.
- RV32 starts at PC `0`. The `entry` argument of `mr_xvm_load` is the **guest RAM base**. Keep the image alive and immutable. Allow space for alignment and CPU state in the data buffer.
- Serialize access to each instance. See the [runtime guide](documents/xvm.md) for references, asynchronous calls and reloads. Use additional isolation when handling untrusted firmware.

## Troubleshooting

| Symptom | What to check |
|---|---|
| `mr_xvm_init` returns `-MR_ENOENT` | Install and enable the ISA, retain initcall sections and call `mr_user_init()` before creating the VM. |
| Missing `mr_xvmgen.h` or `mr_xvm_riscv32_marshal` | Disable marshalling for this example, or generate and build the host bindings for VIDL. |
| The first batch returns without exiting | Check `event.none.step`, the VM status and the probe gate. The guest may need another batch. |
| Guest traps or times out | Check RAM capacity, the linker script, the image and the RV32C setting. Read register 32 for the PC. |

## Local checks and CI

Run from the **component-xvm root** with mrX in `../mrX`. Windows jobs require MinGW-w64. The optional compiled guest test also needs a cross compiler.

```bash
python ci/run.py --check
python ci/run.py --mrx ../mrX --job win64
python ci/run.py --mrx ../mrX --job win64-no-marshal
```

Pull requests run both jobs. Pushes, manual runs and daily checks also cover Win32, ASan and UBSan. See the [CI guide](https://github.com/mrXena/component-xvm/blob/main/ci/README.md).

## Documentation Navigation

The detailed guides are in Chinese:

- [Documentation index](documents/README.md) · [Integration guide](documents/usage.md) · [Execution, memory and ISA](documents/xvm.md) · [RV32 guest project](https://github.com/mrXena/component-xvm/blob/main/isa/riscv32/README.md)
- [VIDL syntax and examples](documents/vidlc.md) · [Binding tests](documents/vidlc-tests.md)
- [Breakpoints and stepping](documents/debug.md) · [GDB remote debugging](documents/gdb.md)
- [Test matrix and tools](https://github.com/mrXena/component-xvm/blob/main/ci/README.md) · [GitHub Actions](https://github.com/mrXena/component-xvm/actions/workflows/ci.yml)

## License

[Apache-2.0](LICENSE)
