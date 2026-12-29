# component-xvm CI

[![CI](https://github.com/mrXena/component-xvm/actions/workflows/ci.yml/badge.svg)](https://github.com/mrXena/component-xvm/actions/workflows/ci.yml)

`tests/xvm.c` 检查 XVM 生命周期与 ISA 注册表、RV32IM/RV32C 指令执行、CSR/trap、
外部中断、MMIO 区域、循环预解码加速，以及调试器与 GDB 桩的端到端行为。
CI 分别安装核心包 `xvm` 和 ISA 包 `xvm-isa-riscv32`，但不会安装 `isa/riscv32` 下的
`Compiler/` 与 `Project/`。`win64-sanitizers` 启用 ASan 和 UBSan。

## 选择验证目标

| 任务               | 入口                           | 检查重点                                                    |
|--------------------|--------------------------------|-------------------------------------------------------------|
| `win64`            | [功能测试](../tests/xvm.c)     | 完整特性下的核心、ISA、MMIO、循环加速与 GDB 行为            |
| `win32`            | [功能测试](../tests/xvm.c)     | 32 位宿主上的地址与寄存器宽度兼容性                         |
| `win64-sanitizers` | [实现](../src/)                | ASan / UBSan 下的内存使用与未定义行为检查                   |

若功能测试失败，先确认 `mr_config.h` 中对应的 `MR_USE_COMPONENT_XVM*` 选项已按
`ci/integration/host.py` 启用；GDB 测试位于同一 `xvm` 套件下，名称以 `gdb_` 开头。

## 本地运行

从本仓库根目录执行，默认使用相邻的 `../mrX`，可用 `--mrx` 指定其他检出目录。
需要 Python 3.11+、Git、框架 `scripts/requirements.txt` 和对应的编译器。
测试读取本仓库的工作树，在独立框架快照中安装和构建，包含未提交的改动。

```bash
python ci/run.py --list
python ci/run.py --mrx ../mrX --job win64 --dry-run
python ci/run.py --mrx ../mrX --job win64
python ci/run.py
```

## GitHub Actions

PR：`win64`。推送、手动和每日任务：`win64, win32, win64-sanitizers`。
定时使用 mrX `develop`，其他运行使用组织设定的框架版本。组织变量 `MRX_CI_REF`
应设置为包含 `component-xvm` 集成支持的 mrX 完整提交 SHA；未设置时使用工作流固定的
[`f9d79c5`](https://github.com/mrXena/mrX/commit/f9d79c5808039bf1a8598566e381deebb44b9561)。
工具链和缓存见 [mrX CI](https://github.com/mrXena/mrX/blob/develop/ci/README.md)。

## 排查失败

1. 先用 `--list` 确认任务名，再通过 `--dry-run` 核对框架路径和将要执行的命令。
2. 复现远程失败时，使用日志中的框架提交、工具链版本和同一任务；工作树包含本地修改时，
   必要时同时核对两个仓库的 `git status`。
3. 如果只有每日检查失败，比较该次运行与普通推送使用的依赖版本。保留首条编译或测试错误及其上下文。

返回[仓库首页](../README.md)。
