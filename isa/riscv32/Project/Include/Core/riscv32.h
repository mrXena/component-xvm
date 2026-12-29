/**
 * @copyright (c) 2024-2026, MacRsh
 *
 * @license SPDX-License-Identifier: Apache-2.0
 *
 * @date 2024-09-06        MacRsh        First version
 */

#ifndef __RISCV32_H__
#define __RISCV32_H__

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "Core/core_riscv32.h"
#include "Core/system_riscv32.h"

#ifdef __cplusplus
extern "C" {
#endif /* __cplusplus */

/**
 * @addtogroup RISCV32
 * @{
 */

/* Memory map definition */
#define FLASH_BASE                      (0x00000000UL)
#define SRAM_BASE                       (0x20000000UL)
#define PERIPH_BASE                     (0x40000000UL)
#define PLIC_BASE                       (PERIPH_BASE + 0x00000000UL)
#define CLINT_BASE                      (PERIPH_BASE + 0x01000000UL)

/* Machine IRQ definition */
typedef enum {
    IRQ_MACHINE_SOFTWARE = 3,
    IRQ_MACHINE_TIMER = 7,
    IRQ_MACHINE_EXTERNAL = 11
} irqn_t;

/* CLINT register type */
typedef struct {
    __IO uint32_t MSIP;
    uint32_t _res0[4095];
    __IO uint32_t MTIMECMP_LO;
    __IO uint32_t MTIMECMP_HI;
    uint32_t _res1[8188];
    __I uint32_t MTIME_LO;
    __I uint32_t MTIME_HI;
} clint_t;

/* PLIC register type */
typedef struct {
    __IO uint32_t PRIORITY[32];
    uint32_t _res0[992];
    __I uint32_t PENDING;
    uint32_t _res1[1023];
    __IO uint32_t ENABLE;
    uint32_t _res2[522239];
    __IO uint32_t THRESHOLD;
    __IO uint32_t CLAIM;
} plic_t;

/* Peripheral base pointer definition */
#define PLIC                            ((plic_t *)PLIC_BASE)
#define CLINT                           ((clint_t *)CLINT_BASE)

/* MSTATUS bit mask definition */
#define MSTATUS_MIE                     (1U << 3)
#define MSTATUS_MPIE                    (1U << 7)

/* MIE and MIP bit mask definition */
#define MIE_MSIE                        (1U << 3)
#define MIE_MTIE                        (1U << 7)
#define MIE_MEIE                        (1U << 11)
#define MIP_MSIP                        (1U << 3)
#define MIP_MTIP                        (1U << 7)
#define MIP_MEIP                        (1U << 11)

/* MCAUSE bit mask definition */
#define MCAUSE_INTR                     (1U << 31)
#define MCAUSE_MSI                      (3U)
#define MCAUSE_MTI                      (7U)
#define MCAUSE_MEI                      (11U)

/**
 * @brief This function enables or disables a machine interrupt source in mie.
 *
 * @param irq The machine interrupt number.
 * @param enabled True to enable, false to disable.
 */
static inline void irq_set_enabled(irqn_t irq, bool enabled) {
    uint32_t mask;

    mask = 1U << (uint32_t)irq;
    if (enabled) {
        csr_set_mie(mask);
    } else {
        csr_clear_mie(mask);
    }
}

/** @} */

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* __RISCV32_H__ */
