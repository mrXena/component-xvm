# component-xvm 文档

先安装 `xvm`，运行 RV32 客户机时再安装 `xvm-isa-riscv32`。两个包应使用同一提交。

## 从哪里开始

| 任务 | 阅读入口 |
|---|---|
| 安装核心和 RV32 后端 | [安装与配置](../README.md#安装与配置) · [快速开始](../README.md#快速开始) |
| 处理执行事件与系统调用 | [虚拟机手册](xvm.md) · [VIDL 编译器](vidlc.md) |
| 调试固件 | [调试探针](debug.md) · [GDB](gdb.md) · [常见问题](../README.md#常见问题) |

## 包与接入指南

| 包名 | 包目录 | 安装后的说明 |
|---|---|---|
| [xvm](../README.md) | `.` | `components/xvm/README.md` |
| [xvm-isa-riscv32](https://github.com/mrXena/component-xvm/blob/main/isa/riscv32/README.md) | `isa/riscv32` | `components/xvm/isa/riscv32/README.md` |

## 开发与调试

- [虚拟机手册](xvm.md)：内存映射、执行预算和事件处理。
- [VIDL 编译器](vidlc.md)：用 `group` 和 `@id(...)` 定义动作，生成 Host 与 Guest 绑定和可选回调模板。
- [调试器](debug.md) · [GDB 远程调试](gdb.md) · [VIDL 测试报告](vidlc-tests.md)

## 安装与验证

在 mrX 根目录执行。使用相邻的 XVM 工作树时，可直接验证未发布的改动：

```bash
python scripts package install ../mrX-component-xvm
python scripts package install ../mrX-component-xvm --path isa/riscv32
python scripts package status --check
python scripts vidlc --help
```

也可在两个包都已发布后从 Git 安装。示例使用 `main`，可复现构建请将它替换为完整提交 SHA。

```bash
python scripts package install https://github.com/mrXena/component-xvm.git --ref main
python scripts package install https://github.com/mrXena/component-xvm.git --ref main --path isa/riscv32
python scripts package status --check
python scripts vidlc --help
```

启用 XVM 后，默认需要运行 `python scripts vidlc syscall.vidl` 生成绑定。手动处理事件时可关闭 `MR_USE_COMPONENT_XVM_MARSHAL`，跳过代码生成。从源码仓库运行测试，参见 [CI 说明](https://github.com/mrXena/component-xvm/blob/main/ci/README.md)。更多命令见 [mrX 包管理](https://github.com/mrXena/mrX/blob/develop/documents/scripts/package/package.md)。
