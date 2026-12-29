/**
 * @copyright (c) 2024-2026, MacRsh
 *
 * @license SPDX-License-Identifier: Apache-2.0
 *
 * @date 2024-09-06        MacRsh        First version
 */

#ifndef __CORE_RISCV32_H__
#define __CORE_RISCV32_H__

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif /* __cplusplus */

/**
 * @addtogroup CORE_RISCV32
 * @{
 */

/* IO qualifier definition */
#ifndef __I
#define __I                             volatile const
#endif /* !defined(__I) */
#ifndef __O
#define __O                             volatile
#endif /* !defined(__O) */
#ifndef __IO
#define __IO                            volatile
#endif /* !defined(__IO) */

/**
 * @brief This function enables global machine interrupts (mstatus.MIE).
 */
static inline void __enable_irq(void) {
    asm volatile(".option push\n"
                 ".option arch, +zicsr\n"
                 "csrsi mstatus, 0x8\n"
                 ".option pop"
                 :
                 :
                 : "memory");
}

/**
 * @brief This function disables global machine interrupts (mstatus.MIE).
 */
static inline void __disable_irq(void) {
    asm volatile(".option push\n"
                 ".option arch, +zicsr\n"
                 "csrci mstatus, 0x8\n"
                 ".option pop"
                 :
                 :
                 : "memory");
}

/**
 * @brief This function executes a no-operation instruction.
 */
static inline void __nop(void) {
    asm volatile("nop");
}

/**
 * @brief This function places the core into wait-for-interrupt state.
 */
static inline void __wfi(void) {
    asm volatile("wfi" ::: "memory");
}

/**
 * @brief This function triggers a breakpoint exception (ebreak).
 */
static inline void __ebreak(void) {
    asm volatile("ebreak" ::: "memory");
}

/**
 * @brief This function reads the mstatus CSR.
 *
 * @return The mstatus register value.
 */
static inline uint32_t csr_read_mstatus(void) {
    uint32_t val;

    asm volatile(".option push\n"
                 ".option arch, +zicsr\n"
                 "csrr %0, mstatus\n"
                 ".option pop"
                 : "=r"(val));
    return val;
}

/**
 * @brief This function writes the mstatus CSR.
 *
 * @param val The value to write to mstatus.
 */
static inline void csr_write_mstatus(uint32_t val) {
    asm volatile(".option push\n"
                 ".option arch, +zicsr\n"
                 "csrw mstatus, %0\n"
                 ".option pop"
                 :
                 : "r"(val)
                 : "memory");
}

/**
 * @brief This function reads the mie CSR.
 *
 * @return The mie register value.
 */
static inline uint32_t csr_read_mie(void) {
    uint32_t val;

    asm volatile(".option push\n"
                 ".option arch, +zicsr\n"
                 "csrr %0, mie\n"
                 ".option pop"
                 : "=r"(val));
    return val;
}

/**
 * @brief This function writes the mie CSR.
 *
 * @param val The value to write to mie.
 */
static inline void csr_write_mie(uint32_t val) {
    asm volatile(".option push\n"
                 ".option arch, +zicsr\n"
                 "csrw mie, %0\n"
                 ".option pop"
                 :
                 : "r"(val)
                 : "memory");
}

/**
 * @brief This function sets specified machine interrupt enable bits in mie.
 *
 * @param mask The bitmask of interrupt sources to enable.
 */
static inline void csr_set_mie(uint32_t mask) {
    asm volatile(".option push\n"
                 ".option arch, +zicsr\n"
                 "csrs mie, %0\n"
                 ".option pop"
                 :
                 : "r"(mask)
                 : "memory");
}

/**
 * @brief This function clears specified machine interrupt enable bits in mie.
 *
 * @param mask The bitmask of interrupt sources to disable.
 */
static inline void csr_clear_mie(uint32_t mask) {
    asm volatile(".option push\n"
                 ".option arch, +zicsr\n"
                 "csrc mie, %0\n"
                 ".option pop"
                 :
                 : "r"(mask)
                 : "memory");
}

/**
 * @brief This function reads the mip CSR.
 *
 * @return The mip register value.
 */
static inline uint32_t csr_read_mip(void) {
    uint32_t val;

    asm volatile(".option push\n"
                 ".option arch, +zicsr\n"
                 "csrr %0, mip\n"
                 ".option pop"
                 : "=r"(val));
    return val;
}

/**
 * @brief This function reads the mcause CSR.
 *
 * @return The mcause register value.
 */
static inline uint32_t csr_read_mcause(void) {
    uint32_t val;

    asm volatile(".option push\n"
                 ".option arch, +zicsr\n"
                 "csrr %0, mcause\n"
                 ".option pop"
                 : "=r"(val));
    return val;
}

/**
 * @brief This function reads the mepc CSR.
 *
 * @return The mepc register value.
 */
static inline uint32_t csr_read_mepc(void) {
    uint32_t val;

    asm volatile(".option push\n"
                 ".option arch, +zicsr\n"
                 "csrr %0, mepc\n"
                 ".option pop"
                 : "=r"(val));
    return val;
}

/**
 * @brief This function reads the mtval CSR.
 *
 * @return The mtval register value.
 */
static inline uint32_t csr_read_mtval(void) {
    uint32_t val;

    asm volatile(".option push\n"
                 ".option arch, +zicsr\n"
                 "csrr %0, mtval\n"
                 ".option pop"
                 : "=r"(val));
    return val;
}

/**
 * @brief This function reads the 64-bit mcycle counter atomically.
 *
 * @return The 64-bit cycle count.
 */
static inline uint64_t csr_read_mcycle(void) {
    uint32_t hi0, hi1, lo;

    /* Re-read until the high word stabilizes to avoid a 32-bit rollover tear */
    do {
        asm volatile(".option push\n"
                     ".option arch, +zicsr\n"
                     "csrr %0, mcycleh\n"
                     "csrr %1, mcycle\n"
                     "csrr %2, mcycleh\n"
                     ".option pop"
                     : "=r"(hi0), "=r"(lo), "=r"(hi1));
    } while (hi0 != hi1);
    return ((uint64_t)hi0 << 32) | lo;
}

/** @} */

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* __CORE_RISCV32_H__ */
