/**
 * @copyright (c) 2024-2026, MacRsh
 *
 * @license SPDX-License-Identifier: Apache-2.0
 *
 * @date 2024-09-06        MacRsh        First version
 */

#ifndef __RISCV32_IT_H__
#define __RISCV32_IT_H__

#include "Core/riscv32.h"

#ifdef __cplusplus
extern "C" {
#endif /* __cplusplus */

/**
 * @brief This function handles synchronous exceptions.
 */
void HardFault_Handler(void);

/**
 * @brief This function handles machine software interrupts.
 */
void MSI_Handler(void);

/**
 * @brief This function handles machine timer interrupts.
 */
void MTI_Handler(void);

/**
 * @brief This function handles machine external interrupts.
 */
void MEI_Handler(void);

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* __RISCV32_IT_H__ */
