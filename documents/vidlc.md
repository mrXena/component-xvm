# VIDL 接口定义与编译器（vidlc）

一份 `.vidl` 描述客户机可以调用哪些宿主服务。`vidlc` 同时生成客户机 C 包装函数和宿主的参数转换、校验与分发代码。应用只需实现业务回调，并在执行循环中处理 `MR_XVM_RETURN_SYSCALL`。

使用 Python 3.11+。安装 `xvm` 后在 mrX 根目录执行 `python scripts vidlc --help` 查看参数。独立运行编译器只依赖 Python 标准库。

[命令与输出](#命令与输出) · [接口语法](#接口语法) · [客户机 C 接口](#客户机-c-接口) · [数组方向与长度](#数组方向与长度) · [宿主回调](#宿主回调) · [排错与升级](#排错与升级)

## 快速上手

按[接入指南](usage.md#安装组件)将 `mrX/` 和 `component-xvm/` 放在同一目录，启用 `MR_USE_COMPONENT_XVM_MARSHAL`，保留默认的 7 个参数槽。本例让客户机调用 `calc_add(9, 33)`，由宿主计算并返回 `42`。

### 1. 定义接口并生成两端代码

在 **mrX 根目录**创建 `syscall.vidl`：

```text
@id(1) group calc {
    @id(101) add(a: u32, b: u32) -> sum: u32;
}
```

在同一目录执行以下命令。**`--stub-dir` 中的同名文件会被覆盖**，手写的回调实现应放在其他目录。

```bash
python scripts vidlc syscall.vidl --guest-inc-dir ../component-xvm/isa/riscv32/Project/Include --guest-src-dir ../component-xvm/isa/riscv32/Project/User --stub-dir Generated/Stubs
```

| 文件 | 编译到哪一端 | 用途 |
|---|---|---|
| `include/mrX/xvmgen/mr_xvmgen.h` | 宿主 | 类型、回调声明、动作 ID、网关号 |
| `components/xvmgen/xvmgen_riscv32.c` | 宿主 | 地址映射、参数转换、分发和写回 |
| `Generated/Stubs/calc.c` | 仅供参考 | 回调模板，每次生成会覆盖同名文件 |
| `Project/Include/Call/calc.h` | 客户机 | 业务类型、常量和调用声明 |
| `Project/User/Call/calc.c` | 客户机 | 执行 `syscall3()` 的包装函数 |

`mrX::mrx` 自动收集 `components/` 下的 `.c`。客户机工程自动收集 `User/Call/*.c`；手工构建时将 `Project/Include` 加入搜索路径。

### 2. 实现宿主回调

在生成目录外新建 `User/Syscall/calc.c`，加入宿主应用目标。可以从 `Generated/Stubs/calc.c` 复制回调骨架；不要同时编译模板和实现。返回 `0` 表示本次调用成功，业务结果写到 `result` 中。

```c
#include <mrX/mr_config.h>
#if defined(MR_USE_COMPONENT_XVM_MARSHAL)
#include <mrX/components/xvm/mr_xvm.h>

MR_XVM_SYSCALL(calc, add) {
    result->sum = param->a + param->b;
    return 0;
}
#endif /* defined(MR_USE_COMPONENT_XVM_MARSHAL) */
```

### 3. 在客户机调用

将客户机 `Project/User/main.c` 的入口改为：

```c
#include "Call/calc.h"

int main(void) {
    return (int)calc_add(9, 33);
}
```

按[编译与转换](usage.md#编译与转换)重新构建 `firmware` 并更新宿主的 `guest_image.h`。客户机直接取得 `sum`，参数和结果的传输布局封装在 `Call/calc.c` 中。

### 4. 分发并恢复执行

使用接入指南中的 [run_guest()](usage.md#运行客户机)，无需修改执行循环。启用 Marshal 后，宿主收到 `MR_XVM_RETURN_SYSCALL` 时执行以下逻辑：

```c
ret = mr_xvm_syscall(&vm, &event.syscall, MR_NULL);
if (ret != 0) {
    goto _exit;
}
ret = mr_xvm_resume(&vm);
if (ret != 0) {
    goto _exit;
}
```

**预期结果**：`calc_add(9, 33)` 返回 `42`，`run_guest()` 返回 `0`。示例在分发成功后立即恢复。需要等待设备反馈时，可以[暂缓恢复](xvm.md#等待设备反馈)。

若同时处理原始调用，先检查 `event.syscall.nr == MR_XVM_MARSHAL_SYSCALL_NR`，只将网关调用交给 `mr_xvm_syscall()`。为其他服务分配不同的非零调用号。

## 命令与输出

| 工作目录 | 命令 | 用途 |
|---|---|---|
| mrX 根目录 | `python scripts vidlc syscall.vidl` | 使用已安装的包命令 |
| mrX 根目录 | `python components/xvm/scripts/vidlc syscall.vidl` | 直接运行随包安装的独立编译器 |
| component-xvm 根目录 | `python scripts/vidlc tests/syscall.vidl` | 使用仓库测试接口，输出到当前工作目录下 |

### 参数说明

| 参数 | 默认值 / 行为 |
|---|---|
| `FILE` 或 `-i FILE` / `--input FILE` | 指定一个根接口文件，与 `--empty` 互斥 |
| `--inc-dir DIR` | 宿主头文件目录，默认 `include/mrX/xvmgen`，包含路径需能解析 `<mrX/xvmgen/mr_xvmgen.h>` |
| `--src-dir DIR` | 宿主转换代码目录，默认 `components/xvmgen` |
| `--guest-inc-dir DIR` / `--guest-src-dir DIR` | 默认 `Include` / `User`，各自在下方生成 `Call/` |
| `--stub-dir DIR` | 每组生成一个宿主回调模板，**覆盖同名 `<group>.c`**。请指定独立的生成目录 |
| `--marshal-syscall-nr N` | 网关调用号，默认 1，范围 1～2147483647，0 保留给退出 |
| `--abi FILE` | 可重复；不指定时使用随编译器提供的 `riscv32.toml` |
| `--empty` | 生成空宿主接口和返回 `-MR_ENOSYS` 的分发器，**会替换现有宿主绑定** |

### 更新生成文件

相对路径以当前工作目录为准。内容未变时显示 `Unchanged`，新建或替换时显示 `Updated`。编译器在写入前检查输出目标是否冲突。

修改接口后重新生成并编译两端。`--empty`、删组、切换 ABI 和卸载不会自动清理旧客户机文件或模板；检查两端构建清单，移除已失效的包装函数和回调。

## 接口语法

```text
import "shared.vidl";
const MAX_IO: u32 = 256;

@id(2) group file {
    enum state { closed, ready }
    flags mode { read, write }
    record info {
        length: i64;
        access: mode;
    }

    @id(20) open(path@in: string[64], access: mode) -> fd: i32;
    @id(21) write(fd: i32, buf@in(size): u8[MAX_IO], size: u32) -> size: i32;
    @id(23) read(fd: i32, buf@out(size -> size): u8[MAX_IO],
                 size: u32) -> size: i32;
    @id(24) stat(fd: i32, detail@out: info) -> (status: i32, value: state);
    @id(25) close(fd: i32) -> void;
}
```

上例 `shared.vidl` 表示另一个已有接口文件，单文件使用时删除 `import` 行。

### 声明与作用域

- 支持 `//`、`/* ... */`、十进制和十六进制整数。导入相对声明所在文件解析，重复导入只处理一次，循环导入报错。
- 顶层声明可供各组共享，组内声明只在本组可见。`const` 指定整数类型，常量值必须在该类型范围内。`record` 至少一个字段，可嵌套记录或定长数组，不允许递归。声明块以 `}` 结束，字段、动作、常量和导入以分号结束。
- 返回值可以是 `void`、一个具名字段或括号内的多个具名字段。参数与返回字段可同名。

### 组号、动作号与网关

| 字段 | 取值与约束 | `calc.add` 示例 |
|---|---|---|
| 组号 | `@id`，0～65535，在根文件及其导入中唯一 | `1` |
| 组内动作号 | `@id`，0～65535，组内唯一，其他组可复用 | `101` |
| 分发 ID | `(组号 << 16) \| 动作号`，避开 ABI 的 `reserved_ids`，RV32 默认保留 0 | `0x00010065`，放入 `a0` |
| 网关调用号 | 通过 `--marshal-syscall-nr` 指定，同一套绑定共用 | 默认 `1`，放入 `a7` |

### 命名约束

- 避开 C/C++ 保留字和 `_`、`mr_`、`MR_` 前缀。字段名避免 `errno`、`stdin`、`INT32_MAX`、`SIZE_MAX` 等库宏。展平后的 C 名也要唯一，例如 `a.b_c` 和 `a_b.c` 会冲突。
- 编译器检查拼接后的客户机函数名、结构体标签和类型名。例如 `record time` 会生成 `time_t`，`INT32.MAX` 会生成 `INT32_MAX`，两者都与标准库冲突。组内名称可用 `@profix` 避开冲突，顶层声明需直接改名。
- 字段、参数和结果名也要避开生成的枚举和常量宏、`CALL_MARSHAL_SYSCALL_NR` 以及各动作的 `CALL_ID_<组名>_<动作名>`。编译器不读取应用或第三方头文件，仍需检查项目自定义的宏和类型名。

### 数据类型

| 类型 | 表示与限制 |
|---|---|
| `i8/u8`、`i16/u16`、`i32/u32`、`i64/u64` | 固定宽度整数 |
| `f32`、`f64` | IEEE 754 单、双精度 |
| `bool` | 宿主 `mr_uint8_t`，客户机 `uint8_t`；保留原始字节，非零为真 |
| `enum` / `flags` | 分别使用 `i32` / `u32`。枚举默认从 0 递增，标志默认从 1 取后续 2 的幂，可显式赋值 |
| `record` | 字段按声明顺序和 ABI 布局；记录参数需标注方向 |
| `string[N]` | 只支持 `@in`；最大字节数包含结尾 NUL，连续可读范围内未找到 NUL 会失败 |

### 客户机命名前缀

默认使用组名和动作名，例如 `gpio_write(7, 1)`。用 `@profix` 为整组指定前缀，或单独覆盖某个动作：

```text
@id(1) @profix(board) group gpio {
    enum level { low, high }
    @id(1) write(pin: u32, value: level) -> status: i32;
    @profix(fast) @id(2) read(pin: u32) -> value: level;
    @id(3) @profix() reset() -> void;
}
```

```c
int32_t board_gpio_write(uint32_t pin, board_gpio_level_t value);
board_gpio_level_t fast_gpio_read(uint32_t pin);
void gpio_reset(void);
```

- `@id` 和 `@profix` 可交换顺序，各最多出现一次。`@profix(board)` 和 `@profix("board_")` 都生成 `board_`。非空前缀以英文字母开头，后续可用字母、数字或下划线；缺少末尾下划线时自动补齐。
- 组前缀适用于该组的函数、记录和枚举类型。组内常量和枚举成员宏使用大写前缀，例如 `BOARD_CASE_gpio_level_high`。顶层共享声明不随组变化。
- 动作前缀只影响该函数名。省略时继承组前缀，`@profix()` 清空继承的前缀。参数和返回值引用原声明处的类型。
- 前缀不改变 `Call/gpio.h` 路径、宿主回调名或分发 ID。若拼接后出现重复的客户机符号，编译器报告冲突位置。

### 语法速查

下面的 `?`、`*` 和 `+` 分别表示可选、可重复和至少一次。引号中的符号按字面书写。类型、作用域和方向还需满足上述约束。

```text
file         := (import | declaration | group)*
import       := 'import' quoted_path ';'
declaration  := const | enum | flags | record
const        := 'const' ident ':' integer_type '=' integer ';'
enum         := 'enum' ident '{' case (',' case)* ','? '}'
flags        := 'flags' ident '{' case (',' case)* ','? '}'
case         := ident ('=' integer)?
record       := 'record' ident '{' field+ '}'
field        := ident ':' fixed_type ('[' capacity ']')? ';'
group        := annotations 'group' ident '{' (declaration | action)* '}'
action       := annotations ident '(' params? ')' '->' returns ';'
annotations  := id profix? | profix id
id           := '@id(' integer ')'
profix       := '@profix(' (ident | quoted_prefix)? ')'
params       := param (',' param)*
param        := ident direction? ':' param_type
direction    := '@in' ('(' length ')')?
              | '@out' ('(' (length '->')? ident ')')?
              | '@inout' ('(' length ('->' ident)? ')')?
param_type   := fixed_type ('[' capacity ']')? | 'string' '[' capacity ']'
returns      := 'void' | result | '(' result ',' result (',' result)* ')'
result       := ident ':' fixed_type
fixed_type   := integer_type | 'f32' | 'f64' | 'bool' | ident
integer_type := 'i8' | 'u8' | 'i16' | 'u16' | 'i32' | 'u32' | 'i64' | 'u64'
capacity     := integer | ident
length       := factor ('*' factor)*
factor       := integer | ident | '(' length ')'
```

## 客户机 C 接口

上面的 `file` 组会生成如下调用方式：

```c
#include "Call/file.h"

void example(void) {
    uint8_t buf[64];
    file_info_t info;
    file_state_t state;
    int32_t status;
    int32_t fd = file_open("/tmp/x", CASE_file_mode_read);
    if (fd < 0) {
        return;
    }
    int32_t count = file_read(fd, buf, sizeof(buf));
    if (count > 0) {
        /* buf[0..count) 有效 */
    }
    file_stat(fd, &info, &status, &state);
    file_close(fd);
}
```

- 输入标量按值传递。字符串、数组和记录传指针，`@in` 指向只读数据。`@out` / `@inout` 标量传有效的可写指针，前者不读取初值，后者先读再写。
- 单个业务值按声明类型直接返回，包括枚举和记录。多个返回字段按声明顺序追加为可写的输出指针，函数返回 `void`。无返回字段的函数也返回 `void`。这些输出指针必须有效，避免与其他输出共用存储。
- 生成的头文件保留业务类型、常量和函数声明。网关号、组合 ID 和调用对象仅在客户机 `.c` 中使用。调用对象占用客户机栈；返回大型记录时编译器可能使用 `memcpy`、`memset`，无 libc 的固件需提供相应实现。
- 生成的 Doxygen 注释用 `@param[in]`、`@param[out]`、`@param[in,out]` 标出方向，分行说明容量、初始数量与有效写回数量。`@return` 标明返回值的含义，`@note` 提醒直接借用内存时的写入行为。

## 数组方向与长度

先看 `[]` 中的编译期容量 `N`，再看本次提供或读取的数量 `n`，最后看返回字段指定的写回数量 `m`。单位是**元素**。例如 `u16[8]` 最多容纳 8 个元素，占 16 字节。

| 声明 | 要求映射的元素数 | 读取初值 | 写回数量 |
|---|---:|---:|---:|
| `@in: T[N]` | N | N | 0 |
| `@in(n): T[N]` | n | n | 0 |
| `@out: T[N]` | N | 0 | N |
| `@out(m): T[N]` | N | 0 | m |
| `@out(n -> m): T[N]` | n | 0 | m |
| `@inout: T[N]` | N | N | N |
| `@inout(n): T[N]` | n | n | n |
| `@inout(n -> m): T[N]` | N | n | m |

以 `file.read` 为例：`buf@out(size -> size): u8[256]` 中左侧 `size` 来自 `param->size`，右侧来自 `result->size`。客户机提供 64 字节时，回调最多写 64 字节。读到 12 字节就返回 `result->size = 12`，文件结束填 `0`，业务错误可填负值。

- `N` 必须是正整数或具名编译期常量。输入长度允许非负整数、整数常量、无符号输入标量、乘法和括号，例如 `@in(w * h)`。支持引用后面声明的参数。溢出或数量超限返回 `-MR_ERANGE`。
- 输出数量必须绑定本动作的整数返回字段。有符号数量小于等于 0 时，跳过该数组的转换写回，保留结果字段。`@inout(n -> m)` 允许增长，须提供完整的 `N`；即使 `n = 0` 也要映射整个容量。
- 实际映射数量为零时忽略客户机地址，回调收到空指针。非零映射按地址和权限检查，客户机地址 `0` 仍可能指向只读镜像。
- `param`、`result` 和外部缓冲区一起检查别名。只读范围之间可以重叠；只要有一个范围可写，部分或全部重叠就返回 `-MR_EINVAL`。首尾相接合法。

## 宿主回调

`mr_xvm_syscall(xvm, syscall, priv)` 将 `priv` 原样传给本次宿主回调。应用负责上下文的类型和寿命；不需要上下文时传 `MR_NULL`。XVM 不保存该指针，客户机也无法通过 VIDL 指定它。

`MR_XVM_SYSCALL(组名, 动作名)` 由 `vidlc` 生成对应的形参，`xvm` 固定在首位，`priv` 固定在末尾：

| VIDL 动作 | 回调可用的形参（按顺序） |
|---|---|
| `add(a: u32, b: u32) -> sum: u32` | `xvm, param, result, priv` |
| `set(value: u32) -> void` | `xvm, param, priv` |
| `get() -> value: u32` | `xvm, result, priv` |
| `ping() -> void` | `xvm, priv` |

例如，宿主在执行循环外定义 `mr_uint32_t calls = 0;`，每次分发传入 `mr_xvm_syscall(&vm, &event.syscall, &calls)`，即可在 `calc.add` 回调中统计调用次数：

```c
MR_XVM_SYSCALL(calc, add) {
    mr_uint32_t *calls = priv;
    if (calls) {
        ++*calls;
    }
    result->sum = param->a + param->b;
    return 0;
}
```

`param` 对应动作括号内的参数，`result` 对应 `->` 后的业务返回字段。标量默认按值输入，显式 `@out` / `@inout` 标量通过 `param` 内联字段写回。数组、记录和字符串参数在宿主表示为指针，输入为只读。`param`、`result` 及其中的缓冲区指针只在回调期间有效。

### 业务结果与分发错误

| 结果 | 回调怎么写 | 宿主怎么做 |
|---|---|---|
| 正常完成 | 填完所有输出，返回 `0` | 分发器写回结果并将原始返回槽置 0，宿主决定何时恢复 |
| 业务拒绝，例如无效文件描述符 | 填 `result->size = -MR_EBADF` 等业务字段，回调仍返回 `0` | 恢复后 `file_read()` 直接返回该负值 |
| 调用本身无法完成 | 返回负的 `mr_err_t`，或由分发器拒绝无效请求 | `mr_xvm_syscall()` 向宿主报错，跳过后续转换写回；虚拟机保持暂停，由宿主决定后续处理 |

以 `file.read` 为例，下面的示例设备只接受描述符 `42`，每次最多返回一个字节。`size` 为 0 时缓冲区可以为空。

```c
MR_XVM_SYSCALL(file, read) {
    if (param->fd != 42) {
        result->size = -MR_EBADF;
    } else if (param->size == 0U) {
        result->size = 0;
    } else {
        param->buf[0] = 'A';
        result->size = 1;
    }
    return 0;
}
```

每次系统调用暂停只允许进入一次分发器。即使校验或回调失败，再次分发也会返回 `-MR_EPERM`。客户机函数只返回业务值。分发失败时，宿主应按策略保持暂停、处理异常或结束实例。仅改写 `a0` 并恢复不会产生有效的业务结果。

### 缓冲区与写回

**不要依赖隐式清零。** 回调成功前写全 `result` 和内联输出字段。`u8[]` 及合法字符串直接借用客户机内存，可写字节数组的修改在回调失败或输出长度超限时也无法回滚。写前检查容量；有外部副作用的动作不要自动重试。

其他数组通常使用独立转换区，成功且所有输出数量合法后才写回。数值数组按映射数量和宿主元素大小分配，记录数组使用堆。单个动作有 64 字节的局部记录对象预算，优先安排包含记录的返回对象，超额部分使用堆。该预算不包含其余局部变量。`bool[]` 也有独立转换区。处理大数组时可按实际数量分批调用。

生成器会根据类型大小、字段偏移、字节序和地址对齐选择批量复制或逐字段转换。带填充的记录只写回有效字段，客户机的填充字节保留。编译时的布局优化不能代替 ABI 一致性检查。需要从旧版 `mr_bool_t` 绑定迁移时，重新生成并编译两端，使用 `if (value)` 判断真假。

## ABI 与多目标

```text
RV32 ECALL
  a7  CALL_MARSHAL_SYSCALL_NR     gateway (default 1)
  a0  (group << 16) | action      param[0]
  a1  guest address of param      param[1]
  a2  guest address of result     param[2]
```

空参数或空结果的地址传 0，后续槽位不前移。至少需要三个参数槽。生成的 `mr_xvm_<isa>_marshal()` 检查网关号，再按动作 ID 分发。客户机包装函数忽略 `syscall3()` 的 `a0` 返回值。

默认目标为 32 位小端地址，`u64` / `f64` 按 8 字节对齐。字段按声明顺序自然对齐，对象尾部按最大对齐取整。宿主和客户机必须使用同一份 VIDL、网关号与 ABI；协议没有运行时版本协商。不兼容的布局变更应分配新动作 ID。

重复传 `--abi FILE` 可生成多套宿主源文件和一个公共宿主头。显式指定 ABI 时列全所有目标。多目标客户机文件分别位于 `<根目录>/<abi>/Call/`，按目标选择包含目录。目标名决定入口和文件名，必须唯一。

## 排错与升级

**从旧版升级**：先把手写回调移出 `--stub-dir` 或为该选项改用新的专用目录。给每个组添加 `@id(...)`，把客户机原先构造参数和结果对象的代码改为直接调用，更新函数、类型和常量名称后重新生成并编译两端。组内符号如需沿用 `call_` 前缀，可显式指定 `@profix(call)`。

**已使用新版客户机接口的宿主**：为 `mr_xvm_syscall()` 补上第三个实参，重新生成宿主绑定并编译。自定义 ISA marshal 和手写函数签名末尾增加 `void *priv`；使用 `MR_XVM_SYSCALL` 宏的回调自动获得该形参。若回调内原有同名局部变量，需要改名。手动恢复策略保持不变。

| 现象 | 处理 |
|---|---|
| 找不到 `vidlc` 或清单拒绝 `[scripts]` | 更新支持插件的 mrX，重新安装 `xvm`，运行 `python scripts vidlc --help` |
| `array capacity must be a compile-time constant` | 把 `u8[size]` 改为 `u8[MAX_IO]`，通过方向注解绑定运行时 `size` |
| `-MR_ENOSYS` | 核对 ISA 分发回调、网关、动作 ID，以及模板是否仍返回占位错误 |
| `-MR_EPERM` | 先检查[分发条件](xvm.md#分发条件)，再检查输出缓冲区是否可写 |
| `-MR_EINVAL` | 检查地址、连续映射长度、字符串结尾和可写范围重叠 |
| `-MR_ERANGE` / `-MR_ENOMEM` | 分别检查输入乘积和输出数量，或为转换对象提供足够堆空间 |
| 升级后字段值异常 | 同时重新生成并编译两端；检查 `bool` 字节宽度、结构体布局和旧模板的条件编译 |

语法和语义错误会标明文件、行列和相关源码。编译诊断失败时不会替换已有绑定。旧版 `service` 和 `define` 分别迁移到 `group` 和具名类型的 `const`；每个组和动作都要声明 `@id(...)`。

[文档目录](README.md) · [运行手册](xvm.md) · [完整测试接口](https://github.com/mrXena/component-xvm/blob/main/tests/syscall.vidl) · [绑定验证](vidlc-tests.md)
