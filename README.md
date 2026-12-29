# component-xvm

<p align="left">
  <a href="https://github.com/mrXena/component-xvm/stargazers"><img src="https://img.shields.io/github/stars/mrXena/component-xvm?style=flat-square&logo=github&label=GitHub%20Stars" alt="GitHub stars"></a>
  <a href="https://github.com/mrXena/component-xvm/network/members"><img src="https://img.shields.io/github/forks/mrXena/component-xvm?style=flat-square&logo=github&label=GitHub%20Forks" alt="GitHub forks"></a>
  <a href="https://github.com/mrXena/component-xvm/actions/workflows/ci.yml"><img src="https://github.com/mrXena/component-xvm/actions/workflows/ci.yml/badge.svg?branch=main" alt="CI"></a>
  <a href="LICENSE"><img src="https://img.shields.io/badge/License-Apache--2.0-blue?style=flat-square" alt="License"></a>
  <img src="https://img.shields.io/badge/Language-C11-00599C?style=flat-square" alt="C11">
  <img src="https://img.shields.io/badge/Python-3.11+-3776AB?style=flat-square&logo=python&logoColor=white" alt="Python 3.11+">
</p>

简体中文 | [English](README_en.md)

[mrX](https://github.com/mrXena/mrX) 的可选组件，提供按指令步数调度的可扩展虚拟机框架
（XVM）：客户机通过系统调用和异常事件与宿主交互，指令集架构（ISA）以运行期注册方式
插拔。核心包 `xvm` 提供调度框架、MMIO 映射、调试器与 GDB 远程串口协议桩；ISA 后端以独立
包提供，当前仓库包含 `"riscv32"` 包（`xvm-isa-riscv32`，位于 `isa/riscv32`），提供
RV32IM 指令集、机器模式 CSR/trap、外部中断注入、可选 RV32C 压缩指令与紧循环预解码加速。

[功能概览](#功能概览) · [安装与配置](#安装与配置) · [快速上手](#快速上手) · [行为与约束](#行为与约束) · [详细文档](#详细文档) · [本地检查与 CI](#本地检查与-ci)

## 功能概览

| 应用需求                 | 入口                                       | 说明                                                                 |
|--------------------------|--------------------------------------------|----------------------------------------------------------------------|
| 创建并运行虚拟机         | [mr_xvm.h](#快速上手)                      | 绑定 ISA，加载只读镜像与可写 RAM，按步数预算执行                     |
| 宿主与客户机交互         | `mr_xvm_execute()`                         | 返回系统调用、异常、退出或预算耗尽事件                               |
| 外设寄存器映射           | `mr_xvm_mmio_register()`                   | 可选 MMIO 区域回调，最多 `MR_CFG_XVM_MMIO_NUM` 个区域                |
| 断点、单步与暂停         | [debug.md](docs/debug.md)                  | 地址断点表与探针步进门控，无需修改客户机代码                         |
| 远程调试                 | [gdb.md](docs/gdb.md)                      | GDB RSP 适配器，宿主只需注入字节收发回调                             |
| 自定义指令集             | `mr_xvm_isa_register()`                    | 实现 `mr_xvm_isa_ops_t` 并在运行期注册                               |
| RISC-V 32 客户机         | `mr_xvm_init(xvm, "riscv32", ...)`         | RV32IM、可选 RV32C、CSR/trap、外部中断与紧循环预解码加速             |

## 安装与配置

准备 Python 3.11+ 和 Git，在 mrX `develop` 根目录执行。示例使用 `main`，正式工程建议固定完整提交 ID。
先安装必需的核心包 `xvm`，再按需安装 ISA 包。当前提供独立包 `xvm-isa-riscv32`（仓库内路径 `isa/riscv32`）：

```bash
python -m pip install -r scripts/requirements.txt
python scripts package install https://github.com/mrXena/component-xvm.git --ref main
python scripts package install https://github.com/mrXena/component-xvm.git --path isa/riscv32 --ref main
python scripts package status --check
python scripts kconfig
```

核心包与 ISA 包分开安装和卸载：只需要框架或自定义 ISA 时可以不安装 `xvm-isa-riscv32`；
未安装该包时 `"riscv32"` 后端及对应 Kconfig 选项不可用。`isa/riscv32` 目录中的 `Compiler/`
配套 GCC 工具链和 `Project/` 客户机固件模板只保留在组件仓库内，不通过 package 安装到 mrX。

在 `XVM: Virtual machine` 菜单中启用 `Use XVM` 及所需功能。所有选项默认关闭。
CMake 目标 `mrX::mrx` 会自动收集 `components/xvm/` 下的源文件；手工维护工程时递归添加该目录下的 `.c`
文件，并将 mrX 的 `include/` 加入头文件搜索路径。未安装 ISA 包时只编译核心源文件。

### 配置选项

| 配置项                                        | 类型 | 默认值 | 说明                                                                        |
|-----------------------------------------------|------|--------|-----------------------------------------------------------------------------|
| `MR_USE_COMPONENT_XVM`                        | bool | n      | XVM 核心总开关                                                              |
| `MR_CFG_XVM_SYSCALL_PARAM_NUM`                | int  | 7      | 系统调用事件参数指针槽数，范围 1~64                                         |
| `MR_USE_COMPONENT_XVM_MMIO`                   | bool | n      | 启用 MMIO 外设区域映射接口                                                  |
| `MR_CFG_XVM_MMIO_NUM`                         | int  | 8      | 单个虚拟机实例最多注册的 MMIO 区域数，范围 1~64                             |
| `MR_USE_COMPONENT_XVM_DEBUG`                  | bool | n      | 启用调试断点表与探针步进门控                                                |
| `MR_CFG_XVM_BREAKPOINT_NUM`                   | int  | 16     | 每个虚拟机的地址断点槽数，范围 1~64                                         |
| `MR_USE_COMPONENT_XVM_GDB`                    | bool | n      | 启用 GDB RSP 适配器（依赖调试器）                                           |
| `MR_CFG_XVM_GDB_PACKET_SIZE`                  | int  | 512    | GDB 接收包缓冲字节数，范围 272~8192                                         |
| `MR_CFG_XVM_GDB_REPLY_SIZE`                   | int  | 512    | GDB 应答缓冲字节数，范围 272~8192                                           |
| `MR_USE_COMPONENT_XVM_RISCV32`                | bool | n      | 启用 RISC-V 32 位 ISA 后端（需安装 `xvm-isa-riscv32`），注册名为 `"riscv32"` |
| `MR_USE_COMPONENT_XVM_RISCV32_C`              | bool | n      | 启用 RV32C 压缩指令扩展（16/32 位混合取指）                                 |
| `MR_USE_COMPONENT_XVM_RISCV32_LOOP_ACCEL`     | bool | y      | 启用紧循环预解码加速（需同时启用 RISCV32）                                  |
| `MR_CFG_XVM_RISCV32_LOOP_CACHE_SIZE`          | int  | 32     | 单个预解码循环块最大指令数，范围 5~64                                       |
| `MR_CFG_XVM_RISCV32_LOOP_MISS_SIZE`           | int  | 4      | 循环负缓存条目数，范围 1~16                                                 |
| `MR_USE_COMPONENT_XVM_RISCV32_LOOP_SHARED`    | bool | y      | 使用全局共享循环池；关闭时改用每实例私有槽                                  |
| `MR_CFG_XVM_RISCV32_LOOP_POOL_SIZE`           | int  | 32     | 共享池循环头槽位数，范围 4~64                                               |
| `MR_CFG_XVM_RISCV32_LOOP_ARENA_SIZE`          | int  | 256    | 共享池微操作环形 Arena 容量，范围 64~1024                                   |
| `MR_CFG_XVM_RISCV32_LOOP_PRIVATE_SLOTS`       | int  | 1      | 关闭共享池时每实例私有循环槽数，范围 1~2                                    |

也可以在工程 `packages.toml` 中声明核心包和所需 ISA 包并执行 `python scripts package sync`：

```toml
[packages]
xvm = { git = "https://github.com/mrXena/component-xvm.git", ref = "main" }
xvm-isa-riscv32 = { git = "https://github.com/mrXena/component-xvm.git", path = "isa/riscv32", ref = "main" }
```

卸载时按需执行 `python scripts package uninstall xvm-isa-riscv32` 和
`python scripts package uninstall xvm`，然后重新运行 `python scripts kconfig`。

## 快速上手

客户机固件使用配套 ISA 包中的模板和工具链生成。先编辑
`isa/riscv32/Project/User/main.c`，例如发起一次 1 号系统调用：

```c
#include "Core/riscv32.h"
#include "Lib/syscall.h"

int main(void) {
    return syscall1(1, 9); /* 触发 MR_XVM_SYSCALL，宿主返回值写回 a0 */
}
```

在 `isa/riscv32/Project` 目录构建固件（默认 RV32IM；启用
`MR_USE_COMPONENT_XVM_RISCV32_C` 时使用 `firmware-c`），再用 `Tools/bin2c.py` 生成宿主工程
可包含的头文件：

```bat
cd isa\riscv32\Project
StartBuild.bat firmware
python Tools\bin2c.py Firmware\Project.bin guest_image.h
```

`StartBuild.bat` 使用仓库内 `Compiler/riscv-none-elf-gcc` 生成
`Project/Firmware/Project.bin`；`guest_image.h` 提供 `guest_image[]` 与 `GUEST_IMAGE_SIZE`。
模板链接脚本约定 FLASH 从 `0x00000000` 开始、RAM 从 `0x20000000` 开始。

宿主要先调用 `mr_user_init()`（内置 `"riscv32"` 通过 `MR_INIT_LEVEL_MODULE` 级别的
user-initcall 注册），再初始化并运行虚拟机：

```c
#include <mrX/components/xvm/mr_xvm.h>
#include "guest_image.h" /* 由 Firmware/Project.bin 生成 */

void run_guest(void) {
    mr_uint8_t data[2048];
    mr_xvm_t xvm;
    mr_xvm_event_t event = {0};

    if (mr_xvm_init(&xvm, "riscv32", data, sizeof(data)) != 0) {
        return;
    }
    /* entry 与 linker.ld 的 RAM 起始地址一致；data 开头保存 RISCV32 core_t */
    if (mr_xvm_load(&xvm, guest_image, GUEST_IMAGE_SIZE, 0x20000000UL) != 0) {
        mr_xvm_del(&xvm);
        return;
    }

    for (;;) {
        mr_xvm_return_t er = mr_xvm_execute(&xvm, &event, 100);
        if (er == MR_XVM_SYSCALL) {
            /* event.syscall.nr 取自 A7，param[0..6] 取自 A0~A6 */
            *event.syscall.ret = 42;
            mr_xvm_resume(&xvm);
            continue;
        }
        break; /* MR_XVM_NONE / MR_XVM_EXCEPT / MR_XVM_EXIT */
    }
    mr_xvm_del(&xvm);
}
```

- `mr_xvm_init()` 初始化静态虚拟机并绑定 ISA，找不到 ISA 返回 `-MR_ENOENT`；`mr_xvm_create()` 在堆上一次性分配对象与 RAM。
- `mr_xvm_load()` 清零 RAM、复位 ISA、清空断点并进入 `RUNNING`；`mr_xvm_execute()` 按步数预算驱动客户机，返回 `MR_XVM_SYSCALL`、`MR_XVM_EXCEPT`、`MR_XVM_EXIT` 或 `MR_XVM_NONE`。
- RISCV32 约定 `A7` 为系统调用号（0 号约定为退出），`A0~A6` 对应 `event.syscall.param[0..6]`；宿主写回 `*event.syscall.ret` 并 `mr_xvm_resume()` 后，下次执行会将该值写回 `A0`。
- 寄存器接口：`mr_xvm_reg_load()` / `mr_xvm_reg_store()`，RISCV32 中 0~31 为 `x0~x31`，32 为 `PC`；内存接口：`mr_xvm_datamem_load()` / `store()` / `map()`。

完整的 API 速查、状态机、MMIO、循环缓存和自定义 ISA 说明见 [docs/xvm.md](docs/xvm.md)。

## 行为与约束

- **镜像与 RAM 分离**：`image` 仅保存宿主指针而不拷贝，须在运行期保持有效；RISCV32 将 `[0, image_size)` 映射为只读，`data` 缓冲开头用作 CPU/CSR 影子状态，其余部分从 `entry` 开始映射为可写 RAM。
- **单执行者锁**：`mr_xvm_load()` 与 `mr_xvm_execute()` 通过 CAS 锁串行化；该锁不保护 `reg_*`、`datamem_*`、`interrupt` 或调试接口，调用这些接口时应确保目标已暂停或由外部串行化。
- **对象生命周期**：跨上下文使用且可能并发调用 `mr_xvm_del()` 时，须先 `mr_xvm_get()`，用完再 `mr_xvm_put()`。
- **调试与 GDB 无锁**：调试单元与 GDB 会话均无内部锁，必须与 `mr_xvm_execute()` 由宿主串行驱动。
- **安全定位**：XVM 限制客户机只能访问显式映射区域，但未声明为面向恶意代码的安全沙箱，不可假定对任意不可信输入具备强隔离边界。

## 详细文档

- [虚拟机（XVM）](docs/xvm.md)：状态机、执行返回、内存布局、MMIO、API 速查与内部实现
- [调试器（Debug）](docs/debug.md)：探针步进门控、断点表与回调约束
- [GDB 桩（Gdb）](docs/gdb.md)：RSP 命令支持、会话状态与传输契约
- [RISC-V32 ISA 工具链与固件模板](isa/riscv32/README.md)：配套 GCC、链接脚本、启动代码与示例工程
- [mrX 接入指南](https://github.com/mrXena/mrX/blob/develop/document/usage.md) · [包管理](https://github.com/mrXena/mrX/blob/develop/document/scripts/package/package.md)

## 本地检查与 CI

使用 Windows 上的 MinGW-w64 GCC（`win64` / `win32`）或 MSYS2 CLANG64（`win64-sanitizers`）。
测试读取本仓库工作树，在独立框架快照中安装和构建，包含未提交的改动。在仓库根目录执行：

```bash
python -m pip install -r ../mrX/scripts/requirements.txt
python ci/run.py --list
python ci/run.py --mrx ../mrX --job win64
```

`tests/xvm.c` 覆盖核心生命周期、RV32IM/RV32C 指令、CSR/trap、中断、MMIO、循环加速以及调试器与 GDB 桩。
CI 会同时安装核心包 `xvm` 与 ISA 包 `xvm-isa-riscv32`，但不会安装 `isa/riscv32` 下的
`Compiler/` 与 `Project/`。GitHub Actions 在 PR 上运行 `win64`，推送、手动和每日任务运行
`win64`、`win32` 和 `win64-sanitizers`。
工具链和缓存见 [mrX CI](https://github.com/mrXena/mrX/blob/develop/ci/README.md)，本组件验证说明见 [ci/README.md](ci/README.md)。
