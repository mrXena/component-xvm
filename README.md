# component-xvm

<p align="left">
  <a href="https://github.com/mrXena/component-xvm/stargazers"><img src="https://img.shields.io/github/stars/mrXena/component-xvm?style=flat-square&logo=github&label=GitHub%20Stars" alt="GitHub stars"></a>
  <a href="https://github.com/mrXena/component-xvm/network/members"><img src="https://img.shields.io/github/forks/mrXena/component-xvm?style=flat-square&logo=github&label=GitHub%20Forks" alt="GitHub forks"></a>
  <a href="https://github.com/mrXena/component-xvm/actions/workflows/ci.yml"><img src="https://img.shields.io/github/actions/workflow/status/mrXena/component-xvm/ci.yml?branch=main&style=flat-square&label=CI" alt="CI"></a>
  <a href="LICENSE"><img src="https://img.shields.io/badge/License-Apache--2.0-blue?style=flat-square" alt="License"></a>
  <img src="https://img.shields.io/badge/Language-C99-00599C?style=flat-square" alt="Language">
  <img src="https://img.shields.io/badge/Python-3.11+-3776AB?style=flat-square&logo=python&logoColor=white" alt="Python">
</p>

简体中文 | [English](README_en.md)

**component-xvm** 是 [mrX](https://github.com/mrXena/mrX) 的可选可扩展虚拟机组件。宿主应用为客户机固件分配内存并按步数分批调度，处理系统调用、MMIO 访问与异常；同一份 RV32 镜像可在 MCU 与 PC 上运行。

## 架构概览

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

## 核心特性

- **轻量可控执行**：静态或动态创建实例，按步数分批调度客户机；遇到系统调用自动暂停，宿主可在处理或等待外设期间继续执行其他任务。
- **RV32 后端**：支持 RV32IM、可选 RV32C、机器模式 CSR、异常、中断与循环加速（`xvm-isa-riscv32`）。
- **双模式系统调用**：支持直接读写参数槽的原始调用，也支持通过 [VIDL](documents/vidlc.md) 编译器自动生成客户机 C 包装函数与宿主分发器。
- **外设与 ISA 扩展**：按地址范围注册 MMIO 读写回调，按名称注册自定义指令集后端。
- **调试与 GDB 远程桩**：内置地址断点、单步、寄存器/内存读写及 RSP 调试桩，通道由宿主（串口或 TCP）提供。

## 目录结构

```text
component-xvm/
├── include/         # XVM 公共头文件与 Kconfig
├── src/             # 执行控制、ISA 注册、调试探针与 GDB 桩
├── isa/riscv32/     # 独立后端包、客户机工程 Project/ 与交叉工具链 Compiler/
├── scripts/vidlc/   # VIDL 接口编译器插件
├── documents/       # 完整使用手册与接口约定
├── tests/           # C 用例、VIDL 接口与 Python 测试
├── ci/              # 跨仓集成验证入口
└── package.toml     # 核心包安装清单（包名 xvm）
```

## 快速开始

- **前置条件**：Python 3.11+、Git，以及已准备好的 `mrX` 工程（构建客户机固件需另备交叉编译器，本仓库 `isa/riscv32/Compiler/` 提供配套工具链）。
- **执行位置**：第 1～3 步在 **`mrX/` 根目录**执行；假设 `component-xvm/` 与 `mrX/` 位于同一父目录。

### 1. 安装主机工具依赖

```bash
python -m pip install -r scripts/requirements.txt
```

### 2. 安装 XVM 核心与 RV32 后端

```bash
python scripts package install ../component-xvm
python scripts package install ../component-xvm --path isa/riscv32
```

> 也可通过 Git 安装或写入 `packages.toml` 后执行 `python scripts package sync`（详见 [接入指南](documents/usage.md#安装组件)）：
>
> ```toml
> [packages]
> xvm = { git = "https://github.com/mrXena/component-xvm.git", ref = "main" }
> xvm-isa-riscv32 = { git = "https://github.com/mrXena/component-xvm.git", path = "isa/riscv32", ref = "main" }
> ```

### 3. 配置 Kconfig

```bash
python scripts kconfig
```

在 `XVM: Virtual machine` 菜单中启用 `Use XVM` 和 `Use RISC-V32`。按需选择系统调用方式：

| 方式 | `MR_USE_COMPONENT_XVM_MARSHAL` | 说明 |
|:---|:---|:---|
| 原始系统调用（下文示例） | 关闭（默认） | 直接读写 `event.syscall`，无需生成文件 |
| [VIDL 接口](documents/vidlc.md) | **开启** | 运行 `python scripts vidlc syscall.vidl` 生成两端绑定 |

### 4. 构建客户机镜像

将 `component-xvm/isa/riscv32/Project/User/main.c` 改为：

```c
#include "Lib/syscall.h"

int main(void) {
    /* 发起 1 号系统调用，传参 9；宿主加 33 后返回 42 作为退出码 */
    return syscall1(1, 9);
}
```

在 Windows 命令提示符中构建镜像并转为 C 头文件（产物放到宿主源文件旁）：

```bat
cd ..\component-xvm\isa\riscv32\Project
StartBuild.bat firmware
python Tools\bin2c.py Firmware\Project.bin guest_image.h
```

### 5. 在宿主中运行客户机

宿主先调用一次 `mr_user_init()` 完成 ISA 注册，再调用 `run_guest()` 执行镜像并校验退出码 `42`（完整版本见 [接入指南](documents/usage.md#运行客户机)）：

```c
#include <mrX/components/xvm/mr_xvm.h>
#include "guest_image.h"

#define GUEST_RAM_BASE                  (0x20000000UL)

mr_err_t run_guest(void) {
    /* 客户机 RAM 工作区 */
    static mr_uint8_t data[4096];
    mr_xvm_return_t reason;
    mr_xvm_event_t event;
    mr_uint64_t code;
    mr_uint32_t i;
    mr_err_t ret;
    mr_xvm_t vm;

    /* 1. 创建 RV32 虚拟机实例 */
    ret = mr_xvm_init(&vm, "riscv32", data, sizeof(data));
    if (ret != 0) {
        return ret;
    }

    /* 2. 加载客户机镜像并指定 RAM 基址 */
    ret = mr_xvm_load(&vm, guest_image, GUEST_IMAGE_SIZE, GUEST_RAM_BASE);
    if (ret != 0) {
        goto _exit;
    }

    /* 3. 分批调度执行，每批最多运行 100 步 */
    for (i = 0; i < 100U; i++) {
        reason = mr_xvm_execute(&vm, &event, 100U);
        if (reason == MR_XVM_RETURN_NONE) {
            /* 步数用完且无事件，继续调度 */
            continue;
        }
        if (reason == MR_XVM_RETURN_EXIT) {
            /* 4. 客户机退出，从寄存器 10（a0）读取退出码并校验 */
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

        /* 5. 处理 1 号系统调用：将参数 + 33 写回返回值后恢复运行 */
        *event.syscall.ret = *event.syscall.param[0] + 33U;
        ret = mr_xvm_resume(&vm);
        if (ret != 0) {
            goto _exit;
        }
    }
    ret = -MR_ETIMEDOUT;
_exit:
    /* 6. 释放虚拟机实例资源 */
    mr_xvm_del(&vm);
    return ret;
}
```

> 需要传递结构体、字符串或数组时，请参阅 [VIDL 快速上手](documents/vidlc.md#快速上手) 将同一个例子改为 `calc_add(9, 33)`。

## 运行语义与限制

- `MR_XVM_RETURN_NONE` 表示本批步数用尽且无新事件，可继续调度；若长期无进展请检查实例状态与调试探针。
- RV32 从 PC `0` 启动；`mr_xvm_load()` 的 `entry` 指定客户机 RAM 基址，运行期间镜像须保持有效且只读。
- 同一实例的访问需串行化；运行不可信固件时需另行隔离。

## 常见问题

| 现象 | 检查项 |
|:---|:---|
| `mr_xvm_init()` 返回 `-MR_ENOENT` | 确认已安装并启用 RV32、链接时保留初始化段，且已调用 `mr_user_init()` |
| 缺少 `mr_xvmgen.h` 或 `mr_xvm_riscv32_marshal` | 原始示例需关闭 `MR_USE_COMPONENT_XVM_MARSHAL`；使用 VIDL 时须先生成并编译宿主绑定 |
| 客户机异常或超时 | 核对 RAM 容量、链接脚本、镜像与 RV32C 配置；可读寄存器 32（PC）或[连接 GDB](documents/gdb.md#连接-gdb) |

## 本地验证与 CI

在本仓库根目录执行（需已将 `mrX` 检出到相邻的 `../mrX` 并安装 MinGW-w64 GCC）：

```bash
python ci/run.py --check
python ci/run.py --mrx ../mrX --job win64
python ci/run.py --mrx ../mrX --job win64-no-marshal
```

## 文档导航

| 分类 | 文档 | 说明 |
|:---|:---|:---|
| **入门与接入** | [文档目录](documents/README.md) · [接入指南](documents/usage.md) | 完整安装、构建、运行与卸载步骤 |
| **核心与接口** | [执行与内存](documents/xvm.md) · [API 速查](documents/xvm.md#api-速查) · [RV32 后端](https://github.com/mrXena/component-xvm/blob/main/isa/riscv32/README.md) | 实例生命周期、MMIO、自定义 ISA 与后端细节 |
| **VIDL 编译器** | [VIDL 手册](documents/vidlc.md) · [加法示例](documents/vidlc.md#快速上手) · [绑定验证](documents/vidlc-tests.md) | 接口定义语法、代码生成与跨端验证 |
| **调试** | [调试探针](documents/debug.md) · [GDB 远程调试](documents/gdb.md) | 断点、单步、RSP 桩与连接方式 |
| **验证与 CI** | [测试矩阵与工具链](https://github.com/mrXena/component-xvm/blob/main/ci/README.md) · [GitHub Actions](https://github.com/mrXena/component-xvm/actions/workflows/ci.yml) | 本地验证任务与 CI 状态 |

## 许可证

本项目基于 [Apache-2.0](LICENSE) 许可证开源。
