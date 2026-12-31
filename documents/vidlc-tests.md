# VIDL 绑定验证

修改 `.vidl` 或编译器后，可以分别检查生成的 C 接口、宿主分发和客户机执行结果。使用 `--rv32-guest` 时，集成任务会交叉编译客户机，在 RV32 解释器中执行 ECALL 并检查返回值。

## 复现步骤

从 **component-xvm 源码根目录**执行。相邻的 `../mrX` 提供包管理和集成测试工具，其他目录布局可通过 `ci/run.py --mrx DIR` 指定框架。运行单独的包测试时也要确认日志没有显示 `skipped`。

| 验证范围 | 命令 |
|---|---|
| 接口语法、诊断和代码生成 | `python -B tests/test_vidlc.py -v` |
| 包安装、卸载及命令插件 | `python -B tests/test_package.py -v` |
| Win64 宿主分发 | `python -B ci/run.py --job win64` |
| Win64 宿主和 RV32 客户机联调 | `python -B ci/run.py --job win64 --rv32-guest` |
| 关闭 Marshal 后的原始事件 | `python -B ci/run.py --job win64-no-marshal` |

需要跨位宽和内存检测时，运行 `python -B ci/run.py --mrx ../mrX --rv32-guest`。工具链、平台依赖和任务选择见 [CI 说明](https://github.com/mrXena/component-xvm/blob/main/ci/README.md)。

## 如何读结果

| 层次 | 输入与入口 | 通过条件 |
|---|---|---|
| 编译器 | `tests/test_vidlc.py` | 正确输入产生预期类型和分发代码，错误输入报告位置，已有输出保持不变 |
| 包生命周期 | `tests/test_package.py` | 核心与 ISA 可分别安装、卸载；插件与独立入口生成物逐字节一致；生成文件保留 |
| 事件生命周期 | `tests/xvm.c` | `execute_arithmetic_and_syscall` 覆盖原始应答或分发；`syscall_dispatch_state` 在两种配置下均检查暂停、恢复和重载时的标志 |
| 宿主分发 | `tests/vidl.c` | 调用号、动作 ID、参数槽、地址权限、别名和数量按约定处理，无临时分配泄漏 |
| 客户机联调 | `tests/rv32_guest.c.in`、`ci/guest.py` | `xvm.vidl_compiled_guest` 实际运行，客户机核对各次结果后以 0 退出 |
| 关闭 Marshal | `win64-no-marshal` | 宿主能在没有生成绑定的条件下编译，原始事件测试通过 |

测试接口 `tests/syscall.vidl` 含 `file`、`sys` 两个组和 15 个动作。真实客户机依次执行 `open`、`write`、`seek`、`read`、`stat`、`close`、`narrow`、`split`、`latest`、失败的 `read` 和 `ping`。核对 64 位位置、缓冲区尾部哨兵、多个输出、标量写回、按值返回的记录和业务负值。`file.open` 与 `sys.ping` 共用组内动作号 20，分发时验证高 16 位不同。

## 修改生成器时重点检查

| 改动 | 建议保留的边界用例 |
|---|---|
| 语法与名称检查 | 导入重复或成环、作用域、保留名、展平后符号冲突、重复 ID 的两处位置 |
| ABI 和类型布局 | 32 / 64 位地址、大小端、嵌套记录、非对齐字段、填充字节不变、非零 `bool` 原值 |
| 调用分发 | 网关号和动作 ID 分开，空 `param` / `result` 仍保留地址槽，宿主 `priv` 原样传递且允许 `MR_NULL`，未知动作返回 `-MR_ENOSYS` |
| 重复分发 | 非暂停、手动暂停和重入均拒绝分发；未注册分发器时保留事件，进入分发器后成功或失败均只能处理一次 |
| 数组与字符串 | 八种方向写法、零长度、长度乘积溢出、输出数量超限、NUL 在边界内外、`@inout` 增长区 |
| 内存映射 | 地址 0、只读区、映射不足、只读重叠、写范围重叠和首尾相接 |
| 失败处理 | 业务负结果与回调失败分开验证；直接映射的 `u8[]` 修改可见，转换区失败不写回 |
| 代码生成 | C99、C++ 链接保护、按组输出、编译开关、宏值第 41 列、客户机头文件只暴露业务接口、模板随接口更新 |

## 在临时工程中检查更新行为

复制一份接口到独立的 mrX 工程，安装 `xvm`，从工程根目录连续两次执行：

```bash
python scripts vidlc syscall.vidl --stub-dir Generated/Stubs
```

1. 首次创建绑定和模板。再次生成，未改动的文件均应显示 `Unchanged`。手写实现放在 `Generated/Stubs` 外。
2. 在接口中增加动作，重新生成。检查相应组的模板显示 `Updated` 并包含新动作，客户机头文件无传输用的参数和返回结构体。
3. 在副本中引入重复 ID，检查报错的文件、行列和首次声明位置。确认失败没有替换之前的绑定。
4. 删除一个组后，检查构建列表中是否仍有旧的 `Call/*.c`。卸载组件时也要单独处理这些派生文件。

## 记录验证结果

记录组件和 mrX 的提交号、本地改动、完整命令与工具链版本。逐项记录选中的任务、退出码、失败和跳过的用例。验证客户机联调时，确认日志包含 `xvm.vidl_compiled_guest` 的执行结果。关闭 Marshal 的任务只验证原始事件。

返回[VIDL 手册](vidlc.md) · [文档目录](README.md)。
