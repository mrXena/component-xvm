# XVM 接入指南

本例在 mrX 宿主（Host）上运行一段 RV32 客户机（Guest）固件。客户机发起一次系统调用，宿主完成加法，客户机以 `42` 退出。宿主可以是 MCU 固件，也可以是 PC 上的 mrX 应用。

| 已有条件 | 从哪里开始 |
|---|---|
| 已有 mrX 工程，准备第一次运行客户机 | [安装组件](#安装组件) → [配置宿主](#配置宿主) → [构建客户机](#构建客户机) → [运行客户机](#运行客户机) |
| 已有 RV32 裸镜像 | 核对 [RAM 基址和指令集](https://github.com/mrXena/component-xvm/blob/main/isa/riscv32/README.md)，按实际协议调整下方的系统调用和退出码检查 |
| 准备用 C 函数调用宿主服务 | [配置宿主](#配置宿主) → [VIDL 加法示例](vidlc.md#快速上手) → [运行客户机](#运行客户机) |

## 安装组件

准备 Python 3.11+、Git 和支持包命令插件的 [mrX](https://github.com/mrXena/mrX)。宿主工程的端口、初始化段和构建方式见 [mrX 使用指南](https://github.com/mrXena/mrX/blob/develop/documents/usage.md)。

### 从本地源码安装

下文使用以下目录。`Project/` 和交叉编译器保留在组件仓库中，安装时只复制宿主所需的源码、工具和文档。

```text
workspace/
├── mrX/                          # 宿主框架，执行 python scripts 的目录
│   ├── components/xvm/           # 安装后的核心与 ISA 源码
│   └── include/mrX/components/xvm/
└── component-xvm/                # 组件源码
    └── isa/riscv32/Project/      # 客户机工程
```

从 `workspace/` 执行，已有的仓库可跳过对应的克隆命令：

```bash
git clone -b develop https://github.com/mrXena/mrX.git mrX
git clone -b main https://github.com/mrXena/component-xvm.git component-xvm
cd mrX
python -m pip install -r scripts/requirements.txt
python scripts package install ../component-xvm
python scripts package install ../component-xvm --path isa/riscv32
```

### 从 Git 安装

已有客户机镜像时，可在 **mrX 根目录**直接安装两个包：

```bash
python scripts package install https://github.com/mrXena/component-xvm.git --ref main
python scripts package install https://github.com/mrXena/component-xvm.git --ref main --path isa/riscv32
```

使用 `packages.toml` 的工程也可以在 `[packages]` 中声明依赖，执行 `python scripts package sync`。固定版本时，将两处 `main` 换成同一个完整提交 SHA。

```toml
[packages]
xvm = { git = "https://github.com/mrXena/component-xvm.git", ref = "main" }
xvm-isa-riscv32 = { git = "https://github.com/mrXena/component-xvm.git", path = "isa/riscv32", ref = "main" }
```

## 配置宿主

在 **mrX 根目录**执行：

```bash
python scripts package status --check
python scripts kconfig
```

在 `XVM: Virtual machine` 中启用 `Use XVM` 和 `Use RISC-V32`，保留默认的 7 个参数槽。根据客户机选择系统调用方式：

| 方式 | `MR_USE_COMPONENT_XVM_MARSHAL` | 编译宿主前的准备 |
|---|---|---|
| 原始系统调用（本页示例） | **关闭** | 直接读写 `event.syscall`，无需生成文件 |
| [VIDL 加法示例](vidlc.md#快速上手) | 开启（默认） | 生成两端代码，编译宿主分发器和手写回调，用 `calc_add(9, 33)` 构建客户机 |
| 暂时没有服务，保留分发入口 | 开启 | 新工程可执行 `python scripts vidlc --empty`；该命令会覆盖已有宿主绑定 |

`mrX::mrx` 收集 `components/` 下的 C 源文件。手工维护构建清单时，加入 `components/xvm/` 下的核心和后端源码；启用 VIDL 时还要加入 `components/xvmgen/` 下的分发器。宿主头文件搜索路径应包含 mrX 的 `include/`。

## 构建客户机

将 `component-xvm/isa/riscv32/Project/User/main.c` 的入口改为：

```c
#include "Lib/syscall.h"

int main(void) {
    return syscall1(1, 9);
}
```

`syscall1` 表示传一个参数。这里调用号为 `1`，参数为 `9`。使用 VIDL 时，改用 [VIDL 客户机入口](vidlc.md#3-在客户机调用)，再执行相同的构建命令。

### 编译与转换

在 Windows 命令提示符中，从 **component-xvm 根目录**执行。预设使用 CMake 3.20+、`mingw32-make` 和仓库配套的 RISC-V GCC。

```bat
cd isa\riscv32\Project
StartBuild.bat firmware
python Tools\bin2c.py Firmware\Project.bin guest_image.h
```

将 `guest_image.h` 放到宿主示例源文件旁。每次修改客户机或重新生成包装函数后，都要重新构建镜像、转换头文件并重新编译宿主。调试用的 ELF 要与 `.bin` 来自同一次构建。

## 运行客户机

宿主启动时调用一次 `mr_user_init()`，完成 ISA 注册后调用 `run_guest()`。两个加法示例共用以下代码，通过 `MR_USE_COMPONENT_XVM_MARSHAL` 选择处理方式。示例独占一个静态工作区，每批最多执行 100 步，最多调度 100 批。

```c
#include <mrX/components/xvm/mr_xvm.h>
#include "guest_image.h"

#define GUEST_RAM_BASE                  (0x20000000UL)

mr_err_t run_guest(void) {
    static mr_uint8_t data[4096];
    mr_xvm_return_t reason;
    mr_xvm_event_t event;
    mr_uint64_t code;
    mr_uint32_t i;
    mr_err_t ret;
    mr_xvm_t vm;

    ret = mr_xvm_init(&vm, "riscv32", data, sizeof(data));
    if (ret != 0) {
        return ret;
    }
    ret = mr_xvm_load(&vm, guest_image, GUEST_IMAGE_SIZE, GUEST_RAM_BASE);
    if (ret != 0) {
        goto _exit;
    }

    for (i = 0; i < 100U; i++) {
        reason = mr_xvm_execute(&vm, &event, 100U);
        if (reason == MR_XVM_RETURN_NONE) {
            continue;
        }
        if (reason == MR_XVM_RETURN_EXIT) {
            ret = mr_xvm_reg_load(&vm, 10, &code);
            if ((ret == 0) && (code != 42U)) {
                ret = -MR_EIO;
            }
            goto _exit;
        }
        if (reason != MR_XVM_RETURN_SYSCALL) {
            ret = -MR_EIO;
            goto _exit;
        }

#if defined(MR_USE_COMPONENT_XVM_MARSHAL)
        ret = mr_xvm_syscall(&vm, &event.syscall, MR_NULL);
        if (ret != 0) {
            goto _exit;
        }
#else
        if (event.syscall.nr != 1U) {
            ret = -MR_ENOSYS;
            goto _exit;
        }
        *event.syscall.ret = *event.syscall.param[0] + 33U;
#endif /* defined(MR_USE_COMPONENT_XVM_MARSHAL) */
        ret = mr_xvm_resume(&vm);
        if (ret != 0) {
            goto _exit;
        }
    }
    ret = -MR_ETIMEDOUT;
_exit:
    mr_xvm_del(&vm);
    return ret;
}
```

**预期结果**：`run_guest()` 返回 `0`。客户机 `main()` 返回后，启动代码保留 `a0` 中的 `42`，设置 `a7 = 0` 并执行 `ECALL`。宿主收到 `EXIT` 后从寄存器 10 读出退出码。

本例在分发失败时结束实例，在成功时立即恢复。应用也可以[等待设备反馈](xvm.md#等待设备反馈)后再恢复。批次上限用于避免示例一直运行；实际超时应由宿主时钟判断。

## 常见问题

| 现象 | 检查项 |
|---|---|
| `mr_xvm_init()` 返回 `-MR_ENOENT` | 确认已启用 RV32、链接器保留初始化段，且已调用 `mr_user_init()` |
| 缺少 `mr_xvmgen.h` 或 `mr_xvm_riscv32_marshal` | 原始示例关闭 Marshal；VIDL 示例检查宿主头文件和分发器是否已生成并加入构建 |
| `mr_xvm_syscall()` 返回 `-MR_ENOSYS` | 原始示例和 VIDL 默认都使用调用号 `1`，参数含义不同。核对客户机镜像和宿主配置，混用时分配不同的调用号 |
| 多次返回 `NONE` 且步数为 0 | 检查[实例状态](xvm.md#执行事件)和[探针门控](debug.md#执行门控与虚拟机状态) |
| 进入异常或超时 | 读取寄存器 32（PC），核对镜像、[可写 RAM](xvm.md#创建与加载)、链接脚本和 RV32C 开关 |

## 卸载

先卸载后端，再移除核心。使用清单的工程还要同步修改 `packages.toml`。

```bash
python scripts package uninstall xvm-isa-riscv32
python scripts package uninstall xvm
python scripts kconfig
```

卸载不会清理 `vidlc` 生成的绑定和手写回调。检查两端构建清单，移除不再使用的源文件。包更新和版本管理见 [mrX 源码包管理](https://github.com/mrXena/mrX/blob/develop/documents/scripts/package/package.md)。

[文档目录](README.md) · [XVM 运行手册](xvm.md) · [VIDL 编译器](vidlc.md)
