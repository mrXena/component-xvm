# 虚拟机（XVM）

指令步进调度的可扩展虚拟机框架：宿主通过 `mr_xvm_execute()` 按步数预算驱动客户机执行，客户机通过系统调用和异常事件与宿主交互，指令集架构（ISA）以运行期注册方式插拔。内置 `"riscv32"` 后端提供 RV32IM 指令集、机器模式 CSR/trap 与外部中断注入。后端的 `core_load16/32` 和 `core_store16/32` 按小端序逐字节读写，支持未对齐的宿主内存地址，读写结果与宿主字节序无关。

| 项目   | 说明                                                                                                                                                                                                               |
|--------|--------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------|
| 功能宏 | `MR_USE_COMPONENT_XVM`（RISCV32 ISA 包提供 `MR_USE_COMPONENT_XVM_RISCV32`）                                                                                                                                        |
| 头文件 | `<mrX/components/xvm/mr_xvm.h>`（自动引入 `mr_xvm_isa.h`，开启对应功能时引入 `mr_xvm_mmio.h` 与 `mr_xvm_debug.h`）                                                                                                 |
| 依赖   | [对象系统](https://github.com/mrXena/mrX/blob/develop/documents/kernel/object.md)、[内存分配](https://github.com/mrXena/mrX/blob/develop/documents/libc/malloc.md)（仅 `mr_xvm_create`）、[调试器](debug.md)（可选） |
| 测试   | `tests/xvm.c`                                                                                                                                                                                                      |
| 工具链 | [xvm-isa-riscv32](https://github.com/mrXena/component-xvm/blob/main/isa/riscv32/README.md)（独立 ISA 包；客户机固件模板与 GCC 工具链仅在源码仓库提供） |

核心包 `xvm` 与 ISA 包分开安装：只有安装 `xvm-isa-riscv32` 后 `"riscv32"` 后端及其 `MR_USE_COMPONENT_XVM_RISCV32*` 配置项才可用。

## 配置

| 配置项                                     | 类型 | 默认值 | 说明                                                                         |
|--------------------------------------------|------|--------|------------------------------------------------------------------------------|
| `MR_USE_COMPONENT_XVM`                     | bool | n      | 启用 XVM 核心                                                                |
| `MR_USE_COMPONENT_XVM_MARSHAL`             | bool | y      | 启用 [VIDL 绑定](vidlc.md) 和 `mr_xvm_syscall()`；关闭后由宿主处理原始事件   |
| `MR_CFG_XVM_SYSCALL_PARAM_NUM`             | int  | 7      | 系统调用参数槽数，开启 marshalling 时为 3~64，关闭时为 1~64                  |
| `MR_USE_COMPONENT_XVM_MMIO`                | bool | n      | 启用可扩展 MMIO 外设区域映射接口                                             |
| `MR_CFG_XVM_MMIO_NUM`                      | int  | 8      | 单个虚拟机实例最多注册的 MMIO 区域数，范围 1~64                              |
| `MR_USE_COMPONENT_XVM_RISCV32`             | bool | n      | 启用 RISCV32（RV32IM）ISA 后端，注册名为 `"riscv32"`                         |
| `MR_USE_COMPONENT_XVM_RISCV32_C`           | bool | n      | 启用 RV32C 压缩指令扩展（16/32 位混合取指）                                  |
| `MR_USE_COMPONENT_XVM_RISCV32_LOOP_ACCEL`  | bool | y      | 启用 RISCV32 紧循环预解码加速（模板识别、通用热循环预解码与静态叶函数内联）  |
| `MR_CFG_XVM_RISCV32_LOOP_CACHE_SIZE`       | int  | 32     | 单个预解码循环块最大指令数（含闭合回边与内联叶函数），范围 5~64              |
| `MR_CFG_XVM_RISCV32_LOOP_MISS_SIZE`        | int  | 4      | 二级负缓存条目数（记录不可加速回边 PC），范围 1~16                           |
| `MR_USE_COMPONENT_XVM_RISCV32_LOOP_SHARED` | bool | y      | 使用全局共享循环池（全相联 Clock + 变长环形 Arena），关闭时改用每实例私有槽  |
| `MR_CFG_XVM_RISCV32_LOOP_POOL_SIZE`        | int  | 32     | 共享池循环头槽位数（全相联，配套链式哈希索引），范围 4~64                    |
| `MR_CFG_XVM_RISCV32_LOOP_ARENA_SIZE`       | int  | 256    | 共享池变长微操作环形 Arena 容量（每槽 9 B），范围 64~1024                    |
| `MR_CFG_XVM_RISCV32_LOOP_PRIVATE_SLOTS`    | int  | 1      | 关闭共享池时每实例私有循环槽数（1 省 RAM；2 消除双热循环交替重建），范围 1~2 |

## 快速上手

下面的示例直接读写系统调用事件。可关闭 `MR_USE_COMPONENT_XVM_MARSHAL` 跳过代码生成。保留默认配置时，请先按 [VIDL 编译器](vidlc.md) 的说明生成绑定。

用源码仓库 `isa/riscv32/` 下的模板和工具链生成客户机固件。安装 ISA 包后，可在 `components/xvm/isa/riscv32/README.md` 离线查看构建说明。编辑 `isa/riscv32/Project/User/main.c`，例如发起一次 1 号系统调用：

```c
#include "Core/riscv32.h"
#include "Lib/syscall.h"

int main(void) {
    return syscall1(1, 9); /* 触发 MR_XVM_RETURN_SYSCALL，宿主返回值写回 a0 */
}
```

在 `isa/riscv32/Project` 目录构建并转换固件（默认 RV32IM；启用 `MR_USE_COMPONENT_XVM_RISCV32_C` 时使用 `firmware-c`）：

```bat
cd isa\riscv32\Project
StartBuild.bat firmware
python Tools\bin2c.py Firmware\Project.bin guest_image.h
```

`Project/Firmware/Project.bin` 是模板和 `Compiler/riscv-none-elf-gcc` 生成的镜像；`guest_image.h` 提供 `guest_image[]` 与 `GUEST_IMAGE_SIZE`。模板链接脚本约定 FLASH 从 `0x00000000` 开始、RAM 从 `0x20000000` 开始。

内置 `"riscv32"` 通过 `MR_INIT_LEVEL_MODULE` 级别的 user-initcall 注册，启动后须先执行 `mr_user_init()` 再初始化虚拟机：

```c
#include <mrX/components/xvm/mr_xvm.h>
#include "guest_image.h" /* 由 Firmware/Project.bin 生成 */

#define GUEST_RAM_BASE                  (0x20000000UL)
#define GUEST_RAM_SIZE                  (2048U)

void run_guest(void) {
    mr_xvm_return_t exec_ret;
    mr_xvm_event_t event;
    mr_uint8_t data[GUEST_RAM_SIZE];
    mr_xvm_t xvm;
    mr_err_t ret;

    /* 初始化 XVM */
    ret = mr_xvm_init(&xvm, "riscv32", data, GUEST_RAM_SIZE);
    if (ret != 0) {
        return;
    }

    /* 加载客户机镜像，PC 从复位向量 0 开始执行 */
    ret = mr_xvm_load(&xvm, guest_image, GUEST_IMAGE_SIZE, GUEST_RAM_BASE);
    if (ret != 0) {
        mr_xvm_del(&xvm);
        return;
    }

    /* 运行虚拟机 */
    while (1) {
        exec_ret = mr_xvm_execute(&xvm, &event, 100);
        if (exec_ret != MR_XVM_RETURN_SYSCALL) {
            /* MR_XVM_RETURN_NONE / MR_XVM_RETURN_EXCEPT / MR_XVM_RETURN_EXIT */
            break;
        }

        /* 处理系统调用：event.syscall.nr 取自 A7，param[0..6] 取自 A0~A6 */
        *event.syscall.ret = 42;
        mr_xvm_resume(&xvm);
    }

    /* 删除 XVM */
    mr_xvm_del(&xvm);
}
```

## 核心机制与约束

### 状态机与执行返回

| 状态                    | 进入条件                              | 离开方式                              |
|-------------------------|---------------------------------------|---------------------------------------|
| `MR_XVM_STATUS_INIT`    | `mr_xvm_init` / `mr_xvm_create` 完成  | `mr_xvm_load` 成功                    |
| `MR_XVM_STATUS_RUNNING` | `load` 成功、`resume` 成功            | `execute` 返回非 `NONE`、`pause`      |
| `MR_XVM_STATUS_PAUSED`  | `mr_xvm_pause`、`MR_XVM_RETURN_SYSCALL`      | `mr_xvm_resume`                       |
| `MR_XVM_STATUS_EXCEPT`  | 未被调试 probe 隐藏的 `MR_XVM_RETURN_EXCEPT` | `mr_xvm_resume`（清除异常并恢复运行） |
| `MR_XVM_STATUS_ENDED`   | `execute` 返回 `MR_XVM_RETURN_EXIT`          | 仅可重新 `mr_xvm_load` 复位           |

- **步进预算**：`mr_xvm_execute(xvm, event, step)` 中的 `step` 是本次执行循环预算而非严格退休指令数（外部中断与客户机 trap 入口也会消耗预算）。非 `RUNNING` 状态调用会立即返回 `MR_XVM_RETURN_NONE` 且 `event->none.step = 0`。
- **系统调用**：`ECALL` 触发 `MR_XVM_RETURN_SYSCALL` 并暂停虚拟机。RISCV32 约定 `A7` 为调用号（0 号约定为退出，直接返回 `MR_XVM_RETURN_EXIT`），`A0~A6` 对应 `param[0..6]`；宿主写回 `*event.syscall.ret` 并 `resume` 后，下次 `execute` 开头会将该值写回 `A0`。
- **异常与中断**：RISCV32 对多数取指/执行异常先尝试进入客户机 `mtvec` trap，无有效向量时上报 `MR_XVM_RETURN_EXCEPT`（`BREAK` 直接上报不进 trap）。启用 [调试器](debug.md) probe 后，所有 `MR_XVM_RETURN_EXCEPT` 都会被调试层拦截并改写为 `MR_XVM_RETURN_NONE`。`MR_XVM_EXCEPT_NR_DIV0` 预留给除零陷入的 ISA（RISCV32 除零不触发异常）。

### 内存布局与安全性边界

- **镜像与 RAM 分离**：`image` 仅保存宿主指针而不拷贝，须在运行期保持有效；RISCV32 将 `[0, image_size)` 映射为只读（`mr_xvm_datamem_store()` 返回 `-MR_EPERM`），`data` 缓冲开头的 `sizeof(core_t)` 字节用作 CPU/CSR 影子状态，剩余部分从 `entry` 开始映射为可写 RAM。`mr_xvm_load()` 断言 `entry >= image_size` 以防止区域重叠。
- **跨区访问**：`mr_xvm_datamem_load()` / `store()` / `map()` 遇到跨区边界时会截断到当前映射区末尾，调用方需按返回字节数分段推进。
- **安全定位**：XVM 限制客户机只能访问显式映射区域，但当前实现未声明为面向恶意代码的安全沙箱，不可仅凭此层假定任意不可信输入均具备强隔离边界。

### 异步处理 Syscall

当 XVM 与 RPC 等异步服务运行在不同工作线程或 workqueue 中时，可在收到 `MR_XVM_RETURN_SYSCALL` 后暂停虚拟机，将请求登记到等待上下文，由服务完成后写回响应至客户机 RAM 及 `*event.syscall.ret`，再调用 `mr_xvm_resume()` 继续执行。

- **时序契约**：提交异步请求前须先保存上下文与等待状态，防止完成回调早于等待建立；禁止在 XVM work 内阻塞等待，应在收到通知后重新调度写回与 `mr_xvm_resume()`；`event.syscall` 内的指针在本次调用结束前不可重载镜像或删除 XVM。

### 并发与生命周期约束

- **单执行者锁**：`flags` bit0（`MR_XVM_FLAG_LOCK`）通过 CAS 串行化 `mr_xvm_load()` 与 `mr_xvm_execute()`（并发 `load` 返回 `-MR_EBUSY`，并发 `execute` 返回 `step=0` 的 `MR_XVM_RETURN_NONE`）。该锁 **不保护** `reg_*`、`datamem_*`、`interrupt` 或调试接口，调用这些接口时应确保目标已暂停或由外部串行化。
- **对象保活**：`execute`/`load` 内部不自动调用 `mr_xvm_get()`；跨上下文使用时若可能并发调用 `mr_xvm_del()`，须先 `get` 再操作，用完 `put`。

## API 速查

| 分组        | API                                                                   | 说明                                                               |
|-------------|-----------------------------------------------------------------------|--------------------------------------------------------------------|
| 生命周期    | `mr_xvm_init(xvm, isa_name, data, data_size)`                         | 初始化静态虚拟机并绑定 ISA（找不到 ISA 返回 `-MR_ENOENT`）         |
| 生命周期    | `mr_xvm_create(isa_name, data_size)`                                  | 在堆上一次性分配对象与 RAM                                         |
| 生命周期    | `mr_xvm_del(xvm)`                                                     | 置 `DYING` 标记并归还初始引用                                      |
| 生命周期    | `mr_xvm_get(xvm)` / `mr_xvm_put(xvm)`                                 | 增加 / 释放对象引用计数                                            |
| 执行控制    | `mr_xvm_load(xvm, image, image_size, entry)`                          | 清零 RAM、复位 ISA、清空断点并置 `RUNNING`                         |
| 执行控制    | `mr_xvm_execute(xvm, event, step)`                                    | 执行最多 `step` 预算，返回停机类型并填充 `event`                   |
| 执行控制    | `mr_xvm_syscall(xvm, &event.syscall)`                                 | 仅启用 `MR_USE_COMPONENT_XVM_MARSHAL` 时提供；未设置回调时返回 `-MR_ENOSYS` |
| 执行控制    | `mr_xvm_pause(xvm)` / `mr_xvm_resume(xvm)`                            | `RUNNING` → `PAUSED` / `PAUSED` 或 `EXCEPT` → `RUNNING`            |
| 执行控制    | `mr_xvm_status(xvm)`                                                  | 原子读取当前虚拟机状态                                             |
| 执行控制    | `mr_xvm_interrupt(xvm, irq, active)`                                  | 断言或撤销外部中断（RISCV32 支持 `irq` 0~31）                      |
| 寄存器/内存 | `mr_xvm_reg_load(xvm, nr, val)` / `mr_xvm_reg_store`                  | 读写寄存器（RISCV32：0~31 为 `x0~x31`，32 为 `PC`）                |
| 寄存器/内存 | `mr_xvm_datamem_load` / `mr_xvm_datamem_store` / `mr_xvm_datamem_map` | 按客户机地址读写或直接映射宿主指针                                 |
| MMIO        | `mr_xvm_mmio_register` / `mr_xvm_mmio_unregister`                     | 注册/注销客户机 MMIO 区域（绑定 `mr_xvm_mmio_ops_t`）              |
| MMIO        | `mr_xvm_mmio_load` / `mr_xvm_mmio_store`                              | 按客户机 MMIO 地址读写外设寄存器（需 `MR_USE_COMPONENT_XVM_MMIO`） |
| ISA 管理    | `mr_xvm_isa_init(isa, name, ops, target)` / `mr_xvm_isa_del(isa)` | 初始化或删除静态 ISA 描述对象（静态构造可用 `MR_XVM_ISA_INIT`）    |
| ISA 管理    | `mr_xvm_isa_register(isa)` / `mr_xvm_isa_unregister(isa)`             | 注册或注销 ISA 后端                                                |
| ISA 管理    | `mr_xvm_isa_find(name)` / `mr_xvm_isa_target(isa)`                    | 按名称查找 ISA（返回带引用的对象）或读取目标描述                   |
| ISA 管理    | `mr_xvm_isa_get(isa)` / `mr_xvm_isa_put(isa)`                         | 增减 ISA 对象引用计数                                              |
| 宏          | `MR_XVM_DATAMEM(xvm)` / `MR_XVM_BIN(xvm)`                             | 获取数据内存或镜像描述符指针                                       |

## 测试

`tests/xvm.c` 包含 `xvm` 套件（核心生命周期、RV32IM/RV32C 指令、CSR/trap、中断、MMIO、循环缓存与 GDB 桩）。在本仓库根目录可运行本地 CI 检查：

```sh
python ci/run.py --list
python ci/run.py --mrx ../mrX --job win64
python ci/run.py --mrx ../mrX --job win64-no-marshal
```

## 内部实现

- **三层架构**：核心调度层（`src/xvm.c`）负责状态机、CAS 执行锁与事件封装；ISA 注册表（`src/isa/isa.c`）用自旋锁 `__xvm_isa_lock` 维护已注册 ISA；RISCV32 后端（`isa/riscv32/src/riscv32.c`，由 `xvm-isa-riscv32` 包安装）实现取指/译码/执行主循环、CSR、trap 与 MMIO（`0x40000000` 起）。
- **RISCV32 循环加速（`MR_USE_COMPONENT_XVM_RISCV32_LOOP_ACCEL`）**：
    - **识别与预解码**：在向后条件分支（`Bxx`）和向后无条件跳转（`JAL x0`）处触发，单遍解码热循环体为 8 B 微操作序列（支持 `DELAY`/`FILL`/`SUM`/`COPY` 零 Arena 模板、单个静态叶函数内联、死 `AUIPC`/`ret` 消去、`LUI+ADDI` 折叠、块内前向跳转与循环外早退）。遇到内层回边或 `JALR` 之前存在可能跳过目标赋值的分支时，回到普通解释器。查缓存前按循环体字节数估算整轮所需的最少步数，预算不足时直接解释执行。循环描述符占 28 B，保留完整循环起始地址，用回跳指令长度计算退出 PC。异常或 MMIO 访问时按原始 PC 映射表恢复执行位置和已完成的指令数。客户机中断使能时，`FILL`、`SUM`、`COPY` 每批最多处理 128 字节，再检查中断。
    - **缓存模式选型**：
        - **关闭加速（`LOOP_ACCEL=n`）**：最小 Flash 与 RAM 占用，适合极小资源场景；
        - **私有单槽 / 双槽（`LOOP_SHARED=n`）**：无锁访问、每实例隔离；单槽（默认）适合单热点或小 RAM 场景，双槽（`PRIVATE_SLOTS=2`）适合数据包解析等双热循环交替场景；
        - **共享池（`LOOP_SHARED=y`，默认）**：多实例共用全相联 Clock 头表 + 变长环形微操作 Arena（以 `image` 指针、长度与 FNV-1a 镜像指纹区分只读镜像，同地址重载自动刷新），每实例在全局中断锁内复制最近一个模板或不超过 4 条微操作的循环（最多 64 B），本地命中时无需加锁。仅长循环在执行期间持有共享引用，解码和执行均在锁外进行。实例级 4 组 × 2 路负过滤表可减少重复查池。预算充足时，连续 8 次未执行任何指令或提前回退的循环会暂停加速 32 次，本地短循环也适用。
- **自定义 ISA 扩展**：实现 `mr_xvm_isa_ops_t`（至少提供 `load`、`execute`、`mem_map`，调试需要 `reg_load`/`reg_store`，`interrupt` 可选），通过 `MR_XVM_ISA_INIT(name, ops, target)` 初始化。启用 `MR_USE_COMPONENT_XVM_MARSHAL` 时，可在注册前调用 `mr_xvm_isa_marshal_set(isa, marshal)` 设置回调。最后调用 `mr_xvm_isa_register()` 注册。若需接入调试器与 GDB，须提供含 `"pc"` 寄存器的 `target` 描述并在取指前调用 `mr_xvm_debug_break_hit()`。
