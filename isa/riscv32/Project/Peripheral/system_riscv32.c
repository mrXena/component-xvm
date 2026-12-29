/**
 * @copyright (c) 2024-2026, MacRsh
 *
 * @license SPDX-License-Identifier: Apache-2.0
 *
 * @date 2024-09-06        MacRsh        First version
 */

#include "Core/riscv32.h"

/* Default virtual core clock frequency definition */
#if !defined(SYSCLK_FREQ_HZ)
#define SYSCLK_FREQ_HZ                  (1000000UL)
#endif /* !defined(SYSCLK_FREQ_HZ) */

/* System core clock frequency */
uint32_t SystemCoreClock = SYSCLK_FREQ_HZ;

void SystemInit(void) {
    /* Disable global and per-source machine interrupts */
    __disable_irq();
    csr_write_mie(0U);

    /* Reset CLINT and PLIC to idle state */
    CLINT->MSIP = 0U;
    CLINT->MTIMECMP_HI = UINT32_MAX;
    CLINT->MTIMECMP_LO = UINT32_MAX;
    PLIC->ENABLE = 0U;
    PLIC->THRESHOLD = 0U;
}

void SystemCoreClockUpdate(void) {
    SystemCoreClock = SYSCLK_FREQ_HZ;
}
