# xvm-isa-riscv32

[mrX XVM](https://github.com/mrXena/component-xvm) 的 RISC-V 32 位解释器。宿主安装 `xvm-isa-riscv32` 后可以按名称 `"riscv32"` 创建虚拟机；客户机使用独立的 `Project/` 工程生成裸机固件。

## 功能概览

| 项目 | 说明 |
|:---|:---|
| 包名 / 目录 | `xvm-isa-riscv32` / `isa/riscv32` |
| 宿主接口 | `<mrX/components/xvm/mr_xvm.h>`，使用 `mr_xvm_init` 或 `mr_xvm_create` |
| 指令集 | RV32IM，可选 RV32C，机器模式 CSR、trap 和 `MRET` |
| 客户机环境 | 小端序，`ilp32`，复位 PC 为 `0`，通过 `ECALL` 调用宿主 |
| 外设 | 内置 PLIC、CLINT，可扩展 MMIO 区域 |

## 安装与配置

在 **`mrX/` 根目录**执行。已安装核心包时跳过第一条安装命令，两个包应固定在相同版本。

```bash
python scripts package install https://github.com/mrXena/component-xvm.git --ref main
python scripts package install https://github.com/mrXena/component-xvm.git --ref main --path isa/riscv32
python scripts package status --check
python scripts kconfig
```

启用 `MR_USE_COMPONENT_XVM` 和 `MR_USE_COMPONENT_XVM_RISCV32`。`MR_USE_COMPONENT_XVM_MARSHAL` 默认关闭（适合直接处理原始寄存器事件）；使用 VIDL 生成宿主绑定时再显式开启并参考 [VIDL 手册](../../documents/vidlc.md)。

安装清单只复制 `include/`、`src/`、本页和许可证。以下构建命令均在[组件源码仓库](https://github.com/mrXena/component-xvm/tree/main/isa/riscv32)中执行。使用现成镜像可直接阅读内存布局。

## 快速上手

### 1. 准备工程

```text
isa/riscv32/
├── Compiler/riscv-none-elf-gcc/  # Windows 交叉工具链
├── Project/
│   ├── Include/                  # Core、Peripheral、Lib/syscall.h、User
│   ├── Ld/linker.ld              # FLASH、RAM、堆与栈
│   ├── Startup/startup.s         # 复位入口、中断向量与退出调用
│   ├── Peripheral/               # SystemInit
│   ├── User/                     # main.c、riscv32_it.c、可选 Call/*.c
│   ├── Tools/bin2c.py            # 将裸二进制转换成宿主头文件
│   └── StartBuild.bat            # CMake 预设入口
├── include/                      # 宿主解释器头文件和 Kconfig
└── src/                          # 宿主解释器实现
```

模板 `User/main.c` 默认直接返回 `0`。先按原样构建可以验证启动和退出；要验证宿主应答，换用[接入指南中的客户机](../../documents/usage.md#构建客户机)。`main` 返回后，启动代码保留 `a0` 并发起 0 号系统调用。

### 2. 编译与转换

Windows 命令提示符需要能找到 CMake 3.20+、`mingw32-make` 和 Python。在 `isa\riscv32\Project` 中执行：

```bat
StartBuild.bat firmware
python Tools\bin2c.py Firmware\Project.bin guest_image.h
```

| 预设 | 目标 | 对应 ELF | 宿主要求 |
|---|---|---|---|
| `firmware`（默认） | RV32IM Release | `Build/Project.elf` | RV32 后端 |
| `firmware-c` | RV32IMC Release | `Build-rvc/Project.elf` | 同时启用 `MR_USE_COMPONENT_XVM_RISCV32_C` |
| `debug` | RV32IM Debug | `Build-debug/Project.elf` | 使用 GDB 时开启 DEBUG 和 GDB |

也可直接执行 `cmake --preset firmware`、`cmake --build --preset firmware`。工具链根目录依次取 CMake 缓存变量 `RISCV_TOOLCHAIN_DIR`、同名环境变量、`../Compiler/riscv-none-elf-gcc`。根目录下需要 `bin/riscv-none-elf-gcc`、`objcopy` 和 `size` 对应的同前缀工具。

三个预设共用 `Firmware/Project.bin`。切换预设后确认目标已重新链接，并重新生成 `guest_image.h`。`StartBuild.bat clean` 会删除三个构建目录和 `Firmware/`，先保存需要保留的 ELF 与镜像。工程目标名取自目录名，复制并重命名 `Project` 后，输出文件也会更名。

### 3. 加载与核对

宿主包含 `guest_image.h`，在 `mr_user_init()` 后创建 `"riscv32"` 实例。`mr_xvm_load(&vm, guest_image, GUEST_IMAGE_SIZE, 0x20000000UL)` 的最后一个参数是 RAM 基址，初始 PC 为 `0`。使用 GDB 时单独将**同一次构建**的 ELF 交给调试器解析符号。

[宿主执行循环](../../documents/usage.md#运行客户机)默认检查退出码 `42`。运行未改动的模板时，将检查值改为 `0`。

## 内存与外设映射

| 区域 | 客户机地址 | 模板约定 |
|---|---|---|
| FLASH | `0x00000000` | 链接容量 4 KiB；实际只读映射长度为镜像字节数 |
| RAM | `0x20000000` | 链接容量 1 KiB，含 `.data`、`.bss`、默认 256 字节堆和至少 256 字节栈 |
| PLIC | `0x40000000`～`0x403fffff` | 外部中断控制器，IRQ 1～31，0 保留 |
| CLINT | `0x41000000`～`0x4100ffff` | 软件中断、计时和比较寄存器 |
| 用户外设 | `[0x40000000, 0x50000000)` 内避开上面两段 | 例如 `0x42000000`，启用 `MR_USE_COMPONENT_XVM_MMIO` 后注册 |

宿主工作区由对齐填充、`core_t`、可写 RAM 依次组成。可写空间不足时，启动代码甚至可能在进入 `main` 前就因栈访问失败而停住。用[工作区检查示例](../../documents/xvm.md#创建与加载)确认 RAM 足够。整个可写映射须在 32 位地址范围内，且不能与 MMIO 窗口相交。

## 中断与系统调用

### 外部中断

宿主通过 `mr_xvm_interrupt(vm, irq, MR_TRUE)` 拉高外部中断，`irq == 0` 或 `irq >= 32` 返回 `-MR_EINVAL`。客户机需设置 PLIC 优先级、阈值、使能和机器模式中断位，并按协议领取、完成中断。

实例暂停时可以拉高中断，客户机要等宿主恢复并再次执行后才能响应。传入 `MR_FALSE` 会同时清除电平和待处理标记。若在客户机领取前就撤销中断，客户机可能收不到这次通知。

模板设置向量模式 `mtvec`。`User/riscv32_it.c` 提供 `HardFault_Handler`、`MSI_Handler`、`MTI_Handler`、`MEI_Handler`。默认 `HardFault_Handler` 执行 `EBREAK`，宿主看到 `BREAK` 时应检查是否进入了此处理函数。RV32M 整数除零遵循指令集语义，不产生 XVM 除零事件。

### ECALL 参数约定

`Lib/syscall.h` 提供 `syscall0`～`syscall7`，后缀表示参数个数。使用原始调用时，宿主的 `MR_CFG_XVM_SYSCALL_PARAM_NUM` 应覆盖实际使用的参数个数。

| 用途 | `a7` | `a0`～`a6` |
|---|---|---|
| `syscall_exit(code)` 或 `main()` 返回 | `0` | `a0` 保存退出码，宿主收到 `EXIT` |
| 原始系统调用 | 非零调用号 | 依次传入参数，恢复后从 `a0` 取返回值 |
| [VIDL](../../documents/vidlc.md#abi-与多目标) | 网关号，默认 `1` | `a0` 为分发 ID，`a1`、`a2` 分别为参数和结果对象地址 |

## 循环加速与内存预算

后端可识别延时、填充、求和、复制等循环，并缓存一般紧循环的预解码结果。分支结构不支持或本轮预算太小时仍按普通路径解释。调优时先用相同镜像和步数预算比较结果，再测量时间与内存。

| 配置项 | 默认值 | 范围或用途 |
|---|---|---|
| `MR_USE_COMPONENT_XVM_RISCV32` | n | 注册 RV32 后端 |
| `MR_USE_COMPONENT_XVM_RISCV32_C` | n | 接受 16 位和 32 位混合取指 |
| `MR_USE_COMPONENT_XVM_RISCV32_LOOP_ACCEL` | y | 关闭可减少解释器代码和缓存开销 |
| `MR_CFG_XVM_RISCV32_LOOP_CACHE_SIZE` | 32 | 5～64，单块最多指令数，包含闭合回边 |
| `MR_CFG_XVM_RISCV32_LOOP_MISS_SIZE` | 4 | 1～16，近期未能加速的回边记录数 |
| `MR_USE_COMPONENT_XVM_RISCV32_LOOP_SHARED` | y | 多实例共享解码池，关闭时改用实例私有槽 |
| `MR_CFG_XVM_RISCV32_LOOP_POOL_SIZE` | 32 | 4～64，共享池描述符数 |
| `MR_CFG_XVM_RISCV32_LOOP_ARENA_SIZE` | 256 | 64～1024，共享微操作槽数，每槽 8 字节操作与 1 字节 PC 偏移 |
| `MR_CFG_XVM_RISCV32_LOOP_PRIVATE_SLOTS` | 1 | 关闭共享后可设 1 或 2，双槽适合交替执行两个热点循环 |

共享池用镜像身份、指纹和分支 PC 区分代码，短循环可以在实例内命中。保持正在使用的镜像不变。关闭共享后，私有槽占用每个实例的工作区；调整缓存配置后重新核对剩余 RAM。

## 常见问题

| 现象 | 检查项 |
|---|---|
| 安装后找不到 `Project/` | 在组件仓库中构建客户机，安装目录用于编译宿主 |
| `load` 返回 `-MR_ENOMEM` / `-MR_EINVAL` | 前者先检查工作区能否放下对齐后的核心状态；后者检查 RAM 地址溢出和 MMIO 重叠 |
| 开启 `firmware-c` 后出现非法指令 | 同步开启宿主的 RV32C 选项，检查装入的镜像是否来自目标预设 |
| GDB 显示源码行不对应 | 重新生成镜像头、重新编译宿主，并加载对应的 `Project.elf` |

## 文档导航

| 分类 | 文档 | 说明 |
|:---|:---|:---|
| **核心与接口** | [XVM 运行手册](../../documents/xvm.md) · [接入指南](../../documents/usage.md) | 生命周期、内存布局与宿主运行循环 |
| **工具与调试** | [VIDL 编译器](../../documents/vidlc.md) · [GDB 调试](../../documents/gdb.md) | 接口代码生成与远程调试 |
| **验证与 CI** | [CI 验证](https://github.com/mrXena/component-xvm/blob/main/ci/README.md) | 任务矩阵与本地复现 |

## 许可证

本项目基于 [Apache-2.0](LICENSE) 许可证开源。
