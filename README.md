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

**XVM** 是 [mrX](https://github.com/mrXena/mrX) 的可选虚拟机组件。宿主应用为客户机固件提供内存，按步数分批执行，处理系统调用、异常和退出事件。MCU 和 PC 上的宿主可以运行同一份 RV32 镜像。

[快速开始](#快速开始) · [文档目录](documents/README.md) · [本地验证与持续集成](#本地验证与持续集成)

## 架构概览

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

宿主调用 `mr_xvm_execute()` 推进客户机运行。收到系统调用后，XVM 暂停实例，由宿主处理请求并决定何时调用 `mr_xvm_resume()`。宿主可以在等待设备响应时执行其他任务。

## 核心特性

| 模块 | 功能 |
|---|---|
| [虚拟机核心](documents/xvm.md) | 静态或动态创建实例，加载镜像，按步数调度，访问寄存器和内存 |
| [RV32 后端](https://github.com/mrXena/component-xvm/blob/main/isa/riscv32/README.md) | RV32IM、可选 RV32C、机器模式 CSR、异常、中断和循环加速 |
| [系统调用](documents/xvm.md#系统调用) | 直接读写参数槽，或通过 [VIDL](documents/vidlc.md) 生成客户机 C 函数和宿主分发器 |
| [外设与指令集扩展](documents/xvm.md#mmio-区域) | 按地址注册 MMIO 回调，按名称注册[自定义 ISA](documents/xvm.md#自定义-isa) |
| [调试探针](documents/debug.md) · [GDB](documents/gdb.md) | 地址断点、单步、寄存器与内存读写，宿主提供串口或 TCP 通道 |

## 目录结构

```text
component-xvm/
├── include/         # XVM 公共头文件与 Kconfig
├── src/             # 执行控制、ISA 注册、调试探针与 GDB 桩
├── isa/riscv32/     # 独立后端包、客户机工程 Project/ 和工具链 Compiler/
├── scripts/vidlc/   # 从接口定义生成宿主与客户机 C 代码
├── documents/       # 使用手册和接口约定
├── tests/           # C 用例、VIDL 接口与 Python 测试
├── ci/              # 跨仓集成测试入口
└── package.toml     # 核心包 xvm 的安装清单
```

## 安装与配置

准备 Python 3.11+、Git 和支持包命令插件的 [mrX](https://github.com/mrXena/mrX)。将本仓库放在 `mrX/` 的同级目录 `component-xvm/`，在 **mrX 根目录**执行：

```bash
python -m pip install -r scripts/requirements.txt
python scripts package install ../component-xvm
python scripts package install ../component-xvm --path isa/riscv32
python scripts package status --check
python scripts kconfig
```

`xvm` 提供核心和 `vidlc` 命令，`xvm-isa-riscv32` 注册 `"riscv32"` 后端。客户机工程和交叉编译器保留在源码仓库中。使用 Git 或 `packages.toml` 安装见[接入指南](documents/usage.md#安装组件)。

在 `XVM: Virtual machine` 菜单中启用 `Use XVM` 和 `Use RISC-V32`，再选择系统调用方式：

| 方式 | `MR_USE_COMPONENT_XVM_MARSHAL` | 编译宿主前 |
|---|---|---|
| 下方快速开始 | **关闭** | 直接处理 `event.syscall`，无需生成文件 |
| [VIDL 接口](documents/vidlc.md) | 开启（默认） | 运行 `python scripts vidlc syscall.vidl`，实现并编译宿主回调 |

## 快速开始

在 `isa/riscv32/Project/User/main.c` 中，客户机通过 1 号系统调用把 `9` 传给宿主：

```c
#include "Lib/syscall.h"

int main(void) {
    return syscall1(1, 9);
}
```

宿主在执行循环中收到 `MR_XVM_RETURN_SYSCALL`，确认 `event.syscall.nr == 1` 后，写入结果并恢复客户机：

```c
*event.syscall.ret = *event.syscall.param[0] + 33U;
ret = mr_xvm_resume(&vm);
```

下一批执行时，`syscall1()` 返回 `42`，客户机以此值退出。按[构建客户机](documents/usage.md#构建客户机)生成镜像，再将[完整的宿主示例](documents/usage.md#运行客户机)加入工程。`run_guest()` 读回退出码并核对成功后返回 `0`。

需要传递结构体、字符串或数组时，可以用 [VIDL](documents/vidlc.md#快速上手) 将同一个例子改成 `calc_add(9, 33)`。宿主应用仍可自行决定何时分发和恢复。

## 运行语义与限制

- `MR_XVM_RETURN_NONE` 表示本批没有新事件。步数用完后可继续调度；若执行没有进展，检查实例状态和调试探针。
- RV32 从 PC `0` 启动。`mr_xvm_load()` 的 `entry` 指定客户机 RAM 基址。运行期间保持镜像有效且只读。
- 同一实例的访问需要串行化。异步调用与重载见[执行说明](documents/xvm.md)。运行不可信固件时需另行隔离。

## 常见问题

| 现象 | 检查项 |
|---|---|
| `mr_xvm_init()` 返回 `-MR_ENOENT` | 确认已安装并启用 ISA，链接时保留初始化段，创建实例前调用 `mr_user_init()`。 |
| 缺少 `mr_xvmgen.h` 或 `mr_xvm_riscv32_marshal` | 原始调用示例需关闭 marshal；使用 VIDL 时要生成并编译宿主绑定。 |
| 客户机异常或超时 | 核对 RAM 容量、链接脚本、镜像和 RV32C 配置。可读取寄存器 32 查看 PC，或[连接 GDB](documents/gdb.md#连接-gdb)。 |

## 本地验证与持续集成

从 **component-xvm 根目录**执行，默认使用相邻的 `../mrX`。Windows 上需要 MinGW-w64；可选的客户机联调还需要交叉编译器。

```bash
python ci/run.py --check
python ci/run.py --mrx ../mrX --job win64
python ci/run.py --mrx ../mrX --job win64-no-marshal
```

交叉编译客户机并验证完整的 ECALL 路径见 [VIDL 绑定验证](documents/vidlc-tests.md)。工具链和任务矩阵见 [CI 说明](https://github.com/mrXena/component-xvm/blob/main/ci/README.md)。

## 文档导航

- [文档目录](documents/README.md) · [接入指南](documents/usage.md) · [执行与内存](documents/xvm.md) · [API 速查](documents/xvm.md#api-速查)
- [VIDL 接口定义](documents/vidlc.md) · [加法示例](documents/vidlc.md#快速上手) · [绑定验证](documents/vidlc-tests.md)
- [调试探针](documents/debug.md) · [GDB 远程调试](documents/gdb.md)
- [测试矩阵与工具链](https://github.com/mrXena/component-xvm/blob/main/ci/README.md) · [GitHub Actions](https://github.com/mrXena/component-xvm/actions/workflows/ci.yml)

## 许可证

[Apache-2.0](LICENSE)
