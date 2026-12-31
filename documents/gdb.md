# GDB 远程调试（RSP）

GDB 协议桩把远程串行协议（RSP）数据包转换为 XVM 断点、寄存器和内存操作。宿主负责打开串口或 TCP 连接、转交字节和调度虚拟机。每个会话连接一个实例，向 GDB 呈现一个线程。

| 项目 | 说明 |
|---|---|
| 功能宏 | `MR_USE_COMPONENT_XVM_GDB` |
| 头文件 | `<mrX/components/xvm/mr_xvm_gdb.h>` |
| 依赖 | [调试探针](debug.md)、ISA 目标描述和宿主字节收发通道 |
| 测试 | `tests/xvm.c` 中的 `gdb_*` 用例 |

## 配置

| 配置项 | 类型 | 默认值 | 说明 |
|---|---|---|---|
| `MR_USE_COMPONENT_XVM_DEBUG` | bool | n | 启用探针与断点表 |
| `MR_USE_COMPONENT_XVM_GDB` | bool | n | 启用 RSP 协议桩，依赖 DEBUG |
| `MR_CFG_XVM_GDB_PACKET_SIZE` | int | 512 | 接收载荷缓冲，272～8192 字节 |
| `MR_CFG_XVM_GDB_REPLY_SIZE` | int | 512 | 发送缓冲，含 RSP 帧，272～8192 字节 |

## 快速上手

### 接入宿主

先加载客户机镜像，再调用 `debug_connect`。`ops` 和 `priv` 由应用提供，并保持到会话销毁。下面的例子使用一个静态会话；`ops->send` 是必需回调，`flush` 和 `closed` 可选。

```c
#include <mrX/components/xvm/mr_xvm_gdb.h>

static mr_xvm_gdb_t session;

mr_err_t debug_connect(mr_xvm_t *vm, const mr_xvm_gdb_ops_t *ops, void *priv) {
    mr_err_t ret;

    /* Init the session */
    ret = mr_xvm_gdb_init(&session, ops, priv);
    if (ret != 0) {
        return ret;
    }

    /* Attach the probe */
    ret = mr_xvm_gdb_attach(&session, vm);
    if (ret != 0) {
        mr_xvm_gdb_del(&session);
    }
    return ret;
}

mr_ssize_t debug_receive(const void *buf, mr_size_t size) {
    return mr_xvm_gdb_recv(&session, buf, size);
}

mr_err_t debug_writable(void) {
    if (mr_xvm_gdb_want_send(&session)) {
        return mr_xvm_gdb_flush(&session);
    }
    return 0;
}

void debug_disconnect(void) {
    mr_xvm_gdb_del(&session);
}
```

在同一调度上下文中依次处理以下工作：

1. 收到字节时调用 `debug_receive`，按返回值推进输入位置。接收函数接受分片；会话关闭后返回 0，停止投递。
2. 传输可写时调用 `debug_writable`，检查错误和剩余待发数据。发送阻塞时先排空应答，再继续处理后续命令。
3. `mr_xvm_gdb_state(&session) == MR_XVM_GDB_RUNNING` 时，用有限预算调用 `mr_xvm_execute()`。继续和单步命令只设置门控，实际执行仍由宿主驱动。
4. 断点和单步通过探针发出停止包。`SYSCALL` 由宿主照常分发并恢复，`EXIT` 由宿主结束调度；结束后处理 `?` 会返回 `W00`。断开后销毁会话，宿主保留自己的 XVM 引用。

只在可信的调试通道开放寄存器和内存写入能力。协议桩本身不创建监听端口，也不负责客户端认证。

### 连接 GDB

在 `isa/riscv32/Project` 中运行 `StartBuild.bat debug`。把本次生成的 `Firmware/Project.bin` 转换并加载到宿主，GDB 则打开同一次构建的 `Build-debug/Project.elf`。下面假设应用已在本机 `3333` 端口转发 RSP 字节：

```bat
..\Compiler\riscv-none-elf-gcc\bin\riscv-none-elf-gdb.exe Build-debug\Project.elf
```

```text
(gdb) target remote 127.0.0.1:3333
(gdb) break main
(gdb) continue
(gdb) info registers pc a0 a7
(gdb) stepi
(gdb) detach
```

连接时目标应停在当前 PC。`continue` 后宿主执行循环推进到 `main`，`stepi` 放行一步。串口传输时将 `target remote` 的地址换成实际设备。若连接成功但 `continue` 一直等待，先检查宿主有没有继续调用 `mr_xvm_execute()`。

## 传输与会话

| `mr_xvm_gdb_ops_t` 成员 | 要求 | 约定 |
|---|---|---|
| `send(priv, buf, len)` | 必需 | 返回本次接收的字节数，范围为 `0..len`。正数短写时继续发送；返回 0 时保留余量；负数转换为 `-MR_EIO` |
| `flush(priv)` | 可选 | 协议桩交付完待发送字节后调用，返回传输层状态 |
| `closed(priv)` | 可选 | 收到 `D` 或 `k` 并关闭会话时通知宿主 |

命令应答可能在 `mr_xvm_gdb_recv()` 内发送，停机通知在 `mr_xvm_execute()` 的探针回调内发送。回调要及时返回，避免重入或阻塞。即使 `mr_xvm_gdb_flush()` 返回 0，仍应通过 `mr_xvm_gdb_want_send()` 判断是否还有余量。

Ctrl-C 在宿主处理到 `0x03` 时设置 `HOLD`，不能抢占正执行的批次。响应慢时可缩小单批步数。

## API 速查

| 接口 | 行为 |
|---|---|
| `mr_xvm_gdb_init` / `mr_xvm_gdb_create` | 使用调用者存储或动态创建，初始为 `MR_XVM_GDB_DETACHED` |
| `mr_xvm_gdb_attach` | 取得 XVM 引用并占用唯一探针，进入 `MR_XVM_GDB_ATTACHED` 和 `HOLD`；不会主动发送停止包 |
| `mr_xvm_gdb_state` | 放行后为 `MR_XVM_GDB_RUNNING`；探针停机或 Ctrl-C 后回到 `ATTACHED` |
| `mr_xvm_gdb_recv` | 解析输入并同步尝试发送应答，返回已消费字节数 |
| `mr_xvm_gdb_want_send` / `mr_xvm_gdb_flush` | 检查并续传未发送的应答，显式 `flush` 可报告传输错误 |
| `mr_xvm_gdb_detach` | 移除探针、清空断点、释放附加引用，保留虚拟机 |
| `mr_xvm_gdb_get` / `mr_xvm_gdb_put` / `mr_xvm_gdb_del` | 管理会话引用；删除时解除附加 |

## RSP 命令速查

| 命令 | 支持范围 |
|---|---|
| `?` | 正常查询 `S05`，已结束 `W00` |
| `g` / `G`、`p` / `P` | 全部或单个寄存器，按目标描述排列，小端十六进制 |
| `m` / `M` | 读写映射内存。写只读区、长度或地址非法可返回 `E01` |
| `Z0` / `Z1`、`z0` / `z1` | 共用地址断点表，不改写镜像；协议层重复删除视为成功 |
| `c` / `s`、`vCont;c` / `vCont;s` | 自动跳过当前 PC 的一次地址断点检查；目标描述需有名为 `pc` 的寄存器 |
| `qSupported`、`qXfer:features:read:target.xml` | 协商缓冲上限，按片读取目标描述；`PacketSize` 受发送和接收缓冲共同限制 |
| `QStartNoAckMode` | 切换为无 ACK 模式 |
| `qC`、`qfThreadInfo`、`qsThreadInfo`、`H`、`T1` | 单线程，线程 ID 为 1 |
| Ctrl-C | 已附加时报告 `S02` |
| `D` / `k` | 分别应答 `OK` / 静默，解除附加并置 `MR_XVM_GDB_CLOSED`，通知 `closed` |

停止信号使用十六进制：单步或 `BREAK` 对应 `S05`，`ILLEGAL` 对应 `S04`，`DIV0` 对应 `S08`，`ACCESS` / `ALIGN` 对应 `S0b`，其他异常对应 `S06`。宿主收到 `-MR_EBUSY` 时先检查实例上是否已有自己的探针或另一个会话。

返回[文档目录](README.md) · [调试探针](debug.md) · [运行手册](xvm.md)。
