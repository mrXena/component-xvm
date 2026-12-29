/**
 * @copyright (c) 2024-2026, MacRsh
 *
 * @license SPDX-License-Identifier: Apache-2.0
 *
 * @date 2024-09-06        MacRsh        First version
 */

#ifndef __RISCV32_CLINT_H__
#define __RISCV32_CLINT_H__

#include "Core/riscv32.h"

#ifdef __cplusplus
extern "C" {
#endif /* __cplusplus */

/**
 * @addtogroup RISCV32_CLINT
 * @{
 */

/**
 * @brief This function sets or clears the machine software interrupt (MSIP).
 *
 * @param enable True to assert MSIP, false to clear it.
 */
static inline void clint_set_msip(bool enable) {
    CLINT->MSIP = enable ? 1U : 0U;
}

/**
 * @brief This function checks whether the machine software interrupt is
 * pending.
 *
 * @return True if pending, false otherwise.
 */
static inline bool clint_get_msip(void) {
    return (CLINT->MSIP & 1U) != 0U;
}

/**
 * @brief This function reads the 64-bit CLINT mtime counter atomically.
 *
 * @return The 64-bit mtime value.
 */
static inline uint64_t clint_get_mtime(void) {
    uint32_t hi0, hi1, lo;

    /* Re-read until the high word stabilizes to avoid a 32-bit rollover tear */
    do {
        hi0 = CLINT->MTIME_HI;
        lo = CLINT->MTIME_LO;
        hi1 = CLINT->MTIME_HI;
    } while (hi0 != hi1);
    return ((uint64_t)hi0 << 32) | lo;
}

/**
 * @brief This function sets the 64-bit CLINT mtimecmp register without glitch.
 *
 * @param cmp The target 64-bit compare value.
 */
static inline void clint_set_mtimecmp(uint64_t cmp) {
    /* Raise high word first to prevent a spurious compare match glitch */
    CLINT->MTIMECMP_HI = UINT32_MAX;
    CLINT->MTIMECMP_LO = (uint32_t)cmp;
    CLINT->MTIMECMP_HI = (uint32_t)(cmp >> 32);
}

/**
 * @brief This function reads the 64-bit CLINT mtimecmp register.
 *
 * @return The current 64-bit mtimecmp value.
 */
static inline uint64_t clint_get_mtimecmp(void) {
    uint32_t lo, hi;

    lo = CLINT->MTIMECMP_LO;
    hi = CLINT->MTIMECMP_HI;
    return ((uint64_t)hi << 32) | lo;
}

/**
 * @brief This function schedules a timer interrupt after a relative tick delay.
 *
 * @param ticks The number of ticks from the current mtime.
 */
static inline void clint_set_timer_after(uint64_t ticks) {
    clint_set_mtimecmp(clint_get_mtime() + ticks);
}

/** @} */

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* __RISCV32_CLINT_H__ */
