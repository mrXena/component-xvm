/**
 * @copyright (c) 2024-2026, MacRsh
 *
 * @license SPDX-License-Identifier: Apache-2.0
 *
 * @date 2024-09-06        MacRsh        First version
 */

#ifndef __SYSTEM_RISCV32_H__
#define __SYSTEM_RISCV32_H__

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif /* __cplusplus */

/**
 * @addtogroup SYSTEM_RISCV32
 * @{
 */

/* System core clock frequency */
extern uint32_t SystemCoreClock;

/**
 * @brief This function initializes the RISC-V32 system and interrupt state.
 */
void SystemInit(void);

/**
 * @brief This function updates the SystemCoreClock variable.
 */
void SystemCoreClockUpdate(void);

/** @} */

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* __SYSTEM_RISCV32_H__ */
