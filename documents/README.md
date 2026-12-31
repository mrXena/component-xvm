# component-xvm 文档

XVM 在 mrX 应用中按步数执行客户机固件。宿主负责分配内存、调度实例、处理系统调用和异常。整体架构见 [仓库首页](../README.md#架构概览)。

## 从哪里开始

| 任务 | 阅读入口 |
|:---|:---|
| 第一次运行 RV32 客户机并核对退出码 `42` | [快速开始](../README.md#快速开始) · [接入指南](usage.md) |
| 接入宿主服务（原始系统调用或 VIDL） | [原始系统调用](xvm.md#系统调用) · [VIDL 加法示例](vidlc.md#快速上手) |
| 等待设备反馈与异步调度 | [等待设备反馈](xvm.md#等待设备反馈) |
| 排查执行故障与源码级调试 | [执行事件](xvm.md#执行事件) · [常见问题](usage.md#常见问题) · [连接 GDB](gdb.md#连接-gdb) |

## 源码包

| 包名 | 仓库内目录 | 用途 | 安装后的说明 |
|:---|:---|:---|:---|
| [xvm](../README.md) | `.` | 执行控制、ISA 注册、调试、MMIO 和 `vidlc` | `components/xvm/README.md` |
| [xvm-isa-riscv32](https://github.com/mrXena/component-xvm/blob/main/isa/riscv32/README.md) | `isa/riscv32` | 注册 `riscv32`，解释 RV32 客户机镜像 | `components/xvm/isa/riscv32/README.md` |

`Project/` 和 `Compiler/` 随 RV32 后端源码提供。宿主安装包只包含运行客户机所需的后端，不包含固件工程和交叉工具链。

## 模块与工具

| 文档 | 内容 |
|:---|:---|
| [XVM 接入指南](usage.md) | 本地与 Git 安装、工程清单、配置、固件构建、宿主执行循环和卸载 |
| [虚拟机 XVM](xvm.md) | 实例生命周期、执行状态、系统调用、寄存器、内存和 [API 速查](xvm.md#api-速查) |
| [外设与指令集扩展](xvm.md#mmio-区域) | MMIO 回调、地址范围与 [后端注册](xvm.md#自定义-isa) |
| [VIDL 编译器](vidlc.md) | [命令与输出](vidlc.md#命令与输出)、[接口语法](vidlc.md#接口语法)、[数组方向与长度](vidlc.md#数组方向与长度)、[宿主回调](vidlc.md#宿主回调)、[升级](vidlc.md#排错与升级) |
| [调试探针 Debug](debug.md) | 地址断点、单步、执行门控与停机回调 |
| [GDB 远程调试](gdb.md) | 宿主传输接口、会话状态与 RSP 命令 |
| [VIDL 绑定验证](vidlc-tests.md) | 编译器、包管理、宿主分发与交叉编译的客户机 |
| [持续集成](https://github.com/mrXena/component-xvm/blob/main/ci/README.md) | 本地环境、任务矩阵和 GitHub Actions |

框架说明：[工程接入](https://github.com/mrXena/mrX/blob/develop/documents/usage.md) · [源码包管理](https://github.com/mrXena/mrX/blob/develop/documents/scripts/package/package.md)。
