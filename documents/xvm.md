# 虚拟机（XVM）

宿主调用 `mr_xvm_execute()`，让客户机在指定步数内运行。遇到系统调用、异常或退出时，执行提前返回。宿主负责处理事件、调度实例和决定恢复时机。

| 项目 | 说明 |
|---|---|
| 功能宏 | `MR_USE_COMPONENT_XVM` |
| 头文件 | `<mrX/components/xvm/mr_xvm.h>` |
| 依赖 | mrX 对象、原子操作、字符串与内存接口；动态创建需要可用的分配器 |
| 示例 | [构建并运行 RV32 固件](usage.md) · [生成系统调用](vidlc.md#快速上手) |
| 测试 | `tests/xvm.c`、`tests/vidl.c`，套件名 `xvm` |

## 配置

| 配置项 | 类型 | 默认值 | 说明 |
|---|---|---|---|
| `MR_USE_COMPONENT_XVM` | bool | n | 启用核心，使用前需要注册 ISA |
| `MR_USE_COMPONENT_XVM_MARSHAL` | bool | y | 启用 `mr_xvm_syscall()` 和 ISA 分发入口，编译前运行 `vidlc` |
| `MR_CFG_XVM_SYSCALL_PARAM_NUM` | int | 7 | 系统调用参数槽数。开启 Marshal 时 3～64，否则 1～64 |
| `MR_USE_COMPONENT_XVM_MMIO` | bool | n | 允许为实例注册外设区域 |
| `MR_CFG_XVM_MMIO_NUM` | int | 8 | 每实例的用户区域数，1～64 |
| `MR_USE_COMPONENT_XVM_DEBUG` | bool | n | [调试探针与断点](debug.md) |
| `MR_USE_COMPONENT_XVM_GDB` | bool | n | [GDB 远程调试](gdb.md)，依赖 DEBUG |

使用 `"riscv32"` 时另装 `xvm-isa-riscv32` 并启用 `MR_USE_COMPONENT_XVM_RISCV32`。后端注册发生在 `MR_INIT_LEVEL_MODULE`，先在宿主启动流程中执行 `mr_user_init()`，再创建实例。

## 快速上手

完整的 `run_guest()` 示例见[接入指南](usage.md#运行客户机)。单个实例在没有调试探针时的状态变化如下：

```text
init / create -> INIT --load--> RUNNING --exit--> ENDED
                                   |
                                   +-- syscall / pause --> PAUSED --resume--+
                                   |                                        |
                                   +-- exception --------> EXCEPT --resume--+
                                   ^                                        |
                                   +----------------------------------------+
```

`RUNNING` 表示可以调用 `mr_xvm_execute()`，实例只在宿主调用期间执行。`step` 是步数上限，RV32 进入中断或异常处理也会消耗步数。需要限制实际运行时间时，由宿主在批次之间检查时钟。

## 创建与加载

| 接口 | 存储责任 | 失败时 |
|---|---|---|
| `mr_xvm_init(xvm, isa_name, data, data_size)` | 调用者提供对象和工作区，需覆盖所有引用的使用期 | 找不到 ISA 返回 `-MR_ENOENT`，只删除已成功初始化的实例 |
| `mr_xvm_create(isa_name, data_size)` | 一次堆分配容纳对象和工作区 | 分配或初始化失败返回 `MR_NULL` |
| `mr_xvm_load(xvm, image, image_size, entry)` | 实例借用镜像地址，宿主保持镜像有效且内容不变 | 未取得执行锁时返回 `-MR_EBUSY` 或 `-MR_ENOENT`；后端加载失败则回到 `INIT` |

加载前保证 `image` 非空、`image_size > 0`、`entry >= image_size`。未取得执行锁时原实例保持不变。取得锁后，核心清零工作区，再调用 ISA 的 `load`。**后端加载失败也会丢失原客户机状态**，实例回到 `INIT`。重新加载成功后，实例进入 `RUNNING`，地址断点和跳过标记清空，用户 MMIO 区域和调试探针仍保留。

RV32 模板使用以下布局。`entry` 传 `0x20000000`，初始 PC 为 `0`。镜像输入是裸二进制，ELF 的文件头和调试信息不参与取指。

```text
Host workspace:    | padding | core_t | guest RAM |

Guest addresses:   0             image_size       entry            entry + RAM
                   | R/O image   | unmapped       | R/W RAM        |
```

工作区大小至少要容纳对齐填充、`sizeof(core_t)` 和客户机实际需要的 RAM。后端状态大小受缓存配置和宿主类型宽度影响。即使加载成功，剩余空间也可能容不下客户机栈。可在加载后用 `mr_xvm_datamem_map()` 核实：

```c
#include <mrX/components/xvm/mr_xvm.h>

mr_err_t check_guest_ram(mr_xvm_t *vm) {
    mr_bool_t writable;
    mr_ssize_t size;
    void *memory;

    /* Check the 1 KiB RAM required by the RV32 template */
    size = mr_xvm_datamem_map(vm, 0x20000000UL, &memory, &writable);
    if (size < 0) {
        return (mr_err_t)size;
    }
    if ((!writable) || (size < 1024)) {
        return -MR_ENOMEM;
    }
    return 0;
}
```

## 执行事件

`mr_xvm_execute(xvm, &event, step)` 返回 `mr_xvm_return_t`。`event` 是联合体，先判断返回值，再读取对应成员。以下为单执行者、未附加调试探针时的常规路径。

| 返回值 | 可读取的内容 | 实例状态及下一步 |
|---|---|---|
| `MR_XVM_RETURN_NONE` | `event.none.step` | 预算用完时仍为 `RUNNING`，下轮继续；没有进展时先查状态 |
| `MR_XVM_RETURN_SYSCALL` | `event.syscall.nr`、`param[]`、`ret` | 已 `PAUSED`。完成服务，写回响应并恢复 |
| `MR_XVM_RETURN_EXCEPT` | `event.except.nr` | 已 `EXCEPT`。记录 PC、原因及相关寄存器，修复后再恢复或重载 |
| `MR_XVM_RETURN_EXIT` | 无独立的退出值成员 | 正常退出进入 `ENDED`。RV32 模板的退出码在 `a0`，重跑需重新加载 |

- **预算与进度**：预算耗尽后可直接执行下一批。实例未运行、执行锁忙或探针处于 `HOLD` 时都可能得到 `NONE` 且步数为 0。宿主应让出执行机会，避免空转。
- **暂停与恢复**：`mr_xvm_pause()` 尝试将 `RUNNING` 改为 `PAUSED`，不会等待正在执行的批次结束。`mr_xvm_resume()` 接受 `PAUSED` 和 `EXCEPT`，其他状态返回 `-MR_EPERM`。恢复不会自动修复故障指令。
- **异常**：RV32 先尝试将可处理的异常送入客户机 `mtvec`，没有可用向量时才向宿主报告。断点和 `EBREAK` 直接报告 `MR_XVM_EXCEPT_NR_BREAK`。已附加探针时，异常交给[调试回调](debug.md)，外层可能看到 `NONE`。
- **删除**：若实例已有 `DYING` 标志，仍持有引用的调用者执行时也可能收到 `EXIT`。此时结束调度，不再把寄存器解释为正常退出码。

## 系统调用

RV32 把 `a7` 作为调用号。`0` 直接退出；非零调用触发 `SYSCALL`，`a0`～`a6` 依次复制到最多七个参数槽，额外槽补零。每个槽是指向后端暂存值的 `mr_uint64_t *`，读取第一个参数用 `*event.syscall.param[0]`。

| 处理方式 | 宿主收到 `SYSCALL` 后 | 客户机恢复后 |
|---|---|---|
| 原始事件 | 读取参数，将返回值写入 `*event.syscall.ret` | 下次进入 RV32 执行循环时，返回槽低 32 位写入 `a0` |
| [VIDL](vidlc.md#宿主回调) | 调用 `mr_xvm_syscall(vm, &event.syscall, priv)`，检查分发返回值 | 包装函数从写回的业务字段取得结果，忽略 `a0` |

处理完成后由宿主显式调用 `mr_xvm_resume(vm)`。`priv` 是本次分发的宿主上下文，可传 `MR_NULL`。同一实例的分发、恢复、重载和销毁必须串行执行。分发时只能传入当前实例的本次事件。后端会复用参数槽，框架无法识别误传的旧事件副本。

### 分发条件

无论是否开启 Marshal，`mr_xvm_execute()` 收到系统调用时都会设置 `MR_XVM_FLAG_SYSCALL` 并暂停实例。手动暂停不会设置该标志。直接写入返回槽不会改变标志；恢复执行或重新加载时由核心清除。

启用 Marshal 后，`mr_xvm_syscall()` 按以下顺序检查：

| 条件 | 返回值 | 本次事件 |
|---|---|---|
| 状态不是 `PAUSED` | `-MR_EPERM` | 不进入分发器 |
| ISA 未注册分发器 | `-MR_ENOSYS` | 保留待分发标志 |
| 没有待分发标志，包括手动暂停、重复分发或回调内重入 | `-MR_EPERM` | 不进入分发器 |
| 允许分发 | 返回 ISA 分发器的处理结果 | 进入前原子清除标志，校验或回调失败也不能再次分发 |

例如，ISA 未注册分发器与分发器拒绝未知动作都可能返回 `-MR_ENOSYS`。后者已经消费了事件。分发失败时实例保持暂停，由宿主决定如何处理。

### 等待设备反馈

VIDL 回调同步返回。需要等待设备反馈时，可以把等待和取结果拆成两次调用。等待期间，宿主保持当前实例暂停，继续调度其他实例。

例如，客户机先监听信号，再启动设备，等待最多 1000 ms。以下函数名由应用定义：

```c
signal_listen(SIGNAL_A | SIGNAL_B);
motor_start();
signal_suspend(1000);
int32_t signal = signal_get();
```

1. `signal_listen()` 的宿主回调通过 `priv` 取得实例上下文，登记监听条件。从此时起记录匹配的信号，避免漏掉 `motor_start()` 期间到达的反馈。
2. `signal_suspend()` 的回调设置截止时间并返回 `0`。分发成功后，若已有反馈，宿主立即恢复实例；否则保持 `PAUSED`，直到收到反馈或超时。宿主先保存结果，再调用一次 `mr_xvm_resume()`。
3. 客户机恢复后调用 `signal_get()`，宿主将保存的信号或超时码写入本次调用的 `result`。客户机按信号执行对应动作；超时时可停机、重新监听并限次重试。

每次重试都要排除上一轮迟到的反馈。等待期间客户机无法执行中断处理程序，因此信号和超时应由宿主检测。

直接处理原始系统调用时，异步服务可以按下面的顺序处理：

1. 收到 `SYSCALL` 后保持暂停，保存请求所需值、返回位置和实例引用。先建立等待状态，再提交请求，以便处理同步完成的回调。
2. 将完成通知交回负责该实例的调度上下文，由它验证请求仍有效并写回数据。
3. 恢复实例、重新调度并归还临时引用。取消、重载或销毁前先终止未完成的请求。

## 生命周期与并发

- `mr_xvm_del()` 标记删除并归还初始引用。最后一个引用释放时归还 ISA 引用，动态实例同时释放存储。静态实例和外部镜像由调用者管理。
- 跨执行上下文传递实例前，先在已有有效引用时调用 `mr_xvm_get()`，检查返回指针，用完调用 `mr_xvm_put()`。引用只保证对象寿命。
- `load`、`execute`、MMIO 注册和注销竞争同一执行锁。寄存器、内存、中断、MMIO 读写及调试操作需要宿主另行串行化。推荐单个调度者驱动实例，其他线程通过队列提交请求。

## API 速查

### 实例与执行

| API | 说明 |
|---|---|
| `mr_xvm_init()` / `mr_xvm_create()` | 使用调用者存储或动态分配实例，详见[创建与加载](#创建与加载) |
| `mr_xvm_load()` | 加载或重新加载镜像。RV32 的 `entry` 是 RAM 基址 |
| `mr_xvm_execute(vm, &event, step)` | 运行至预算耗尽或出现[执行事件](#执行事件) |
| `mr_xvm_status(vm)` | 查询当前状态 |
| `mr_xvm_pause(vm)` / `mr_xvm_resume(vm)` | 请求暂停；从 `PAUSED` 或 `EXCEPT` 恢复 |
| `mr_xvm_syscall(vm, &event.syscall, priv)` | 同步分发当前系统调用，需开启 Marshal |
| `mr_xvm_get(vm)` / `mr_xvm_put(vm)` | 获取和归还临时引用 |
| `mr_xvm_del(vm)` | 标记删除，归还初始引用 |

### 寄存器、内存与中断

| API | 返回值和约束 |
|---|---|
| `mr_xvm_reg_load(vm, nr, &val)` / `mr_xvm_reg_store(vm, nr, val)` | RV32 编号 0～31 为 `x0`～`x31`，32 为 PC。`x0` 恒为 0；写寄存器取低 32 位 |
| `mr_xvm_datamem_load(vm, addr, dst, size)` | 返回实际复制字节数，遇映射边界可短读 |
| `mr_xvm_datamem_store(vm, addr, src, size)` | 返回实际写入字节数，遇映射边界可短写，写只读区返回 `-MR_EPERM` |
| `mr_xvm_datamem_map(vm, addr, &ptr, &writable)` | 返回从该地址起可连续访问的字节数，同时给出借用指针及写权限 |
| `mr_xvm_interrupt(vm, irq, active)` | 置位或撤销中断；`INIT`、`ENDED` 返回 `-MR_EPERM`，无后端支持返回 `-MR_ENOSYS` |

寄存器和内存接口在 `INIT` 下返回 `-MR_EPERM`。RV32 地址 `0` 可以指向只读镜像；未映射地址返回 `-MR_EINVAL`。读写完整对象时要检查实际长度，直接映射时还要检查权限。跨客户机 ABI 传递结构体优先使用 VIDL。运行不可信代码时，仍需独立评估资源消耗、宿主回调和隔离边界。

## MMIO 区域

开启 `MR_USE_COMPONENT_XVM_MMIO` 后，可将一段客户机地址绑定到宿主操作表。以下示例在 RV32 用户外设窗口放置一个 32 位只读计数器。由宿主提供 `counter`，确保它在注销前始终有效。

```c
#include <mrX/components/xvm/mr_xvm.h>

static mr_err_t counter_load(void *user, mr_uint64_t offset, mr_size_t size,
                             mr_uint64_t *val) {
    /* Check register access */
    if ((offset != 0U) || (size != 4U)) {
        return -MR_EINVAL;
    }
    *val = *(const mr_uint32_t *)user;
    return 0;
}

static const mr_xvm_mmio_ops_t counter_ops = {
    .load = counter_load,
    .store = MR_NULL,
};

mr_err_t counter_register(mr_xvm_t *vm, mr_uint32_t *counter) {
    return mr_xvm_mmio_register(vm, 0x42000000UL, 4U, &counter_ops, counter);
}
```

| API | 说明 |
|---|---|
| `mr_xvm_mmio_register(vm, base, size, ops, user)` | 长度为 0 或地址溢出返回 `-MR_EINVAL`，与已注册区域重叠返回 `-MR_EEXIST`，表满返回 `-MR_ENOMEM` |
| `mr_xvm_mmio_unregister(vm, base)` | 按基址注销，找不到区域返回 `-MR_ENOENT` |
| `mr_xvm_mmio_load(vm, addr, size, &val)` | 从单个区域读取，回调接收区域内偏移和字节数 |
| `mr_xvm_mmio_store(vm, addr, size, val)` | 写入单个区域，示例计数器未提供写回调，返回 `-MR_EPERM` |

`ops` 和 `user` 都由宿主提供，注销前保持有效。一次读写必须完全落在同一区域，未匹配返回 `-MR_ENOENT`，缺少对应回调返回 `-MR_EPERM`。RV32 优先处理 PLIC 和 CLINT，客户机访问其他区域失败会产生访问异常。普通 `datamem_*` 接口不会调用外设回调。

## 自定义 ISA

后端在 `mr_xvm_isa_ops_t` 中提供以下操作。核心负责实例状态和系统调用标志，后端负责指令语义、寄存器、地址映射和事件数据。

| 操作 | 后端职责 |
|---|---|
| `load` | 通过 `MR_XVM_BIN(vm)` 和 `MR_XVM_DATAMEM(vm)` 获取镜像与工作区，检查容量并复位 CPU 状态 |
| `execute` | 按步数执行，填写对应事件并返回原因。系统调用参数和返回槽在宿主处理期间必须有效 |
| `mem_map` | 按客户机地址返回连续映射长度、宿主指针及写权限 |
| `reg_load` / `reg_store` | 实现寄存器访问。接入 GDB 时提供包含 `"pc"` 的目标寄存器描述 |
| `interrupt` | 可选，更新指定中断线的状态。未实现时 `mr_xvm_interrupt()` 返回 `-MR_ENOSYS` |

接入调试探针时，在取指前调用 `mr_xvm_debug_break_hit()`。命中后向核心报告 `MR_XVM_RETURN_EXCEPT`，将 `event->except.nr` 设为 `MR_XVM_EXCEPT_NR_BREAK`。

1. 用 `MR_XVM_ISA_INIT(name, ops, target)` 静态构造，或调用 `mr_xvm_isa_init(isa, name, ops, target)`。启用 Marshal 时可在注册前用 `mr_xvm_isa_marshal_set()` 绑定分发函数。
2. `mr_xvm_isa_register()` 按名称注册并持有引用，重名返回 `-MR_EEXIST`。`mr_xvm_isa_find()` 成功时带引用，与 `mr_xvm_isa_get()` 一样要配对 `mr_xvm_isa_put()`。`mr_xvm_isa_target()` 读取目标描述。
3. 停止新增使用后用 `mr_xvm_isa_unregister()` 移出注册表，再调用 `mr_xvm_isa_del()`。仍注册时删除返回 `-MR_EBUSY`。已有实例可能继续引用后端，最后一个引用结束前保留描述对象、名称、操作表和代码。

返回[文档目录](README.md) · [仓库首页](../README.md)。
