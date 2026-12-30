# xvm-isa-riscv32

面向 **mrX XVM RISC-V32** 虚拟机的固件开发工程模板与配套工具链，同时作为 `component-xvm` 中的独立 ISA 组件包（`xvm-isa-riscv32`，仓库路径 `isa/riscv32`）。

`package.toml` 只映射 `include/`、`src/`、`README.md` 与 `LICENSE`，因此安装 ISA 包时不会把 `Compiler/` 工具链和 `Project/` 固件模板复制进 mrX；它们直接保存在组件仓库中，供开发客户机固件时使用。安装前需先安装核心包 `xvm`。

## 目录结构

```text
xvm-isa-riscv32/                  # component-xvm/isa/riscv32/
├── package.toml                  # 独立 ISA 组件包清单
├── include/                      # RISCV32 后端头文件与 Kconfig
├── src/                          # RISCV32 后端实现
├── Compiler/
│   └── riscv-none-elf-gcc/       # xPack GNU RISC-V Embedded GCC 14.3.0
└── Project/
    ├── Include/
    │   ├── Core/                 # 内核 CSR 原语、系统初始化与寄存器映射
    │   ├── Peripheral/           # CLINT / PLIC 零开销内联驱动
    │   ├── Lib/                  # XVM 系统调用封装
    │   └── User/                 # 用户中断处理声明
    ├── Ld/
    │   └── linker.ld             # 链接脚本
    ├── Peripheral/
    │   └── system_riscv32.c      # SystemInit 与 SystemCoreClock
    ├── Startup/
    │   └── startup.s             # 启动代码、向量表与中断上下文包装
    ├── User/
    │   ├── main.c                # 用户入口
    │   └── riscv32_it.c          # 异常与中断处理实现
    ├── CMakeLists.txt
    ├── CMakePresets.json
    ├── StartBuild.bat            # Windows 一键构建脚本
    └── Tools/
        └── bin2c.py              # 将 Firmware/Project.bin 转为 C 头文件
```

## 内存与外设映射

| 区域  | 起始地址     | 大小 / 说明                                                          |
|-------|--------------|----------------------------------------------------------------------|
| FLASH | `0x00000000` | 4 KB（`.init`、`.vector`、`.text`、`.rodata`）                       |
| RAM   | `0x20000000` | 1 KB（`.data`、`.bss`、`_heap_size = 256`、`_stack_min_size = 256`） |
| PLIC  | `0x40000000` | 平台级中断控制器（IRQ 1..31，优先级 0..7）                           |
| CLINT | `0x41000000` | 核内局部中断器（`MSIP`、`MTIME`、`MTIMECMP`）                        |

## 快速构建

在 `Project/` 目录下运行 `StartBuild.bat`：

```bat
:: 默认构建 RV32IM Release 固件（输出至 Project\Firmware\Project.bin）
StartBuild.bat

:: 构建 RV32IMC Release 固件（启用 C 扩展压缩指令）
StartBuild.bat firmware-c

:: 构建 RV32IM Debug 固件（用于 GDB 调试）
StartBuild.bat debug

:: 清理全部构建目录与固件产物
StartBuild.bat clean
```

或直接使用 CMake Preset：

```bat
cmake --preset firmware
cmake --build --preset firmware
```

### 工具链查找顺序

`CMakeLists.txt` 按以下优先级查找 RISC-V 工具链根目录（需包含 `bin/`）：

1. CMake 缓存变量：`-DRISCV_TOOLCHAIN_DIR=<path>`
2. 环境变量：`RISCV_TOOLCHAIN_DIR`
3. 默认路径：`Compiler/riscv-none-elf-gcc`

## 在 XVM 中加载

`StartBuild.bat` 生成的 `Project/Firmware/Project.bin` 可直接作为 XVM 镜像：

- `image` 指向 `Project.bin` 字节内容，RISCV32 将 `[0, image_size)` 映射为只读 FLASH；
- `mr_xvm_load(..., entry)` 的 `entry` 传 `0x20000000`，与 `Project/Ld/linker.ld` 的 RAM 起始地址一致；
- XVM 的 `data` 缓冲在开头 `core_t` 之后提供客户机 RAM，需覆盖模板的 1 KB RAM（例如 `mr_uint8_t data[2048]`）；
- 可用 `Tools/bin2c.py` 把固件转换成宿主工程可包含的 C 头文件：

```bat
cd Project
python Tools\bin2c.py Firmware\Project.bin guest_image.h
```

生成的 `guest_image.h` 提供 `guest_image[]` 与 `GUEST_IMAGE_SIZE`，宿主加载示例见 [组件快速上手](https://github.com/mrXena/component-xvm/blob/main/README.md#快速上手)。安装核心包后也可查看 `components/xvm/README.md`。

## 中断与系统调用

- **向量模式中断**：`startup.s` 配置 `mtvec = _vector_table | 0x1`，自动保存/恢复调用者寄存器后分发至 `HardFault_Handler`、`MSI_Handler`（CLINT 软件中断）、`MTI_Handler`（CLINT 定时器中断）与 `MEI_Handler`（PLIC 外部中断）。
- **系统调用**：`Include/Lib/syscall.h` 提供 `syscall0` ~ `syscall7`（`ecall`）及 `syscall_exit(code)`；`main()` 返回后启动代码也会通过 `syscall 0` 正常退出 XVM。

## 许可证

本项目采用 [Apache-2.0](LICENSE) 许可证开源。
