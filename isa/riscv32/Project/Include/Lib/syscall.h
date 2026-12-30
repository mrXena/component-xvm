/**
 * @copyright (c) 2024-2026, MacRsh
 *
 * @license SPDX-License-Identifier: Apache-2.0
 *
 * @date 2024-09-06        MacRsh        First version
 */

#ifndef __LIB_SYSCALL_H__
#define __LIB_SYSCALL_H__

#ifdef __cplusplus
extern "C" {
#endif /* __cplusplus */

/**
 * @addtogroup Syscall
 * @{
 */

/**
 * @brief This function calls a system call with 7 parameters.
 *
 * @param nr The system call number.
 * @param param0 The first system call parameter.
 * @param param1 The second system call parameter.
 * @param param2 The third system call parameter.
 * @param param3 The fourth system call parameter.
 * @param param4 The fifth system call parameter.
 * @param param5 The sixth system call parameter.
 * @param param6 The seventh system call parameter.
 * @return The system call return value.
 */
static inline int syscall(int nr, int param0, int param1, int param2,
                          int param3, int param4, int param5, int param6) {
    register int a0 asm("a0") = param0;
    register int a1 asm("a1") = param1;
    register int a2 asm("a2") = param2;
    register int a3 asm("a3") = param3;
    register int a4 asm("a4") = param4;
    register int a5 asm("a5") = param5;
    register int a6 asm("a6") = param6;
    register int a7 asm("a7") = nr;

    asm volatile("ecall"
                 : "+r"(a0)
                 : "r"(a1), "r"(a2), "r"(a3), "r"(a4), "r"(a5), "r"(a6), "r"(a7)
                 : "memory");
    return a0;
}

/**
 * @brief This function calls a system call with no parameter.
 *
 * @param nr The system call number.
 * @return The system call return value.
 */
static inline int syscall0(int nr) {
    return syscall(nr, 0, 0, 0, 0, 0, 0, 0);
}

/**
 * @brief This function calls a system call with 1 parameter.
 *
 * @param nr The system call number.
 * @param param0 The first system call parameter.
 * @return The system call return value.
 */
static inline int syscall1(int nr, int param0) {
    return syscall(nr, param0, 0, 0, 0, 0, 0, 0);
}

/**
 * @brief This function calls a system call with 2 parameters.
 *
 * @param nr The system call number.
 * @param param0 The first system call parameter.
 * @param param1 The second system call parameter.
 * @return The system call return value.
 */
static inline int syscall2(int nr, int param0, int param1) {
    return syscall(nr, param0, param1, 0, 0, 0, 0, 0);
}

/**
 * @brief This function calls a system call with 3 parameters.
 *
 * @param nr The system call number.
 * @param param0 The first system call parameter.
 * @param param1 The second system call parameter.
 * @param param2 The third system call parameter.
 * @return The system call return value.
 */
static inline int syscall3(int nr, int param0, int param1, int param2) {
    return syscall(nr, param0, param1, param2, 0, 0, 0, 0);
}

/**
 * @brief This function calls a system call with 4 parameters.
 *
 * @param nr The system call number.
 * @param param0 The first system call parameter.
 * @param param1 The second system call parameter.
 * @param param2 The third system call parameter.
 * @param param3 The fourth system call parameter.
 * @return The system call return value.
 */
static inline int syscall4(int nr, int param0, int param1, int param2,
                           int param3) {
    return syscall(nr, param0, param1, param2, param3, 0, 0, 0);
}

/**
 * @brief This function calls a system call with 5 parameters.
 *
 * @param nr The system call number.
 * @param param0 The first system call parameter.
 * @param param1 The second system call parameter.
 * @param param2 The third system call parameter.
 * @param param3 The fourth system call parameter.
 * @param param4 The fifth system call parameter.
 * @return The system call return value.
 */
static inline int syscall5(int nr, int param0, int param1, int param2,
                           int param3, int param4) {
    return syscall(nr, param0, param1, param2, param3, param4, 0, 0);
}

/**
 * @brief This function calls a system call with 6 parameters.
 *
 * @param nr The system call number.
 * @param param0 The first system call parameter.
 * @param param1 The second system call parameter.
 * @param param2 The third system call parameter.
 * @param param3 The fourth system call parameter.
 * @param param4 The fifth system call parameter.
 * @param param5 The sixth system call parameter.
 * @return The system call return value.
 */
static inline int syscall6(int nr, int param0, int param1, int param2,
                           int param3, int param4, int param5) {
    return syscall(nr, param0, param1, param2, param3, param4, param5, 0);
}

/**
 * @brief This function calls a system call with 7 parameters.
 *
 * @param nr The system call number.
 * @param param0 The first system call parameter.
 * @param param1 The second system call parameter.
 * @param param2 The third system call parameter.
 * @param param3 The fourth system call parameter.
 * @param param4 The fifth system call parameter.
 * @param param5 The sixth system call parameter.
 * @param param6 The seventh system call parameter.
 * @return The system call return value.
 */
static inline int syscall7(int nr, int param0, int param1, int param2,
                           int param3, int param4, int param5, int param6) {
    return syscall(nr, param0, param1, param2, param3, param4, param5, param6);
}

/**
 * @brief This function exits the XVM cleanly (syscall 0 -> MR_XVM_RETURN_EXIT).
 *
 * @param code The exit code passed in a0.
 */
static inline void syscall_exit(int code) {
    (void)syscall1(0, code);
}

/** @} */

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* __LIB_SYSCALL_H__ */
