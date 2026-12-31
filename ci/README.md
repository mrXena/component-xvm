# component-xvm 本地验证与持续集成

[![CI](https://github.com/mrXena/component-xvm/actions/workflows/ci.yml/badge.svg?branch=main)](https://github.com/mrXena/component-xvm/actions/workflows/ci.yml)

`tests/xvm.c` 检查 XVM 生命周期与 ISA 注册表、RV32IM/RV32C 指令执行、CSR/trap、外部中断、MMIO 区域、循环预解码加速，以及调试器与 GDB 桩的端到端行为。CI 分别安装核心包 `xvm` 和 ISA 包 `xvm-isa-riscv32`，但不会安装 `isa/riscv32` 下的 `Compiler/` 与 `Project/`。`win64-sanitizers` 启用 ASan 和 UBSan。

## 目录结构

- [ci/run.py](run.py)：将当前工作树传给 [mrX 集成测试入口](https://github.com/mrXena/mrX/blob/develop/ci/integration/run.py)。
- [宿主与 VIDL 用例](../tests/) · [RV32 客户机构建](guest.py)
- [CI 工作流](../.github/workflows/ci.yml)：选择运行环境、触发条件与测试任务。

## GitHub Actions 流水线

| 触发条件 | 任务 |
|---|---|
| 目标分支为 `main`、`develop` 的 PR | `win64`、`win64-no-marshal` |
| 推送到 `main`、`develop`，或手动运行 | `win64`、`win32`、`win64-sanitizers`、`win64-no-marshal` |
| 每日 UTC 01:37 | 完整矩阵 |

任务在 `windows-2025` 上检出 mrX `develop`，通过 [setup-ci-python](https://github.com/mrXena/mrX/blob/develop/.github/actions/setup-ci-python/action.yml) 安装框架指定的 Python 和依赖。当前仓库检出到 `out/package/`，工作流从框架根目录调用 `python out/package/ci/run.py --mrx . --job win64`（以 `win64` 为例）。自动任务不传 `--rv32-guest`，客户机联调步骤见下文。

复现时按检出日志中的 SHA 准备框架，用 `--mrx` 指向该目录。工具链和缓存见 [mrX CI](https://github.com/mrXena/mrX/blob/develop/ci/README.md)。

## 测试矩阵

| 任务               | 入口                           | 检查重点                                                    |
|--------------------|--------------------------------|-------------------------------------------------------------|
| `win64`            | [功能测试](../tests/xvm.c)     | 完整特性下的核心、ISA、MMIO、循环加速与 GDB 行为            |
| `win32`            | [功能测试](../tests/xvm.c)     | 32 位宿主上的地址与寄存器宽度兼容性                         |
| `win64-sanitizers` | [实现](../src/)                | ASan / UBSan 下的内存使用与未定义行为检查                   |
| `win64-no-marshal` | [原始事件](../tests/xvm.c)     | 关闭 `MR_USE_COMPONENT_XVM_MARSHAL`，不生成绑定，直接处理 ECALL |

若功能测试失败，先确认 `mr_config.h` 中对应的 `MR_USE_COMPONENT_XVM*` 选项已按 `ci/integration/host.py` 启用；GDB 测试位于同一 `xvm` 套件下，名称以 `gdb_` 开头。

## VIDL 与客户机测试

每次调用先运行 [编译器测试](../tests/test_vidlc.py) 和 [安装测试](../tests/test_package.py)，检查两个包的安装与卸载、插件注册、生成结果以及生成文件的保留。除 `win64-no-marshal` 外，宿主构建通过已安装的 `python scripts vidlc` 编译 [syscall.vidl](../tests/syscall.vidl)。生成文件仅写入框架临时工作区。[vidl.c](../tests/vidl.c) 随 `xvm` 套件验证双对象 ECALL、分发、映射、别名检查与写回。编译器测试还覆盖诊断位置、更新状态、不覆盖已有文件的回调模板和 C++ Guest 头文件保护。框架需要支持 `package.toml` 的 `[scripts]` 和 XVM 集成测试。

可选的 `python ci/run.py --job win64 --rv32-guest` 使用 [guest.py](guest.py) 编译 [RV32 测试程序](../tests/rv32_guest.c.in)，需要 PATH 中的 `riscv64-unknown-elf-gcc` 或 `riscv-none-elf-gcc` 及配套 `objcopy`。

## 本地运行指南

从本仓库根目录执行，默认使用相邻的 `../mrX`，可用 `--mrx` 指定其他检出目录。需要 Python 3.11+、Git、框架 `scripts/requirements.txt` 和对应的编译器。测试读取本仓库的工作树，在独立框架快照中安装和构建，包含未提交的改动。

```bash
python -m pip install -r ../mrX/scripts/requirements.txt
python ci/run.py --list
python ci/run.py --check
python ci/run.py --mrx ../mrX --job win64 --dry-run
python ci/run.py --mrx ../mrX --job win64
python ci/run.py
```

## 排查失败

1. 先用 `--list` 确认任务名，再通过 `--dry-run` 核对框架路径和将要执行的命令。
2. 复现远程失败时，使用日志中的框架提交、工具链版本和同一任务；工作树包含本地修改时，必要时同时核对两个仓库的 `git status`。
3. 如果只有每日检查失败，比较该次运行与普通推送使用的依赖版本。保留首条编译或测试错误及其上下文。

返回[文档目录](../documents/README.md) · [仓库首页](../README.md)。
