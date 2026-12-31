# component-xvm 本地验证与持续集成

[![CI](https://github.com/mrXena/component-xvm/actions/workflows/ci.yml/badge.svg?branch=main)](https://github.com/mrXena/component-xvm/actions/workflows/ci.yml)

`ci/run.py` 将当前组件工作树交给 mrX 的集成测试入口。在独立的框架快照中安装 `xvm`、`xvm-isa-riscv32` 和 Windows 平台，编译并运行 `xvm` 测试套件。本地未提交的组件改动也会参与验证。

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

| 任务 | 宿主工具链 | 重点 |
|---|---|---|
| `win64` | UCRT64 GCC | 生命周期、ISA、RV32IM/C、trap、中断、MMIO、循环加速、GDB、VIDL |
| `win32` | MINGW32 GCC | 32 位宿主的地址、寄存器和参数转换 |
| `win64-sanitizers` | CLANG64 Clang、compiler-rt、LLD | ASan 和 UBSan 下的内存访问与未定义行为 |
| `win64-no-marshal` | UCRT64 GCC | 关闭 `MR_USE_COMPONENT_XVM_MARSHAL`，验证原始 ECALL、暂停、恢复和重载 |

每次实际运行先执行 Python 测试，再依次运行选中的宿主任务。Python 测试在临时工程验证包安装、插件和生成物。启用 marshal 的宿主任务通过安装后的 `python scripts vidlc` 编译 `tests/syscall.vidl`；关闭时跳过此构建步骤。判断结果时同时检查进程退出码和套件执行数。

## 本地运行指南

在 Windows 上准备 Python 3.11+、Git、对应的 MSYS2 工具链以及相邻的 `../mrX` 框架目录。框架需支持包命令插件和 XVM 集成测试。从 **component-xvm 根目录**执行：

```bash
python -m pip install -r ../mrX/scripts/requirements.txt
python ci/run.py --list
python ci/run.py --check
python ci/run.py --mrx ../mrX --job win64 --dry-run
python ci/run.py --mrx ../mrX --job win64
```

`--list` 列出任务，`--check` 检查环境，`--dry-run` 打印待执行命令。三者都不会替代实际测试。省略 `--job` 运行完整矩阵；用 `--mrx DIR` 切换框架目录。

## 交叉编译 RV32 客户机

默认任务直接设置模拟寄存器验证 ECALL。加 `--rv32-guest` 后还会编译客户机 C 程序和生成的包装函数，在 RV32 解释器中验证从固件到宿主回调再返回的完整路径。

```bash
python ci/run.py --job win64 --rv32-guest
python ci/run.py --mrx ../mrX --rv32-guest
```

第一条只跑 Win64。第二条选择完整矩阵，原始事件任务仍跳过 VIDL 客户机。不能单独给 `win64-no-marshal` 加该开关。

[guest.py](guest.py) 从 `PATH` 优先查找 `riscv64-unknown-elf-gcc`，其次是 `riscv-none-elf-gcc`，还需要同目录、同前缀的 `objcopy`。使用仓库自带工具链时，可先在 PowerShell 中执行：

```powershell
$env:Path = "$PWD\isa\riscv32\Compiler\riscv-none-elf-gcc\bin;$env:Path"
```

此测试以 `rv32i` / `ilp32` 编译 [rv32_guest.c.in](../tests/rv32_guest.c.in)，从 ELF 提取入口并嵌入裸镜像。它与[固件模板](../isa/riscv32/README.md)的 CMake 构建是两条独立路径。

## 排查失败

| 失败位置 | 优先检查 |
|---|---|
| `--mrx` 找不到入口或不认识参数 | 选定目录应包含 `ci/integration/run.py`，复现远端结果时匹配检出日志中的框架 SHA |
| 安装包或生成绑定失败 | 核对两个 `package.toml` 映射、`[scripts]` 支持、`tests/syscall.vidl` 的首条诊断及依赖仓库访问 |
| 客户机工具链缺失 | 检查交叉 GCC 与 `objcopy` 的路径和前缀；宿主环境检查通过不代表交叉工具已就绪 |
| 只有某种配置失败 | 复跑同一个 `--job`，核对编译器、`mr_config.h`、marshal 开关和首条失败用例 |
| 套件通过但没有客户机联调记录 | 查看是否启用 `--rv32-guest` 且执行了 `xvm.vidl_compiled_guest` |

[VIDL 验证说明](../documents/vidlc-tests.md) · [文档目录](../documents/README.md) · [仓库首页](../README.md)
