/**
 * @copyright (c) 2024-2026, MacRsh
 *
 * @license SPDX-License-Identifier: Apache-2.0
 *
 * @date 2024-09-06        MacRsh        First version
 */

#ifndef __RISCV32_PLIC_H__
#define __RISCV32_PLIC_H__

#include "Core/riscv32.h"

#ifdef __cplusplus
extern "C" {
#endif /* __cplusplus */

/**
 * @addtogroup RISCV32_PLIC
 * @{
 */

/* PLIC limit definition (IRQ 0 is reserved) */
#define PLIC_IRQ_NUM                    (32U)
#define PLIC_PRIO_MAX                   (7U)

/**
 * @brief This function sets the priority of an external IRQ.
 *
 * @param irq The external IRQ number (1..31).
 * @param prio The priority level (0..7; must exceed threshold to fire).
 */
static inline void plic_set_priority(uint32_t irq, uint32_t prio) {
    if ((irq != 0U) && (irq < PLIC_IRQ_NUM)) {
        PLIC->PRIORITY[irq] = prio & PLIC_PRIO_MAX;
    }
}

/**
 * @brief This function gets the priority of an external IRQ.
 *
 * @param irq The external IRQ number (1..31).
 * @return The priority level (0..7).
 */
static inline uint32_t plic_get_priority(uint32_t irq) {
    if ((irq == 0U) || (irq >= PLIC_IRQ_NUM)) {
        return 0U;
    }
    return PLIC->PRIORITY[irq] & PLIC_PRIO_MAX;
}

/**
 * @brief This function sets the PLIC priority threshold.
 *
 * @param threshold The priority threshold (0..7).
 */
static inline void plic_set_threshold(uint32_t threshold) {
    PLIC->THRESHOLD = threshold & PLIC_PRIO_MAX;
}

/**
 * @brief This function gets the PLIC priority threshold.
 *
 * @return The current priority threshold (0..7).
 */
static inline uint32_t plic_get_threshold(void) {
    return PLIC->THRESHOLD & PLIC_PRIO_MAX;
}

/**
 * @brief This function enables or disables an external IRQ.
 *
 * @param irq The external IRQ number (1..31).
 * @param enable True to enable, false to disable.
 */
static inline void plic_enable_irq(uint32_t irq, bool enable) {
    if ((irq != 0U) && (irq < PLIC_IRQ_NUM)) {
        if (enable) {
            PLIC->ENABLE |= (1U << irq);
        } else {
            PLIC->ENABLE &= ~(1U << irq);
        }
    }
}

/**
 * @brief This function configures priority and enable state of an external IRQ.
 *
 * @param irq The external IRQ number (1..31).
 * @param prio The priority level (0..7).
 * @param enable True to enable, false to disable.
 */
static inline void plic_config_irq(uint32_t irq, uint32_t prio, bool enable) {
    plic_set_priority(irq, prio);
    plic_enable_irq(irq, enable);
}

/**
 * @brief This function checks whether an external IRQ is pending.
 *
 * @param irq The external IRQ number (1..31).
 * @return True if pending, false otherwise.
 */
static inline bool plic_is_irq_pending(uint32_t irq) {
    if ((irq == 0U) || (irq >= PLIC_IRQ_NUM)) {
        return false;
    }
    return (PLIC->PENDING & (1U << irq)) != 0U;
}

/**
 * @brief This function gets the raw PLIC pending bitmask.
 *
 * @return The pending IRQ bitmask.
 */
static inline uint32_t plic_get_pending_mask(void) {
    return PLIC->PENDING;
}

/**
 * @brief This function claims the highest-priority pending external IRQ.
 *
 * @return The claimed IRQ number (1..31), or 0 if none is pending.
 */
static inline uint32_t plic_claim(void) {
    return PLIC->CLAIM;
}

/**
 * @brief This function signals completion of a claimed external IRQ.
 *
 * @param irq The previously claimed IRQ number (1..31).
 */
static inline void plic_complete(uint32_t irq) {
    if ((irq != 0U) && (irq < PLIC_IRQ_NUM)) {
        PLIC->CLAIM = irq;
    }
}

/** @} */

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* __RISCV32_PLIC_H__ */
