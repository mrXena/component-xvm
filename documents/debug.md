# 调试探针与地址断点（Debug）

调试探针控制下一批指令能执行多少步，并在停机时同步通知宿主。地址断点通过比较 PC 实现，客户机镜像保持只读。若要用桌面 GDB 调试，直接使用 [GDB 协议桩](gdb.md)，它会自行附加探针。

| 项目 | 说明 |
|---|---|
| 功能宏 | `MR_USE_COMPONENT_XVM_DEBUG` |
| 头文件 | `<mrX/components/xvm/mr_xvm.h>`，启用后包含 `mr_xvm_debug.h` |
| 依赖 | [XVM 核心](xvm.md)，ISA 在取指前调用 `mr_xvm_debug_break_hit()` |
| 测试 | `tests/xvm.c` 中的 `gdb_breakpoint_continue`、`gdb_step_and_interrupt` |

## 配置

| 配置项 | 类型 | 默认值 | 说明 |
|---|---|---|---|
| `MR_USE_COMPONENT_XVM_DEBUG` | bool | n | 启用探针和每实例独立的断点表 |
| `MR_CFG_XVM_BREAKPOINT_NUM` | int | 16 | 每个实例可记录的断点地址数，1～64 |

## 快速上手

以下函数接收刚加载成功、尚未执行的 RV32 实例，独占调试探针和断点表。示例使用模板的复位入口 `0`，第一步是普通指令。在实际应用中，地址应来自对应固件的 ELF 或反汇编。

```c
#include <mrX/components/xvm/mr_xvm.h>

static void debug_stop(void *priv, mr_xvm_return_t reason,
                       mr_xvm_event_t *event) {
    mr_uint32_t *stop = priv;

    /* Save the cause before the event is reused */
    *stop = (reason == MR_XVM_RETURN_EXCEPT) ? event->except.nr : 0U;
}

mr_err_t step_from_reset(mr_xvm_t *vm) {
    mr_uint32_t stop = MR_UINT32_MAX;
    mr_xvm_return_t reason;
    mr_xvm_event_t event;
    mr_err_t ret;

    /* Attach in HOLD */
    ret = mr_xvm_debug_probe_attach(vm, debug_stop, &stop);
    if (ret != 0) {
        return ret;
    }
    ret = mr_xvm_debug_break_insert(vm, 0U);
    if (ret != 0) {
        goto _exit;
    }

    /* Stop before the first instruction */
    mr_xvm_debug_probe_set_gate(vm, MR_XVM_DEBUG_GATE_OPEN);
    reason = mr_xvm_execute(vm, &event, 1U);
    if ((reason != MR_XVM_RETURN_NONE) || (stop != MR_XVM_EXCEPT_NR_BREAK)) {
        ret = -MR_EIO;
        goto _exit;
    }

    /* Execute one step at the same PC */
    mr_xvm_debug_break_skip(vm, 0U);
    mr_xvm_debug_probe_set_gate(vm, MR_XVM_DEBUG_GATE_STEP);
    reason = mr_xvm_execute(vm, &event, 1U);
    if ((reason != MR_XVM_RETURN_NONE) || (stop != 0U)) {
        ret = -MR_EIO;
    }
_exit:
    mr_xvm_debug_probe_detach(vm);
    return ret;
}
```

第一次回调记录 `BREAK`，第二次记录 `0` 表示完成普通单步。两次外层调用都返回 `MR_XVM_RETURN_NONE`。在其他位置单步可能遇到系统调用、退出或异常，调用者应按[执行事件](xvm.md#执行事件)处理。

## 执行门控与虚拟机状态

`mr_xvm_status()` 描述实例能否运行，探针门控决定本批允许的步数。实例可以同时处于 `RUNNING` 和 `HOLD`。此时调用 `mr_xvm_resume()` 会返回 `-MR_EPERM`，应设置探针门控。

| 门控 | 对下一次 `mr_xvm_execute()` 的影响 |
|---|---|
| `MR_XVM_DEBUG_GATE_HOLD` | 预算压到 0，跳过后端执行，返回 `NONE`、`step = 0` |
| `MR_XVM_DEBUG_GATE_STEP` | 预算至多 1；正常完成时也通知探针。进入中断或 trap 可能占用这一步 |
| `MR_XVM_DEBUG_GATE_OPEN` | 使用宿主提供的预算。预算用完不会自动触发停机回调 |

附加时默认 `HOLD`。执行前核心取宿主预算和门控值的较小者，只有门控值恰好为 `STEP` 才将普通完成视为单步停机。未附加探针时，地址断点仍可向宿主报告 `EXCEPT`。

## 回调时序

挂有探针时，任意 `EXCEPT` 或 `STEP` 下的正常完成都会走以下路径：

1. 核心先把门控设为 `HOLD`，再尝试将 `EXCEPT` 改回 `RUNNING`，保留已有的 `PAUSED` 状态。
2. 在执行线程内同步调用 `entry(priv, reason, event)`。回调看到原始原因，可读取寄存器并复制需要的字段。执行锁仍被占用，不要重入 `execute` 或 `load`。
3. 回调结束后，异常事件被改写为 `none.step = 0`，普通单步保留后端步数。两者都向外返回 `NONE`。`SYSCALL` 和 `EXIT` 原样交给宿主。

探针和断点表操作需与执行串行化。`priv` 指向的数据至少保留到探针解除附加，回调需要的事件字段应在返回前复制。

| 停机位置 | 继续执行前 |
|---|---|
| 地址断点 | 用 `mr_xvm_debug_break_skip(vm, pc)` 跳过当前地址的一次比较，再把门控设为 `STEP` 或 `OPEN` |
| `EBREAK` 指令 | 检查客户机停机原因。跳过地址比较仍会执行该指令，需按实际 PC 和指令长度处理 |
| 系统调用 | 由宿主处理并恢复实例；改变探针门控不会替代 `mr_xvm_resume()` |

## API 速查

| API | 行为 |
|---|---|
| `mr_xvm_debug_probe_attach(vm, entry, priv)` | 每实例一个探针，重复附加返回 `-MR_EBUSY` |
| `mr_xvm_debug_probe_set_gate(vm, gate)` | 设置下一批的预算上限 |
| `mr_xvm_debug_probe_detach(vm)` | 打开门控、移除回调、清空断点及跳过标记 |
| `mr_xvm_debug_break_insert(vm, addr)` | 重复插入成功，表满返回 `-MR_ENOMEM` |
| `mr_xvm_debug_break_remove(vm, addr)` | 地址不存在返回 `-MR_ENOENT` |
| `mr_xvm_debug_break_clear(vm)` | 清空表及跳过标记；成功重载时也会调用 |
| `mr_xvm_debug_break_skip(vm, pc)` | 表非空时，下次检查匹配 PC 跳过一次，其他 PC 不消耗它 |
| `mr_xvm_debug_break_hit(vm, pc)` | ISA 在取指前检查，命中时报告 `BREAK` |
| `mr_xvm_debug_target(vm)` | 获取 ISA 目标描述，可能为空 |

`mr_xvm_debug_init`、`mr_xvm_debug_probe_enter` 和 `mr_xvm_debug_probe_leave` 由核心调用。应用通过门控与回调控制执行即可。

返回[文档目录](README.md) · [GDB 远程调试](gdb.md)。
