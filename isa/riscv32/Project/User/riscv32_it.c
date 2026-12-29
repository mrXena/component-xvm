/**
 * @copyright (c) 2024-2026, MacRsh
 *
 * @license SPDX-License-Identifier: Apache-2.0
 *
 * @date 2024-09-06        MacRsh        First version
 */

#include "User/riscv32_it.h"
#include "Peripheral/riscv32_clint.h"
#include "Peripheral/riscv32_plic.h"

void HardFault_Handler(void) {
    /* Notify debugger of synchronous fault */
    __ebreak();
    while (1) {
    }
}

void MSI_Handler(void) {
    /* Clear software interrupt pending bit */
    clint_set_msip(false);
}

void MTI_Handler(void) {
    /* Disable timer compare to clear pending interrupt */
    clint_set_mtimecmp(UINT64_MAX);
}

void MEI_Handler(void) {
    uint32_t irq;

    /* Claim and complete pending external IRQ */
    irq = plic_claim();
    if (irq != 0U) {
        plic_complete(irq);
    }
}
