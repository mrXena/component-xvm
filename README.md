# component-xvm

<p align="left">
  <a href="https://github.com/mrXena/component-xvm/stargazers"><img src="https://img.shields.io/github/stars/mrXena/component-xvm?style=flat-square&logo=github&label=GitHub%20Stars" alt="GitHub stars"></a>
  <a href="https://github.com/mrXena/component-xvm/network/members"><img src="https://img.shields.io/github/forks/mrXena/component-xvm?style=flat-square&logo=github&label=GitHub%20Forks" alt="GitHub forks"></a>
  <a href="https://github.com/mrXena/component-xvm/actions/workflows/ci.yml"><img src="https://github.com/mrXena/component-xvm/actions/workflows/ci.yml/badge.svg?branch=main" alt="CI"></a>
  <a href="LICENSE"><img src="https://img.shields.io/badge/License-Apache--2.0-blue?style=flat-square" alt="License"></a>
  <img src="https://img.shields.io/badge/Language-C99-00599C?style=flat-square" alt="Language">
  <img src="https://img.shields.io/badge/Python-3.11+-3776AB?style=flat-square&logo=python&logoColor=white" alt="Python">
</p>

简体中文 | [English](README_en.md)

[mrX](https://github.com/mrXena/mrX) 可选组件，提供按指令步数调度的可扩展虚拟机框架（XVM）：宿主按步数预算驱动客户机执行，客户机通过系统调用和异常事件与宿主交互，指令集架构（ISA）以运行期注册方式插拔。核心包 `xvm` 提供调度框架、MMIO 映射、调试器与 GDB 远程串口协议桩；ISA 后端以独立包发布，当前提供 `"riscv32"` 包（`xvm-isa-riscv32`），覆盖 RV32IM 指令集、机器模式 CSR/trap、外部中断注入、可选 RV32C 压缩指令与紧循环预解码加速。

[功能概览](#功能概览) · [安装与配置](#安装与配置) · [快速上手](#快速上手) · [运行语义与限制](#运行语义与限制) · [常见问题](#常见问题) · [本地验证与持续集成](#本地验证与持续集成)

## 架构概览

```text
Application -> mr_xvm_execute(step) -> SYSCALL / EXCEPT / EXIT / NONE events
                     |
              src/xvm.c        状态机、CAS 执行锁与事件封装
              src/isa/isa.c    运行期 ISA 注册表
                     |
       isa/riscv32（xvm-isa-riscv32 包）
       RV32IM / RV32C 取指-译码-执行、CSR/trap、外部中断、紧循环预解码
                     |
       只读镜像 [0, image_size) + 可写 RAM（entry 起）+ 可选 MMIO 区域
```

## 目录结构

```text
component-xvm/
├── include/        # mr_xvm.h 与 ISA/MMIO/调试/GDB 头文件、Kconfig
├── src/            # 核心调度、ISA 注册表、调试器与 GDB 桩
├── isa/riscv32/    # xvm-isa-riscv32 包：后端源码 + Compiler/ 工具链 + Project/ 固件模板
├── scripts/vidlc/  # VIDL → C
├── documents/      # XVM, VIDL, GDB
├── tests/          # XVM, VIDL, RV32
├── ci/run.py       # 本地验证入口
└── package.toml    # xvm
```

## 功能概览

| 应用需求         | 入口                                | 说明                                                     |
|------------------|-------------------------------------|----------------------------------------------------------|
| 创建并运行虚拟机 | `mr_xvm_init()` / `mr_xvm_create()` | 绑定 ISA，加载只读镜像与可写 RAM，按步数预算执行         |
| 宿主与客户机交互 | `mr_xvm_execute()`                  | 返回系统调用、异常、退出或预算耗尽事件                   |
| 外设寄存器映射   | `mr_xvm_mmio_register()`            | 可选 MMIO 区域回调，最多 `MR_CFG_XVM_MMIO_NUM` 个区域    |
| 断点与单步调试   | [调试器](documents/debug.md)             | 地址断点表与探针步进门控，无需修改客户机代码             |
| 远程调试         | [GDB RSP 桩](documents/gdb.md)           | 适配 GDB 远程串口协议，宿主只需提供字节收发回调          |
| 自定义指令集     | `mr_xvm_isa_register()`             | 实现 `mr_xvm_isa_ops_t` 并在运行期注册                   |
| RISC-V 32 客户机 | `"riscv32"` 后端                    | RV32IM、可选 RV32C、CSR/trap、外部中断与紧循环预解码加速 |

## 安装与配置

准备 Python 3.11+ 和 Git，在 mrX `develop` 根目录执行。示例使用 `main`，正式工程请固定完整提交 ID。核心包 `xvm` 与 ISA 包分开安装和卸载：只需要框架或自定义 ISA 时可以不安装 `xvm-isa-riscv32`；未安装该包时 `"riscv32"` 后端及对应 Kconfig 选项不可用。

```bash
python -m pip install -r scripts/requirements.txt
python scripts package install https://github.com/mrXena/component-xvm.git --ref main
python scripts package install https://github.com/mrXena/component-xvm.git --path isa/riscv32 --ref main
python scripts package status --check
python scripts kconfig
```

在 `XVM: Virtual machine` 菜单中启用 `Use XVM`，运行 RV32 固件还需启用 `Use RISC-V32`。根据系统调用的处理方式选择 `Use XVM syscall marshalling`：

- **使用 VIDL（默认开启）**：构建前执行 `python scripts vidlc syscall.vidl`。接口以 `group` 分组、组内用 `@id(...)` 声明动作，Host 用 `MR_XVM_SYSCALL(group, action)` 接入。生成器同时输出 Host 绑定和 Guest 的 `Include/Call/<group>.h`、`User/Call/<group>.c`；可用 `--guest-inc-dir` / `--guest-src-dir` 指定 Guest 工程的根目录。可选 `--stub-dir User/Syscall` 生成不覆盖已有实现的 Host 回调模板。新工程暂时没有接口时可执行 `python scripts vidlc --empty`，该命令会覆盖已有 Host 绑定。
- **手动处理事件**：关闭该选项，直接读取 `event.syscall` 并写回返回值。无需生成绑定。

CMake 目标 `mrX::mrx` 自动收集 `components/xvm/` 和生成目录 `components/xvmgen/` 下的源文件；Guest 工程需把 `--guest-inc-dir`（默认 `Include`）加入头文件搜索路径并编译 `--guest-src-dir`（默认 `User`）下的 `Call/*.c`。手工维护工程时添加相应的 `.c` 文件和 mrX 的 `include/` 搜索路径。完整示例、数组语义和错误处理见 [VIDL 编译器](documents/vidlc.md)。下方快速上手示例手动处理系统调用，运行前请关闭 `MR_USE_COMPONENT_XVM_MARSHAL`。

### 配置项

| 配置项                                     | 类型 | 默认值 | 说明                                                                         |
|--------------------------------------------|------|--------|------------------------------------------------------------------------------|
| `MR_USE_COMPONENT_XVM`                     | bool | n      | XVM 核心总开关                                                               |
| `MR_USE_COMPONENT_XVM_MARSHAL`             | bool | y      | 启用系统调用参数转换与 `mr_xvm_syscall()`，需要生成绑定                      |
| `MR_CFG_XVM_SYSCALL_PARAM_NUM`             | int  | 7      | 系统调用参数槽数，开启 marshalling 时为 3~64，关闭时为 1~64                  |
| `MR_USE_COMPONENT_XVM_MMIO`                | bool | n      | 启用 MMIO 外设区域映射接口                                                   |
| `MR_CFG_XVM_MMIO_NUM`                      | int  | 8      | 单个虚拟机实例最多注册的 MMIO 区域数，范围 1~64                              |
| `MR_USE_COMPONENT_XVM_DEBUG`               | bool | n      | 启用调试断点表与探针步进门控                                                 |
| `MR_CFG_XVM_BREAKPOINT_NUM`                | int  | 16     | 每个虚拟机的地址断点槽数，范围 1~64                                          |
| `MR_USE_COMPONENT_XVM_GDB`                 | bool | n      | 启用 GDB RSP 适配器（依赖调试器）                                            |
| `MR_CFG_XVM_GDB_PACKET_SIZE`               | int  | 512    | GDB 接收包缓冲字节数，范围 272~8192                                          |
| `MR_CFG_XVM_GDB_REPLY_SIZE`                | int  | 512    | GDB 应答缓冲字节数，范围 272~8192                                            |
| `MR_USE_COMPONENT_XVM_RISCV32`             | bool | n      | 启用 RISC-V 32 位 ISA 后端（需安装 `xvm-isa-riscv32`），注册名为 `"riscv32"` |
| `MR_USE_COMPONENT_XVM_RISCV32_C`           | bool | n      | 启用 RV32C 压缩指令扩展（16/32 位混合取指）                                  |
| `MR_USE_COMPONENT_XVM_RISCV32_LOOP_ACCEL`  | bool | y      | 启用紧循环预解码加速（需同时启用 RISCV32）                                   |
| `MR_CFG_XVM_RISCV32_LOOP_CACHE_SIZE`       | int  | 32     | 单个预解码循环块最大指令数，范围 5~64                                        |
| `MR_CFG_XVM_RISCV32_LOOP_MISS_SIZE`        | int  | 4      | 循环负缓存条目数，范围 1~16                                                  |
| `MR_USE_COMPONENT_XVM_RISCV32_LOOP_SHARED` | bool | y      | 使用全局共享循环池；关闭时改用每实例私有槽                                   |
| `MR_CFG_XVM_RISCV32_LOOP_POOL_SIZE`        | int  | 32     | 共享池循环头槽位数，范围 4~64                                                |
| `MR_CFG_XVM_RISCV32_LOOP_ARENA_SIZE`       | int  | 256    | 共享池微操作环形 Arena 容量，范围 64~1024                                    |
| `MR_CFG_XVM_RISCV32_LOOP_PRIVATE_SLOTS`    | int  | 1      | 关闭共享池时每实例私有循环槽数，范围 1~2                                     |

也可以在工程 `packages.toml` 中声明核心包和所需 ISA 包并执行 `python scripts package sync`：

```toml
[packages]
xvm = { git = "https://github.com/mrXena/component-xvm.git", ref = "main" }
xvm-isa-riscv32 = { git = "https://github.com/mrXena/component-xvm.git", path = "isa/riscv32", ref = "main" }
```

卸载时按需执行 `python scripts package uninstall xvm-isa-riscv32` 和 `python scripts package uninstall xvm`，然后重新运行 `python scripts kconfig`。卸载会保留生成文件。旧版绑定和回调模板的升级步骤见 [VIDL 编译器](documents/vidlc.md)。

安装后可离线查阅 `components/xvm/README.md`。`isa/riscv32` 目录中的 `Compiler/` 配套 GCC 工具链与 `Project/` 客户机固件模板只保留在组件仓库内，不随包安装到 mrX。

## 快速上手

客户机固件使用配套 ISA 包中的模板和工具链生成。先编辑 `isa/riscv32/Project/User/main.c`，例如发起一次 1 号系统调用：

```c
#include "Core/riscv32.h"
#include "Lib/syscall.h"

int main(void) {
    return syscall1(1, 9); /* 触发 MR_XVM_RETURN_SYSCALL，宿主返回值写回 a0 */
}
```

在 `isa/riscv32/Project` 目录构建固件（默认 RV32IM；启用 `MR_USE_COMPONENT_XVM_RISCV32_C` 时使用 `firmware-c`），再用 `Tools/bin2c.py` 生成宿主工程可包含的头文件：

```bat
cd isa\riscv32\Project
StartBuild.bat firmware
python Tools\bin2c.py Firmware\Project.bin guest_image.h
```

`StartBuild.bat` 使用仓库内 `Compiler/riscv-none-elf-gcc` 生成 `Project/Firmware/Project.bin`；`guest_image.h` 提供 `guest_image[]` 与 `GUEST_IMAGE_SIZE`。模板链接脚本约定 FLASH 从 `0x00000000` 开始、RAM 从 `0x20000000` 开始。

宿主先调用 `mr_user_init()`（内置 `"riscv32"` 通过 `MR_INIT_LEVEL_MODULE` 级别的 user-initcall 注册），再初始化并运行虚拟机：

```c
#include <mrX/components/xvm/mr_xvm.h>
#include "guest_image.h" /* 由 Firmware/Project.bin 生成 */

#define GUEST_RAM_BASE                  (0x20000000UL)
#define GUEST_RAM_SIZE                  (2048U)

void run_guest(void) {
    mr_xvm_return_t exec_ret;
    mr_xvm_event_t event;
    mr_uint8_t data[GUEST_RAM_SIZE];
    mr_xvm_t xvm;
    mr_err_t ret;

    /* 初始化 XVM */
    ret = mr_xvm_init(&xvm, "riscv32", data, GUEST_RAM_SIZE);
    if (ret != 0) {
        return;
    }

    /* 加载客户机镜像，PC 从复位向量 0 开始执行 */
    ret = mr_xvm_load(&xvm, guest_image, GUEST_IMAGE_SIZE, GUEST_RAM_BASE);
    if (ret != 0) {
        mr_xvm_del(&xvm);
        return;
    }

    /* 运行虚拟机 */
    while (1) {
        exec_ret = mr_xvm_execute(&xvm, &event, 100);
        if (exec_ret != MR_XVM_RETURN_SYSCALL) {
            /* MR_XVM_RETURN_NONE / MR_XVM_RETURN_EXCEPT / MR_XVM_RETURN_EXIT */
            break;
        }

        /* 处理系统调用：event.syscall.nr 取自 A7，param[0..6] 取自 A0~A6 */
        *event.syscall.ret = 42;
        mr_xvm_resume(&xvm);
    }

    /* 删除 XVM */
    mr_xvm_del(&xvm);
}
```

- `mr_xvm_init()` 初始化静态虚拟机并绑定 ISA，找不到 ISA 返回 `-MR_ENOENT`；`mr_xvm_create()` 在堆上一次性分配对象与 RAM。
- `mr_xvm_load()` 清零 RAM、复位 ISA、清空断点并进入 `RUNNING`；`mr_xvm_execute()` 按步数预算驱动客户机，返回 `MR_XVM_RETURN_SYSCALL`、`MR_XVM_RETURN_EXCEPT`、`MR_XVM_RETURN_EXIT` 或 `MR_XVM_RETURN_NONE`。
- RISCV32 约定 `A7` 为系统调用号（0 号约定为退出），`A0~A6` 对应 `event.syscall.param[0..6]`；宿主写回 `*event.syscall.ret` 并 `mr_xvm_resume()` 后，下次执行会将该值写回 `A0`。
- 寄存器接口：`mr_xvm_reg_load()` / `mr_xvm_reg_store()`，RISCV32 中 0~31 为 `x0~x31`，32 为 `PC`；内存接口：`mr_xvm_datamem_load()` / `store()` / `map()`。

完整的 API 速查、状态机、MMIO、循环缓存和自定义 ISA 说明见 [documents/xvm.md](documents/xvm.md)。

## 运行语义与限制

- **镜像与 RAM 分离**：`image` 仅保存宿主指针而不拷贝，须在运行期保持有效；RISCV32 将 `[0, image_size)` 映射为只读，`data` 缓冲开头用作 CPU/CSR 影子状态，其余部分从 `entry` 开始映射为可写 RAM。
- **步进预算**：`mr_xvm_execute()` 的 `step` 是本次执行循环预算而非严格退休指令数，外部中断与客户机 trap 入口也会消耗预算；非 `RUNNING` 状态调用立即返回 `MR_XVM_RETURN_NONE`。
- **单执行者锁**：`mr_xvm_load()` 与 `mr_xvm_execute()` 通过 CAS 锁串行化；该锁不保护 `reg_*`、`datamem_*`、`interrupt` 或调试接口，调用这些接口时应确保目标已暂停或由外部串行化。
- **调试与 GDB 无锁**：调试单元与 GDB 会话均无内部锁，必须与 `mr_xvm_execute()` 由宿主串行驱动。
- **对象生命周期**：跨上下文使用且可能并发调用 `mr_xvm_del()` 时，须先 `mr_xvm_get()`，用完再 `mr_xvm_put()`。
- **异步系统调用**：XVM 与 RPC 等异步服务运行在不同线程或 workqueue 时，可在收到 `MR_XVM_RETURN_SYSCALL` 后暂停虚拟机并登记等待上下文，服务完成后写回响应再 `mr_xvm_resume()`；提交请求前先保存上下文与等待状态，禁止在 XVM work 内阻塞等待，`event.syscall` 内的指针在本次调用结束前不可重载镜像或删除 XVM。
- **安全定位**：XVM 限制客户机只能访问显式映射区域，但未声明为面向恶意代码的安全沙箱，不可假定对任意不可信输入具备强隔离边界。

## 常见问题

- `mr_xvm_init()` 返回 `-MR_ENOENT`：ISA 未注册。确认已安装 `xvm-isa-riscv32` 并启用 `MR_USE_COMPONENT_XVM_RISCV32`，且 `mr_user_init()` 已在创建虚拟机之前调用（内置 ISA 通过 user-initcall 注册）。
- `mr_xvm_load()` 失败或命中 `entry >= image_size` 断言：镜像与 RAM 区域不得重叠。模板链接脚本 FLASH 从 `0x00000000` 开始、RAM 从 `0x20000000` 开始，`entry` 应传 RAM 起始地址。
- 宿主写客户机内存返回 `-MR_EPERM`：镜像区 `[0, image_size)` 只读；`datamem_*` 跨区访问会截断到当前映射区末尾，按返回字节数分段推进。
- 系统调用后虚拟机不再推进：`MR_XVM_RETURN_SYSCALL` 会暂停虚拟机，宿主写回 `*event.syscall.ret` 并调用 `mr_xvm_resume()` 后才会继续；0 号系统调用约定为退出，直接返回 `MR_XVM_RETURN_EXIT`。
- 断点或 GDB 不生效：调试器与 GDB 桩无内部锁，必须与 `mr_xvm_execute()` 由宿主串行驱动；GDB 报文缓冲默认 512 字节（最小 272），可按报文大小调整 `MR_CFG_XVM_GDB_PACKET_SIZE` 与 `MR_CFG_XVM_GDB_REPLY_SIZE`。
- 循环加速未达预期：紧循环预解码默认启用并使用全局共享池；双热循环交替场景可将 `MR_CFG_XVM_RISCV32_LOOP_PRIVATE_SLOTS` 设为 2，或关闭 `MR_USE_COMPONENT_XVM_RISCV32_LOOP_SHARED` 改用每实例私有槽。

## 本地验证与持续集成

使用 Windows 上的 MinGW-w64 GCC（`win64` / `win32`）或 MSYS2 CLANG64（`win64-sanitizers`，启用 ASan / UBSan）。`tests/xvm.c` 的 `xvm` 套件覆盖核心生命周期、ISA 注册表、RV32IM/RV32C 指令、CSR/trap、外部中断、MMIO、循环预解码加速以及调试器与 GDB 桩的端到端行为。测试读取本仓库工作树，在独立框架快照中安装和构建，包含未提交的改动；CI 会同时安装核心包与 ISA 包，但不会安装 `isa/riscv32` 下的 `Compiler/` 与 `Project/`。

在本仓库根目录执行。假设已将 mrX 的 `develop` 分支检出到相邻的 `../mrX`，并安装所需工具链：

```bash
python -m pip install -r ../mrX/scripts/requirements.txt
python ci/run.py --list
python ci/run.py --mrx ../mrX --job win64
```

GitHub Actions 在 PR 上运行 `win64` 和 `win64-no-marshal`，推送、手动和每日任务额外运行 `win32` 和 `win64-sanitizers`。工具链和缓存说明见 [mrX CI](https://github.com/mrXena/mrX/blob/develop/ci/README.md)，本组件验证细节与失败排查见 [ci/README.md](https://github.com/mrXena/component-xvm/blob/main/ci/README.md)。

## 文档导航

- [包与接入文档](documents/README.md)
- [虚拟机手册](documents/xvm.md) · [调试器](documents/debug.md) · [GDB 桩](documents/gdb.md) · [ISA 工具链与固件模板](https://github.com/mrXena/component-xvm/blob/main/isa/riscv32/README.md) · [测试源码](https://github.com/mrXena/component-xvm/blob/main/tests/xvm.c)
- [mrX · 工程接入](https://github.com/mrXena/mrX/blob/develop/documents/usage.md) · [包管理](https://github.com/mrXena/mrX/blob/develop/documents/scripts/package/package.md) · [框架测试](https://github.com/mrXena/mrX/blob/develop/documents/tests/test.md)
- [测试矩阵与工具链](https://github.com/mrXena/component-xvm/blob/main/ci/README.md) · [GitHub Actions](https://github.com/mrXena/component-xvm/actions/workflows/ci.yml)

## 许可证

[Apache-2.0](LICENSE)
