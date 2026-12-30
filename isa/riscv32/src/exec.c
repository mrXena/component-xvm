/**
 * @copyright (c) 2024-2026, MacRsh
 *
 * @license SPDX-License-Identifier: Apache-2.0
 *
 * @date 2024-09-06        MacRsh        First version
 */

#include <mrX/components/xvm/isa/riscv32/exec.h>
#if defined(MR_USE_COMPONENT_XVM_RISCV32)
#include <mrX/components/xvm/isa/riscv32/csr.h>
#include <mrX/components/xvm/isa/riscv32/rvc.h>
#include <mrX/components/xvm/isa/riscv32/trap.h>
#if defined(MR_USE_COMPONENT_XVM_DEBUG)
#include <mrX/components/xvm/mr_xvm_debug.h>
#endif /* defined(MR_USE_COMPONENT_XVM_DEBUG) */
#if defined(MR_USE_COMPONENT_XVM_RISCV32_LOOP_ACCEL)                           \
    && defined(MR_USE_COMPONENT_XVM_RISCV32_LOOP_SHARED)
#include <mrX/kernel/mr_spinlock.h>
#endif /* defined(MR_USE_COMPONENT_XVM_RISCV32_LOOP_ACCEL)                     \
    && defined(MR_USE_COMPONENT_XVM_RISCV32_LOOP_SHARED) */

#if defined(MR_USE_COMPONENT_XVM_RISCV32_LOOP_ACCEL)
/* Minimum bulk copy bytes */
#define LOOP_BULK_MIN_BYTES             (16U)
/* Maximum bulk bytes per interrupt window */
#define LOOP_IRQ_MAX_BYTES              (128U)
#if defined(MR_USE_COMPONENT_XVM_RISCV32_LOOP_SHARED)
/* Low-yield backoff threshold and cooldown */
#define LOOP_LOW_YIELD_LIMIT            (8U)
#define LOOP_LOW_YIELD_COOLDOWN         (32U)
#endif /* defined(MR_USE_COMPONENT_XVM_RISCV32_LOOP_SHARED) */
#if defined(MR_USE_COMPONENT_XVM_RISCV32_C)
#define LOOP_MISS_SET(_pc)                                                     \
    ((((_pc) >> 1) ^ ((_pc) >> 3) ^ ((_pc) >> 6))                              \
     & ((CORE_LOOP_MISS_FILTER_SIZE >> 1) - 1U))
#else
#define LOOP_MISS_SET(_pc)                                                     \
    ((((_pc) >> 2) ^ ((_pc) >> 4) ^ ((_pc) >> 7))                              \
     & ((CORE_LOOP_MISS_FILTER_SIZE >> 1) - 1U))
#endif /* defined(MR_USE_COMPONENT_XVM_RISCV32_C) */

#if defined(MR_USE_COMPONENT_XVM_RISCV32_LOOP_SHARED)
/* Shared loop pool slots */
#define LOOP_POOL_SLOTS                 (MR_CFG_XVM_RISCV32_LOOP_POOL_SIZE)

/* Shared loop pool entry type */
typedef struct loop_pool_entry {
    const mr_uint8_t *image;
    mr_size_t image_size;
    mr_uint32_t image_hash;
    mr_uint16_t pin;
    mr_uint8_t used;
    mr_uint8_t next;
    loop_desc_t desc;
} loop_pool_entry_t;

/* Shared loop miss entry type */
typedef struct loop_miss_entry {
    const mr_uint8_t *image;
    mr_size_t image_size;
    mr_uint32_t image_hash;
    mr_uint32_t branch_pc;
} loop_miss_entry_t;

/* Shared decoded loop pool type */
typedef struct loop_pool {
    loop_uop_t arena_uops[MR_CFG_XVM_RISCV32_LOOP_ARENA_SIZE];
    loop_pool_entry_t entries[LOOP_POOL_SLOTS];
    mr_uint8_t arena_offs[MR_CFG_XVM_RISCV32_LOOP_ARENA_SIZE];
    loop_uop_t stage_uops[MR_CFG_XVM_RISCV32_LOOP_CACHE_SIZE - 1U];
    loop_miss_entry_t misses[MR_CFG_XVM_RISCV32_LOOP_MISS_SIZE];
    mr_uint8_t buckets[LOOP_POOL_SLOTS];
    loop_desc_t stage_desc;
    mr_uint8_t stage_offs[MR_CFG_XVM_RISCV32_LOOP_CACHE_SIZE - 1U];
    mr_uint8_t clock_hand;
    mr_uint8_t miss_idx;
    mr_uint8_t building;
    mr_uint16_t arena_head;
} loop_pool_t;

/* Shared loop pool lock */
static mr_spinlock_t __loop_lock = MR_SPINLOCK_INIT();
/* Shared loop pool */
static loop_pool_t __loop_pool;
#endif /* defined(MR_USE_COMPONENT_XVM_RISCV32_LOOP_SHARED) */

/* OP and M-extension micro-op maps */
static const mr_uint8_t __loop_op_map[8] = {
    UOP_ADD, UOP_SLL, UOP_SLT, UOP_SLTU, UOP_XOR, UOP_SRL, UOP_OR, UOP_AND,
};
static const mr_uint8_t __loop_mul_map[8] = {
    UOP_MUL, UOP_MULH, UOP_MULHSU, UOP_MULHU,
    UOP_DIV, UOP_DIVU, UOP_REM,    UOP_REMU,
};
#endif /* defined(MR_USE_COMPONENT_XVM_RISCV32_LOOP_ACCEL) */

MR_INLINE int instr_exec_op_imm(core_t *core, mr_uint32_t raw) {
    mr_uint32_t funct3, funct7, rd, rs1, imm, res;

    /* Decode I-type fields */
    funct3 = INSTR_FUNCT3(raw);
    rd = INSTR_RD(raw);
    rs1 = CORE_REG_X(core, INSTR_RS1(raw));
    imm = INSTR_I_IMM(raw);

    if (funct3 == 0x0U) {
        /* ADDI */
        res = rs1 + imm;
    } else {
        switch (funct3) {
            /* SLLI */
            case 0x1U: {
                if (INSTR_FUNCT7(raw) != 0x00U) {
                    core->trap_mtval = raw;
                    return -MR_XVM_EXCEPT_NR_ILLEGAL;
                }
                res = rs1 << (imm & 0x1fU);
                break;
            }
            /* SLTI */
            case 0x2U: {
                res = ((mr_int32_t)rs1 < (mr_int32_t)imm) ? 1U : 0U;
                break;
            }
            /* SLTIU */
            case 0x3U: {
                res = (rs1 < imm) ? 1U : 0U;
                break;
            }
            /* XORI */
            case 0x4U: {
                res = rs1 ^ imm;
                break;
            }
            case 0x5U: {
                funct7 = INSTR_FUNCT7(raw);
                /* SRLI / SRAI */
                if (funct7 == 0x00U) {
                    res = rs1 >> (imm & 0x1fU);
                } else if (funct7 == 0x20U) {
                    /* SRAI */
                    res = core_sra32(rs1, imm);
                } else {
                    core->trap_mtval = raw;
                    return -MR_XVM_EXCEPT_NR_ILLEGAL;
                }
                break;
            }
            /* ORI */
            case 0x6U: {
                res = rs1 | imm;
                break;
            }
            /* ANDI */
            case 0x7U: {
                res = rs1 & imm;
                break;
            }
            default: {
                core->trap_mtval = raw;
                return -MR_XVM_EXCEPT_NR_ILLEGAL;
            }
        }
    }
    if (rd != 0U) {
        CORE_REG_X(core, rd) = res;
    }
    return TRAP_TYPE_NONE;
}

MR_INLINE int instr_exec_op(core_t *core, mr_uint32_t raw) {
    mr_uint32_t funct7, funct3, rd, rs1, rs2, res;
    mr_int64_t prod;

    /* Decode R-type fields */
    funct7 = INSTR_FUNCT7(raw);
    funct3 = INSTR_FUNCT3(raw);
    rd = INSTR_RD(raw);
    rs1 = CORE_REG_X(core, INSTR_RS1(raw));
    rs2 = CORE_REG_X(core, INSTR_RS2(raw));

    /* Base ALU or M extension */
    if (funct7 == 0x00U) {
        if (funct3 == 0x0U) {
            /* ADD */
            res = rs1 + rs2;
        } else {
            switch (funct3) {
                /* SLL */
                case 0x1U: {
                    res = rs1 << (rs2 & 0x1fU);
                    break;
                }
                /* SLT */
                case 0x2U: {
                    res = ((mr_int32_t)rs1 < (mr_int32_t)rs2) ? 1U : 0U;
                    break;
                }
                /* SLTU */
                case 0x3U: {
                    res = (rs1 < rs2) ? 1U : 0U;
                    break;
                }
                /* XOR */
                case 0x4U: {
                    res = rs1 ^ rs2;
                    break;
                }
                /* SRL */
                case 0x5U: {
                    res = rs1 >> (rs2 & 0x1fU);
                    break;
                }
                /* OR */
                case 0x6U: {
                    res = rs1 | rs2;
                    break;
                }
                /* AND */
                case 0x7U: {
                    res = rs1 & rs2;
                    break;
                }
                default: {
                    core->trap_mtval = raw;
                    return -MR_XVM_EXCEPT_NR_ILLEGAL;
                }
            }
        }
    } else if (funct7 == 0x20U) {
        /* SUB */
        if (funct3 == 0x0U) {
            res = rs1 - rs2;
        } else if (funct3 == 0x5U) {
            /* SRA */
            res = core_sra32(rs1, rs2);
        } else {
            core->trap_mtval = raw;
            return -MR_XVM_EXCEPT_NR_ILLEGAL;
        }
    } else if (funct7 == 0x01U) {
        /* M extension */
        switch (funct3) {
            /* MUL */
            case 0x0U: {
                res = rs1 * rs2;
                break;
            }
            /* MULH */
            case 0x1U: {
                prod
                    = (mr_int64_t)(mr_int32_t)rs1 * (mr_int64_t)(mr_int32_t)rs2;
                res = (mr_uint32_t)((mr_uint64_t)prod >> 32);
                break;
            }
            /* MULHSU */
            case 0x2U: {
                prod = (mr_int64_t)(mr_int32_t)rs1
                     * (mr_int64_t)(mr_uint64_t)rs2;
                res = (mr_uint32_t)((mr_uint64_t)prod >> 32);
                break;
            }
            /* MULHU */
            case 0x3U: {
                res = (mr_uint32_t)(((mr_uint64_t)rs1 * (mr_uint64_t)rs2)
                                    >> 32);
                break;
            }
            /* DIV */
            case 0x4U: {
                if ((rs1 == 0x80000000U) && ((mr_int32_t)rs2 == (-1))) {
                    res = 0x80000000U;
                } else if (rs2 != 0U) {
                    res = (mr_uint32_t)((mr_int32_t)rs1 / (mr_int32_t)rs2);
                } else {
                    res = 0xffffffffU;
                }
                break;
            }
            /* DIVU */
            case 0x5U: {
                res = (rs2 != 0U) ? (rs1 / rs2) : 0xffffffffU;
                break;
            }
            /* REM */
            case 0x6U: {
                if ((rs1 == 0x80000000U) && ((mr_int32_t)rs2 == (-1))) {
                    res = 0U;
                } else if (rs2 != 0U) {
                    res = (mr_uint32_t)((mr_int32_t)rs1 % (mr_int32_t)rs2);
                } else {
                    res = rs1;
                }
                break;
            }
            /* REMU */
            case 0x7U: {
                res = (rs2 != 0U) ? (rs1 % rs2) : rs1;
                break;
            }
            default: {
                core->trap_mtval = raw;
                return -MR_XVM_EXCEPT_NR_ILLEGAL;
            }
        }
    } else {
        core->trap_mtval = raw;
        return -MR_XVM_EXCEPT_NR_ILLEGAL;
    }
    if (rd != 0U) {
        CORE_REG_X(core, rd) = res;
    }
    return TRAP_TYPE_NONE;
}

MR_INLINE void exec_counter_flush(core_t *core, mr_uint32_t cur_i,
                                  mr_uint32_t *base_i) {
    mr_uint32_t delta;

    /* Flush retired instructions to counters */
    delta = cur_i - *base_i;
    if (delta != 0U) {
        CORE_REG_MCYCLE(core) += delta;
        CORE_REG_MINSTRET(core) += delta;
        *base_i = cur_i;
    }
}

MR_INLINE int instr_exec_load(core_t *core, mr_uint32_t raw, mr_uint32_t cur_pc,
                              mr_uint32_t cur_i, mr_uint32_t *counter_base_i) {
    mr_uint32_t funct3, rd, addr, mem_addr, val;
    int ret;

    /* Decode LOAD fields and address */
    funct3 = INSTR_FUNCT3(raw);
    rd = INSTR_RD(raw);
    addr = CORE_REG_X(core, INSTR_RS1(raw)) + INSTR_I_IMM(raw);
    mem_addr = CORE_ADDR_MEM(core, addr);

    if (funct3 == 0x2U) {
        /* LW */
        if (!CORE_ADDR_IS_ALIGN(addr, 4U)) {
            core->trap_mtval = addr;
            return -MR_XVM_EXCEPT_NR_ALIGN;
        }
        if (CORE_ADDR_IS_IN_MEM(core, mem_addr, 4U)) {
            val = core_load32(core->mem + mem_addr);
        } else if (CORE_ADDR_IS_IN_BIN(core, addr, 4U)) {
            val = core_load32(core->bin->image + addr);
        } else if (CORE_ADDR_IS_IN_MMIO(core, addr, 4U)) {
            CORE_REG_PC(core) = cur_pc;
            exec_counter_flush(core, cur_i, counter_base_i);
            ret = xvm_riscv32_mmio_load(core, addr, 4U, &val);
            if (ret != 0) {
                core->trap_mtval = addr;
                return ret;
            }
        } else {
            core->trap_mtval = addr;
            return -MR_XVM_EXCEPT_NR_ACCESS;
        }
    } else {
        switch (funct3) {
            /* LB */
            case 0x0U: {
                if (CORE_ADDR_IS_IN_MEM(core, mem_addr, 1U)) {
                    val = (mr_uint32_t)(mr_int8_t)core_load8(core->mem
                                                             + mem_addr);
                } else if (CORE_ADDR_IS_IN_BIN(core, addr, 1U)) {
                    val = (mr_uint32_t)(mr_int8_t)core_load8(core->bin->image
                                                             + addr);
#if defined(MR_USE_COMPONENT_XVM_MMIO)
                } else if (CORE_ADDR_IS_IN_MMIO(core, addr, 1U)) {
                    CORE_REG_PC(core) = cur_pc;
                    exec_counter_flush(core, cur_i, counter_base_i);
                    ret = xvm_riscv32_mmio_load(core, addr, 1U, &val);
                    if (ret != 0) {
                        core->trap_mtval = addr;
                        return ret;
                    }
                    val = (mr_uint32_t)(mr_int8_t)val;
#endif /* defined(MR_USE_COMPONENT_XVM_MMIO) */
                } else {
                    core->trap_mtval = addr;
                    return -MR_XVM_EXCEPT_NR_ACCESS;
                }
                break;
            }
            /* LH */
            case 0x1U: {
                if (!CORE_ADDR_IS_ALIGN(addr, 2U)) {
                    core->trap_mtval = addr;
                    return -MR_XVM_EXCEPT_NR_ALIGN;
                }
                if (CORE_ADDR_IS_IN_MEM(core, mem_addr, 2U)) {
                    val = (mr_uint32_t)(mr_int16_t)core_load16(core->mem
                                                               + mem_addr);
                } else if (CORE_ADDR_IS_IN_BIN(core, addr, 2U)) {
                    val = (mr_uint32_t)(mr_int16_t)core_load16(core->bin->image
                                                               + addr);
#if defined(MR_USE_COMPONENT_XVM_MMIO)
                } else if (CORE_ADDR_IS_IN_MMIO(core, addr, 2U)) {
                    CORE_REG_PC(core) = cur_pc;
                    exec_counter_flush(core, cur_i, counter_base_i);
                    ret = xvm_riscv32_mmio_load(core, addr, 2U, &val);
                    if (ret != 0) {
                        core->trap_mtval = addr;
                        return ret;
                    }
                    val = (mr_uint32_t)(mr_int16_t)val;
#endif /* defined(MR_USE_COMPONENT_XVM_MMIO) */
                } else {
                    core->trap_mtval = addr;
                    return -MR_XVM_EXCEPT_NR_ACCESS;
                }
                break;
            }
            /* LBU */
            case 0x4U: {
                if (CORE_ADDR_IS_IN_MEM(core, mem_addr, 1U)) {
                    val = (mr_uint32_t)core_load8(core->mem + mem_addr);
                } else if (CORE_ADDR_IS_IN_BIN(core, addr, 1U)) {
                    val = (mr_uint32_t)core_load8(core->bin->image + addr);
#if defined(MR_USE_COMPONENT_XVM_MMIO)
                } else if (CORE_ADDR_IS_IN_MMIO(core, addr, 1U)) {
                    CORE_REG_PC(core) = cur_pc;
                    exec_counter_flush(core, cur_i, counter_base_i);
                    ret = xvm_riscv32_mmio_load(core, addr, 1U, &val);
                    if (ret != 0) {
                        core->trap_mtval = addr;
                        return ret;
                    }
                    val &= 0xffU;
#endif /* defined(MR_USE_COMPONENT_XVM_MMIO) */
                } else {
                    core->trap_mtval = addr;
                    return -MR_XVM_EXCEPT_NR_ACCESS;
                }
                break;
            }
            /* LHU */
            case 0x5U: {
                if (!CORE_ADDR_IS_ALIGN(addr, 2U)) {
                    core->trap_mtval = addr;
                    return -MR_XVM_EXCEPT_NR_ALIGN;
                }
                if (CORE_ADDR_IS_IN_MEM(core, mem_addr, 2U)) {
                    val = (mr_uint32_t)core_load16(core->mem + mem_addr);
                } else if (CORE_ADDR_IS_IN_BIN(core, addr, 2U)) {
                    val = (mr_uint32_t)core_load16(core->bin->image + addr);
#if defined(MR_USE_COMPONENT_XVM_MMIO)
                } else if (CORE_ADDR_IS_IN_MMIO(core, addr, 2U)) {
                    CORE_REG_PC(core) = cur_pc;
                    exec_counter_flush(core, cur_i, counter_base_i);
                    ret = xvm_riscv32_mmio_load(core, addr, 2U, &val);
                    if (ret != 0) {
                        core->trap_mtval = addr;
                        return ret;
                    }
                    val &= 0xffffU;
#endif /* defined(MR_USE_COMPONENT_XVM_MMIO) */
                } else {
                    core->trap_mtval = addr;
                    return -MR_XVM_EXCEPT_NR_ACCESS;
                }
                break;
            }
            default: {
                core->trap_mtval = raw;
                return -MR_XVM_EXCEPT_NR_ILLEGAL;
            }
        }
    }
    if (rd != 0U) {
        CORE_REG_X(core, rd) = val;
    }
    return TRAP_TYPE_NONE;
}

MR_INLINE mr_uint32_t exec_timer_at(const core_t *core, mr_uint32_t base_i,
                                    mr_uint32_t step) {
    mr_uint64_t mcycle, mtimecmp, diff;
    mr_uint32_t rem;

    /* Skip timer when MTI is masked */
    if (!(CORE_REG_MSTATUS(core) & REG_MSTATUS_MIE)
        || !(CORE_REG_MIE(core) & REG_MIE_MTIE)) {
        return step;
    }

    /* Check CLINT timer expiry */
    mcycle = CORE_REG_MCYCLE(core);
    mtimecmp = core->clint.mtimecmp;
    if (mcycle >= mtimecmp) {
        return base_i;
    }

    /* Clamp timer step to run budget */
    diff = mtimecmp - mcycle;
    rem = step - base_i;
    if (diff >= (mr_uint64_t)rem) {
        return step;
    }
    return base_i + (mr_uint32_t)diff;
}

MR_INLINE int instr_exec_store(core_t *core, mr_uint32_t raw,
                               mr_uint32_t cur_pc, mr_uint32_t cur_i,
                               mr_uint32_t *counter_base_i,
                               mr_uint32_t *timer_at, mr_uint32_t step) {
    mr_uint32_t funct3, addr, val, mem_addr;
    int ret;

    /* Decode STORE fields and address */
    funct3 = INSTR_FUNCT3(raw);
    addr = CORE_REG_X(core, INSTR_RS1(raw)) + INSTR_S_IMM(raw);
    val = CORE_REG_X(core, INSTR_RS2(raw));
    mem_addr = CORE_ADDR_MEM(core, addr);

    if (funct3 == 0x2U) {
        /* SW */
        if (!CORE_ADDR_IS_ALIGN(addr, 4U)) {
            core->trap_mtval = addr;
            return -MR_XVM_EXCEPT_NR_ALIGN;
        }
        if (CORE_ADDR_IS_IN_MEM(core, mem_addr, 4U)) {
            core_store32(core->mem + mem_addr, val);
        } else if (CORE_ADDR_IS_IN_MMIO(core, addr, 4U)) {
            CORE_REG_PC(core) = cur_pc;
            exec_counter_flush(core, cur_i, counter_base_i);
            ret = xvm_riscv32_mmio_store(core, addr, 4U, val);
            if (ret != 0) {
                core->trap_mtval = addr;
                return ret;
            }
            core->irq_dirty = 1U;
            *timer_at = exec_timer_at(core, *counter_base_i, step);
        } else {
            core->trap_mtval = addr;
            return -MR_XVM_EXCEPT_NR_ACCESS;
        }
    } else if (funct3 == 0x0U) {
        /* SB */
        if (CORE_ADDR_IS_IN_MEM(core, mem_addr, 1U)) {
            core_store8(core->mem + mem_addr, val);
#if defined(MR_USE_COMPONENT_XVM_MMIO)
        } else if (CORE_ADDR_IS_IN_MMIO(core, addr, 1U)) {
            CORE_REG_PC(core) = cur_pc;
            exec_counter_flush(core, cur_i, counter_base_i);
            ret = xvm_riscv32_mmio_store(core, addr, 1U, val & 0xffU);
            if (ret != 0) {
                core->trap_mtval = addr;
                return ret;
            }
            core->irq_dirty = 1U;
            *timer_at = exec_timer_at(core, *counter_base_i, step);
#endif /* defined(MR_USE_COMPONENT_XVM_MMIO) */
        } else {
            core->trap_mtval = addr;
            return -MR_XVM_EXCEPT_NR_ACCESS;
        }
    } else if (funct3 == 0x1U) {
        /* SH */
        if (!CORE_ADDR_IS_ALIGN(addr, 2U)) {
            core->trap_mtval = addr;
            return -MR_XVM_EXCEPT_NR_ALIGN;
        }
        if (CORE_ADDR_IS_IN_MEM(core, mem_addr, 2U)) {
            core_store16(core->mem + mem_addr, val);
#if defined(MR_USE_COMPONENT_XVM_MMIO)
        } else if (CORE_ADDR_IS_IN_MMIO(core, addr, 2U)) {
            CORE_REG_PC(core) = cur_pc;
            exec_counter_flush(core, cur_i, counter_base_i);
            ret = xvm_riscv32_mmio_store(core, addr, 2U, val & 0xffffU);
            if (ret != 0) {
                core->trap_mtval = addr;
                return ret;
            }
            core->irq_dirty = 1U;
            *timer_at = exec_timer_at(core, *counter_base_i, step);
#endif /* defined(MR_USE_COMPONENT_XVM_MMIO) */
        } else {
            core->trap_mtval = addr;
            return -MR_XVM_EXCEPT_NR_ACCESS;
        }
    } else {
        core->trap_mtval = raw;
        return -MR_XVM_EXCEPT_NR_ILLEGAL;
    }
    return TRAP_TYPE_NONE;
}

MR_INLINE mr_uint32_t exec_irq_enabled(const core_t *core) {
    /* Check global interrupt enable */
    if (!(CORE_REG_MSTATUS(core) & REG_MSTATUS_MIE)) {
        return 0U;
    }

    /* Check machine interrupt enables */
    if ((CORE_REG_MIE(core) & (REG_MIE_MEIE | REG_MIE_MSIE | REG_MIE_MTIE))
        == 0U) {
        return 0U;
    }
    return 1U;
}

MR_INLINE int instr_fetch(core_t *core, const mr_uint8_t *image,
                          mr_size_t image_size, mr_uint32_t addr,
                          mr_uint32_t *val, mr_uint32_t *instr_len) {
#if defined(MR_USE_COMPONENT_XVM_RISCV32_C)
    mr_uint16_t lo;
    int ret;
#endif /* defined(MR_USE_COMPONENT_XVM_RISCV32_C) */

    /* Check instruction address alignment */
    if (!CORE_ADDR_IS_ALIGN(addr, CORE_INSTR_ALIGN)) {
        core->trap_mtval = addr;
        return -MR_XVM_EXCEPT_NR_ALIGN;
    }

#if defined(MR_USE_COMPONENT_XVM_RISCV32_C)
    /* Fetch first 16-bit parcel */
    if ((image_size >= 2U) && (addr <= (image_size - 2U))) {
        lo = core_load16(image + addr);
        if ((lo & 0x3U) != 0x3U) {
            ret = xvm_riscv32_rvc_expand(lo, val);
            if (ret != 0) {
                core->trap_mtval = (mr_uint32_t)lo;
                return ret;
            }
            *instr_len = 2U;
            return 0;
        }
        /* Fetch upper 16-bit parcel */
        if ((image_size >= 4U) && (addr <= (image_size - 4U))) {
            *val = (mr_uint32_t)lo
                 | ((mr_uint32_t)core_load16(image + addr + 2U) << 16);
            *instr_len = 4U;
            return 0;
        }
    }
    core->trap_mtval = addr;
    return -MR_XVM_EXCEPT_NR_ACCESS;
#else
    /* Fetch 32-bit instruction */
    if ((image_size >= 4U) && (addr <= (image_size - 4U))) {
        *val = core_load32(image + addr);
        *instr_len = 4U;
        return 0;
    }
    core->trap_mtval = addr;
    return -MR_XVM_EXCEPT_NR_ACCESS;
#endif /* defined(MR_USE_COMPONENT_XVM_RISCV32_C) */
}

MR_INLINE mr_bool_t instr_branch_taken(mr_uint8_t funct3, mr_uint32_t rs1,
                                       mr_uint32_t rs2) {
    /* Evaluate branch condition */
    switch (funct3) {
        /* BEQ */
        case 0x0U: {
            return (rs1 == rs2);
        }
        /* BNE */
        case 0x1U: {
            return (rs1 != rs2);
        }
        /* BLT */
        case 0x4U: {
            return ((mr_int32_t)rs1 < (mr_int32_t)rs2);
        }
        /* BGE */
        case 0x5U: {
            return ((mr_int32_t)rs1 >= (mr_int32_t)rs2);
        }
        /* BLTU */
        case 0x6U: {
            return (rs1 < rs2);
        }
        /* BGEU */
        default: {
            return (rs1 >= rs2);
        }
    }
}

#if defined(MR_USE_COMPONENT_XVM_RISCV32_LOOP_ACCEL)
MR_INLINE mr_bool_t loop_miss_filter_hit(const core_t *core,
                                         mr_uint32_t branch_pc) {
    mr_uint32_t base;

    /* Check both ways of each miss set */
    base = LOOP_MISS_SET(branch_pc) << 1;
    return ((core->miss_pc[base + 1U] == branch_pc)
            || (core->miss_pc[base] == branch_pc));
}

MR_INLINE void loop_miss_filter_add(core_t *core, mr_uint32_t branch_pc) {
    mr_uint32_t base;

    /* Shift ways and record rejected PC */
    base = LOOP_MISS_SET(branch_pc) << 1;
    if (core->miss_pc[base] != branch_pc) {
        core->miss_pc[base + 1U] = core->miss_pc[base];
        core->miss_pc[base] = branch_pc;
    }
}

static mr_bool_t loop_decode_uop(mr_uint32_t raw, mr_uint32_t pc,
                                 loop_uop_t *uop) {
    mr_uint32_t opcode, funct3, funct7, rd;

    /* Init decoded micro-op */
    opcode = INSTR_OPCODE(raw);
    funct3 = INSTR_FUNCT3(raw);
    rd = INSTR_RD(raw);
    uop->imm = 0U;
    uop->rd = (mr_uint8_t)rd;
    uop->rs1 = (mr_uint8_t)INSTR_RS1(raw);
    uop->rs2 = (mr_uint8_t)INSTR_RS2(raw);

    switch (opcode) {
        /* OP (R-type): RV32IM */
        case 0b0110011U: {
            funct7 = INSTR_FUNCT7(raw);
            /* Base ALU or M extension */
            if (funct7 == 0x00U) {
                uop->op = __loop_op_map[funct3];
            } else if (funct7 == 0x20U) {
                if (funct3 == 0x0U) {
                    uop->op = UOP_SUB;
                } else if (funct3 == 0x5U) {
                    uop->op = UOP_SRA;
                } else {
                    return MR_FALSE;
                }
            } else if (funct7 == 0x01U) {
                uop->op = __loop_mul_map[funct3];
            } else {
                return MR_FALSE;
            }
            if (rd == 0U) {
                uop->op = UOP_NOP;
            }
            return MR_TRUE;
        }
        /* OP-IMM (I-type) */
        case 0b0010011U: {
            uop->imm = INSTR_I_IMM(raw);
            switch (funct3) {
                case 0x0U: {
                    uop->op = UOP_ADDI;
                    break;
                }
                case 0x1U: {
                    if (INSTR_FUNCT7(raw) != 0x00U) {
                        return MR_FALSE;
                    }
                    uop->imm &= 0x1fU;
                    uop->op = UOP_SLLI;
                    break;
                }
                case 0x2U: {
                    uop->op = UOP_SLTI;
                    break;
                }
                case 0x3U: {
                    uop->op = UOP_SLTIU;
                    break;
                }
                case 0x4U: {
                    uop->op = UOP_XORI;
                    break;
                }
                case 0x5U: {
                    funct7 = INSTR_FUNCT7(raw);
                    uop->imm &= 0x1fU;
                    /* SRLI / SRAI */
                    if (funct7 == 0x00U) {
                        uop->op = UOP_SRLI;
                    } else if (funct7 == 0x20U) {
                        uop->op = UOP_SRAI;
                    } else {
                        return MR_FALSE;
                    }
                    break;
                }
                case 0x6U: {
                    uop->op = UOP_ORI;
                    break;
                }
                default: {
                    uop->op = UOP_ANDI;
                    break;
                }
            }
            if (rd == 0U) {
                uop->op = UOP_NOP;
            }
            return MR_TRUE;
        }
        /* LOAD: fast LW or generic load */
        case 0b0000011U: {
            uop->imm = INSTR_I_IMM(raw);
            uop->rs2 = (mr_uint8_t)funct3;
            if (funct3 == 0x2U) {
                uop->op = UOP_LW;
            } else if ((funct3 == 0x0U) || (funct3 == 0x1U) || (funct3 == 0x4U)
                       || (funct3 == 0x5U)) {
                uop->op = UOP_LOAD;
            } else {
                return MR_FALSE;
            }
            return MR_TRUE;
        }
        /* STORE: fast SW or generic store */
        case 0b0100011U: {
            uop->imm = INSTR_S_IMM(raw);
            uop->rd = (mr_uint8_t)funct3;
            if (funct3 == 0x2U) {
                uop->op = UOP_SW;
            } else if (funct3 < 0x2U) {
                uop->op = UOP_STORE;
            } else {
                return MR_FALSE;
            }
            return MR_TRUE;
        }
        /* LUI (U-type) */
        case 0b0110111U: {
            uop->imm = INSTR_U_IMM(raw);
            uop->op = (rd == 0U) ? UOP_NOP : UOP_LUI;
            return MR_TRUE;
        }
        /* AUIPC: fold PC into LUI */
        case 0b0010111U: {
            uop->imm = pc + INSTR_U_IMM(raw);
            uop->op = (rd == 0U) ? UOP_NOP : UOP_LUI;
            return MR_TRUE;
        }
        /* Treat JAL x0 as an unconditional branch */
        case 0b1101111U: {
            if (rd != 0U) {
                return MR_FALSE;
            }
            uop->op = UOP_BR;
            uop->rs1 = 0U;
            uop->rs2 = 0U;
            uop->imm = pc + INSTR_J_IMM(raw);
            return MR_TRUE;
        }
        /* BRANCH: internal forward skip */
        case 0b1100011U: {
            if ((funct3 == 0x2U) || (funct3 == 0x3U)) {
                return MR_FALSE;
            }
            uop->op = UOP_BR;
            uop->rd = (mr_uint8_t)funct3;
            uop->imm = pc + INSTR_B_IMM(raw);
            return MR_TRUE;
        }
        /* FENCE */
        case 0b0001111U: {
            uop->op = UOP_NOP;
            return MR_TRUE;
        }
        default: {
            return MR_FALSE;
        }
    }
}

MR_INLINE mr_bool_t loop_is_step(const loop_uop_t *op, mr_uint8_t reg,
                                 mr_uint8_t shift) {
    /* Check pointer step micro-op */
    return (op->op == UOP_ADDI) && (op->rd == reg) && (op->rs1 == reg)
        && (op->imm == (1U << shift));
}

static mr_bool_t loop_match_idiom(loop_desc_t *desc, const loop_uop_t *ops,
                                  mr_uint32_t count, mr_uint8_t funct3,
                                  mr_uint8_t cmp, mr_uint8_t end) {
    const loop_uop_t *load, *store, *step, *add;
    mr_uint8_t base, val, acc, shift, dst, tmp;
    mr_int32_t offset;

    /* Normalize BNE to compare the updated register first */
    base = (count == 1U) ? ops[0].rd : ops[0].rs1;
    if (((end == base) || ((count == 4U) && (end == ops[1].rs1)))
        && (funct3 == 0x1U)) {
        tmp = cmp;
        cmp = end;
        end = tmp;
    }
    if ((cmp == end) || (base == 0U)) {
        return MR_FALSE;
    }

    /* Match a unit counter */
    if (count == 1U) {
        if ((ops[0].op != UOP_ADDI) || (ops[0].rs1 != base) || (cmp != base)) {
            return MR_FALSE;
        }
        if (funct3 == 0x1U) {
            if ((ops[0].imm != 1U) && (ops[0].imm != MR_UINT32_MAX)) {
                return MR_FALSE;
            }
        } else if (((funct3 != 0x4U) && (funct3 != 0x6U))
                   || (ops[0].imm != 1U)) {
            return MR_FALSE;
        }
        desc->kind = LOOP_KIND_DELAY;
        desc->r1 = end;
        desc->u.idiom.off0 = (mr_int16_t)ops[0].imm;
    } else if (((funct3 != 0x1U) && (funct3 != 0x6U)) || (end == base)) {
        return MR_FALSE;
    } else if (count == 2U) {
        /* Match a store before or after the pointer increment */
        store = (ops[0].op == UOP_ADDI) ? &ops[1] : &ops[0];
        step = (store == &ops[0]) ? &ops[1] : &ops[0];
        if (((store->op != UOP_STORE) && (store->op != UOP_SW)) || (cmp != base)
            || (store->rs1 != base) || (store->rs2 == base)
            || !loop_is_step(step, base, store->rd)) {
            return MR_FALSE;
        }
        offset = (mr_int32_t)store->imm;
        if (step == &ops[0]) {
            offset += (mr_int32_t)step->imm;
        }
        desc->kind = LOOP_KIND_FILL;
        desc->r1 = store->rs2;
        desc->u.idiom.off0 = (mr_int16_t)offset;
        desc->u.idiom.width_shift = store->rd;
    } else {
        /* Match load shared by SUM and COPY */
        load = &ops[0];
        val = load->rd;
        if (((load->op != UOP_LOAD) && (load->op != UOP_LW)) || (val == 0U)
            || (val == base) || (val == end)) {
            return MR_FALSE;
        }
        shift = load->rs2 & 0x3U;
        if (count == 3U) {
            /* Match an independent accumulator */
            add = (ops[1].op == UOP_ADD) ? &ops[1] : &ops[2];
            step = (add == &ops[1]) ? &ops[2] : &ops[1];
            acc = add->rd;
            if ((cmp != base) || !loop_is_step(step, base, shift)
                || (add->op != UOP_ADD) || (acc == base) || (acc == val)
                || (acc == end)
                || !(((add->rs1 == acc) && (add->rs2 == val))
                     || ((add->rs2 == acc) && (add->rs1 == val)))) {
                return MR_FALSE;
            }
            desc->kind = LOOP_KIND_SUM;
            desc->r1 = val;
            desc->u.idiom.r2 = acc;
        } else {
            /* Match two independent pointers of equal stride */
            store = &ops[1];
            dst = store->rs1;
            if ((store->rd != shift) || (store->rs2 != val) || (dst == 0U)
                || ((store->op != UOP_STORE) && (store->op != UOP_SW))
                || (dst == base) || (dst == val) || (dst == end)
                || ((cmp != base) && (cmp != dst))) {
                return MR_FALSE;
            }
            step = (ops[2].rd == base) ? &ops[2] : &ops[3];
            if (!loop_is_step(step, base, shift)
                || !loop_is_step((step == &ops[2]) ? &ops[3] : &ops[2], dst,
                                 shift)) {
                return MR_FALSE;
            }
            desc->kind = LOOP_KIND_COPY;
            desc->r1 = dst;
            desc->u.idiom.r2 = val;
            desc->u.idiom.off1 = (mr_int16_t)store->imm;
        }
        desc->u.idiom.off0 = (mr_int16_t)load->imm;
        desc->u.idiom.load_funct3 = load->rs2;
        desc->u.idiom.width_shift = shift;
    }
    desc->r0 = base;
    desc->u.idiom.r3 = end;
    desc->u.idiom.cmp_reg = cmp;
    desc->instr_count = (mr_uint8_t)(count + 1U);
    desc->branch_funct3 = funct3;
    return MR_TRUE;
}

static mr_bool_t loop_build_one_pass(core_t *core, loop_desc_t *desc,
                                     loop_uop_t *uops, mr_uint8_t *pc_offs,
                                     mr_uint32_t branch_pc,
                                     mr_uint32_t branch_len,
                                     mr_uint32_t branch_raw) {
    const mr_uint8_t *image = core->bin->image;
    mr_size_t image_size = core->bin->size;
    mr_uint32_t loop_start = CORE_REG_PC(core);
    mr_uint32_t pc, raw, len, count, max_body, b_f3, b_rs1, b_rs2;
    mr_uint32_t opcode, rd, rs1, const_reg, const_val;
    mr_uint32_t callee_pc, ret_pc, c_pc, c_raw, c_len;
    mr_uint32_t k, t, target_pc, link_reg, end_idx, call_idx;
    mr_uint8_t elided_call, elided_ret, elided_alu;
    mr_bool_t has_callee, has_inner, has_mem, in_callee, found;
    mr_bool_t is_call, dead_auipc;
    loop_uop_t *uop;

    /* Closing branch already executed */
    *desc = (loop_desc_t){0};
    desc->branch_pc = branch_pc;
    desc->loop_start = loop_start;
    desc->branch_len = (mr_uint8_t)branch_len;
    if (INSTR_OPCODE(branch_raw) == 0b1101111U) {
        /* Treat JAL x0 as BEQ x0, x0 */
        b_f3 = 0U;
        b_rs1 = 0U;
        b_rs2 = 0U;
    } else {
        b_f3 = INSTR_FUNCT3(branch_raw);
        b_rs1 = INSTR_RS1(branch_raw);
        b_rs2 = INSTR_RS2(branch_raw);
    }

    /* Decode loop and inline one leaf call */
    max_body = MR_CFG_XVM_RISCV32_LOOP_CACHE_SIZE - 1U;
    pc = loop_start;
    count = 0U;
    const_reg = 0U;
    const_val = 0U;
    callee_pc = 0U;
    ret_pc = 0U;
    link_reg = 0U;
    call_idx = 0U;
    has_callee = MR_FALSE;
    has_inner = MR_FALSE;
    has_mem = MR_FALSE;
    dead_auipc = MR_FALSE;
    while (pc < branch_pc) {
        if ((count >= max_body) || ((pc - loop_start) > 255U)) {
            return MR_FALSE;
        }
        if (instr_fetch(core, image, image_size, pc, &raw, &len) != 0) {
            return MR_FALSE;
        }
        opcode = INSTR_OPCODE(raw);
        rd = INSTR_RD(raw);

        /* Detect static leaf call */
        is_call = MR_FALSE;
        if ((opcode == 0b1101111U) && (rd != 0U)) {
            if (has_callee) {
                return MR_FALSE;
            }
            callee_pc = pc + INSTR_J_IMM(raw);
            ret_pc = pc + len;
            link_reg = rd;
            is_call = MR_TRUE;
        } else if (opcode == 0b1100111U) {
            rs1 = INSTR_RS1(raw);
            /* A forward branch may skip the target assignment */
            if (has_inner || (INSTR_FUNCT3(raw) != 0x0U) || (rd == 0U)
                || has_callee || (rs1 == 0U) || (rs1 != const_reg)) {
                return MR_FALSE;
            }
            callee_pc = (const_val + INSTR_I_IMM(raw)) & ~1U;
            ret_pc = pc + len;
            link_reg = rd;
            is_call = MR_TRUE;
            if ((count > 0U) && (uops[count - 1U].rd == link_reg)
                && (uops[count - 1U].op == UOP_LUI)
                && (rs1 == link_reg)) {
                dead_auipc = MR_TRUE;
            }
        }

        /* Inline leaf call */
        if (is_call) {
            call_idx = count;
            uop = &uops[count];
            uop->op = UOP_LUI;
            uop->rd = (mr_uint8_t)link_reg;
            uop->rs1 = 0U;
            uop->rs2 = 0U;
            uop->imm = ret_pc;
            pc_offs[count] = (mr_uint8_t)(pc - loop_start);
            count++;

            /* Decode callee instructions */
            desc->u.dec.callee_pc = callee_pc;
            desc->u.dec.callee_start = (mr_uint8_t)count;
            c_pc = callee_pc;
            while (1) {
                if ((count >= max_body) || ((c_pc - callee_pc) > 255U)) {
                    return MR_FALSE;
                }
                if (instr_fetch(core, image, image_size, c_pc, &c_raw, &c_len)
                    != 0) {
                    return MR_FALSE;
                }
                if ((INSTR_OPCODE(c_raw) == 0b1100111U)
                    && (INSTR_FUNCT3(c_raw) == 0x0U) && (INSTR_RD(c_raw) == 0U)
                    && (INSTR_RS1(c_raw) == link_reg)
                    && (INSTR_I_IMM(c_raw) == 0U)) {
                    uop = &uops[count];
                    uop->op = UOP_NOP;
                    uop->rd = 0U;
                    uop->rs1 = 0U;
                    uop->rs2 = 0U;
                    uop->imm = 0U;
                    pc_offs[count] = (mr_uint8_t)(c_pc - callee_pc);
                    count++;
                    desc->u.dec.callee_end = (mr_uint8_t)count;
                    has_callee = MR_TRUE;
                    break;
                }
                uop = &uops[count];
                if (!loop_decode_uop(c_raw, c_pc, uop)) {
                    return MR_FALSE;
                }

                /* Reject callee writing link register */
                if ((uop->op != UOP_SW) && (uop->op != UOP_STORE)
                    && (uop->op != UOP_BR) && (uop->op != UOP_NOP)
                    && (uop->rd == link_reg)) {
                    return MR_FALSE;
                }
                if (uop->op == UOP_BR) {
                    if (uop->imm <= c_pc) {
                        return MR_FALSE;
                    }
                    has_inner = MR_TRUE;
                } else if ((uop->op == UOP_LW) || (uop->op == UOP_LOAD)
                           || (uop->op == UOP_SW) || (uop->op == UOP_STORE)) {
                    has_mem = MR_TRUE;
                }
                pc_offs[count] = (mr_uint8_t)(c_pc - callee_pc);
                count++;
                c_pc += c_len;
            }
            const_reg = 0U;
            pc = ret_pc;
            continue;
        }

        /* Decode caller instruction */
        uop = &uops[count];
        if (!loop_decode_uop(raw, pc, uop)) {
            return MR_FALSE;
        }
        if (uop->op == UOP_BR) {
            target_pc = uop->imm;
            if ((target_pc >= loop_start) && (target_pc <= pc)) {
                return MR_FALSE;
            }
            if ((target_pc < loop_start) || (target_pc > branch_pc)) {
                uop->rd |= 0x80U;
            }
            has_inner = MR_TRUE;
        } else if (uop->op == UOP_LUI) {
            const_reg = uop->rd;
            const_val = uop->imm;
        } else {
            if ((uop->op == UOP_LW) || (uop->op == UOP_LOAD)
                || (uop->op == UOP_SW) || (uop->op == UOP_STORE)) {
                has_mem = MR_TRUE;
            }
            if ((uop->op != UOP_SW) && (uop->op != UOP_STORE)
                && (uop->op != UOP_NOP) && (uop->rd == const_reg)) {
                const_reg = 0U;
            }
        }
        pc_offs[count] = (mr_uint8_t)(pc - loop_start);
        count++;
        pc += len;
    }
    if ((pc != branch_pc) || (count == 0U)) {
        return MR_FALSE;
    }

    /* Match straight-line loops */
    if (!has_callee && !has_inner && (count <= 4U)
        && loop_match_idiom(desc, uops, count, b_f3, b_rs1, b_rs2)) {
        return MR_TRUE;
    }

    /* Resolve internal forward branches */
    if (has_inner) {
        for (k = 0U; k < count; k++) {
            if ((uops[k].op != UOP_BR) || ((uops[k].rd & 0x80U) != 0U)) {
                continue;
            }
            target_pc = uops[k].imm;
            in_callee = ((k >= desc->u.dec.callee_start)
                         && (k < desc->u.dec.callee_end));
            if (!in_callee && (target_pc == branch_pc)) {
                uops[k].imm = count;
                continue;
            }
            found = MR_FALSE;
            end_idx = in_callee ? (mr_uint32_t)desc->u.dec.callee_end : count;
            for (t = k + 1U; t < end_idx; t++) {
                if (in_callee) {
                    if ((desc->u.dec.callee_pc + pc_offs[t]) == target_pc) {
                        uops[k].imm = t;
                        found = MR_TRUE;
                        break;
                    }
                } else if ((t < desc->u.dec.callee_start)
                           || (t >= desc->u.dec.callee_end)) {
                    if ((desc->loop_start + pc_offs[t]) == target_pc) {
                        uops[k].imm = t;
                        found = MR_TRUE;
                        break;
                    }
                }
            }
            if (!found) {
                return MR_FALSE;
            }
        }
    }

    /* Remove dead ops in branch-free loops */
    elided_call = 0U;
    elided_ret = 0U;
    elided_alu = 0U;
    if (!has_inner) {
        /* Remove ret NOP */
        if (has_callee) {
            for (t = desc->u.dec.callee_end; t < count; t++) {
                uops[t - 1U] = uops[t];
                pc_offs[t - 1U] = pc_offs[t];
            }
            desc->u.dec.callee_end--;
            count--;
            elided_ret = 1U;

            /* Remove dead AUIPC */
            if (dead_auipc) {
                for (t = call_idx; t < count; t++) {
                    uops[t - 1U] = uops[t];
                    pc_offs[t - 1U] = pc_offs[t];
                }
                desc->u.dec.callee_start--;
                desc->u.dec.callee_end--;
                count--;
                elided_call = 1U;
            }
        }

        /* Fold LUI and ADDI constants */
        if (!has_mem && (count >= 2U)) {
            k = 0U;
            while ((k + 1U) < count) {
                if ((uops[k].op == UOP_LUI) && (uops[k + 1U].op == UOP_ADDI)
                    && (uops[k + 1U].rd == uops[k].rd)
                    && (uops[k + 1U].rs1 == uops[k].rd)
                    && ((k + 1U) != desc->u.dec.callee_start)
                    && ((k + 1U) != desc->u.dec.callee_end)) {
                    uops[k].imm += uops[k + 1U].imm;
                    for (t = k + 2U; t < count; t++) {
                        uops[t - 1U] = uops[t];
                        pc_offs[t - 1U] = pc_offs[t];
                    }
                    if ((k + 1U) < desc->u.dec.callee_start) {
                        desc->u.dec.callee_start--;
                    }
                    if ((k + 1U) < desc->u.dec.callee_end) {
                        desc->u.dec.callee_end--;
                    }
                    count--;
                    elided_alu++;
                    continue;
                }
                k++;
            }
        }
    }

    /* Commit decoded loop block */
    desc->kind = LOOP_KIND_DECODED;
    desc->u.dec.body_count = (mr_uint8_t)count;
    desc->instr_count
        = (mr_uint8_t)(count + 1U + elided_call + elided_ret + elided_alu);
    desc->u.dec.elided_call = elided_call;
    desc->u.dec.elided_ret = elided_ret;
    desc->branch_funct3 = (mr_uint8_t)b_f3;
    desc->r0 = (mr_uint8_t)b_rs1;
    desc->r1 = (mr_uint8_t)b_rs2;
    return MR_TRUE;
}

#if defined(MR_USE_COMPONENT_XVM_RISCV32_LOOP_SHARED)
MR_INLINE mr_uint32_t loop_pool_hash(mr_uint32_t image_hash,
                                     mr_uint32_t branch_pc) {
    /* Hash loop pool bucket */
    return ((branch_pc >> 1) ^ (branch_pc >> 6) ^ image_hash) % LOOP_POOL_SLOTS;
}

static loop_pool_entry_t *loop_pool_find(const core_t *core,
                                         mr_uint32_t branch_pc) {
    loop_pool_entry_t *entry;
    mr_uint32_t hash;
    mr_uint8_t idx;

    /* Bucket indices start at one */
    hash = loop_pool_hash(core->image_hash, branch_pc);
    for (idx = __loop_pool.buckets[hash]; idx != 0U; idx = entry->next) {
        entry = &__loop_pool.entries[idx - 1U];
        if ((entry->desc.branch_pc == branch_pc)
            && (entry->image_hash == core->image_hash)
            && (entry->image_size == core->bin->size)
            && (entry->image == core->bin->image)) {
            return entry;
        }
    }
    return MR_NULL;
}

static void loop_pool_record_miss(const mr_uint8_t *image, mr_size_t image_size,
                                  mr_uint32_t image_hash,
                                  mr_uint32_t branch_pc) {
    loop_miss_entry_t *miss;

    /* Record failed branch in miss ring */
    miss = &__loop_pool.misses[__loop_pool.miss_idx];
    miss->image = image;
    miss->image_size = image_size;
    miss->image_hash = image_hash;
    miss->branch_pc = branch_pc;
    __loop_pool.miss_idx = (mr_uint8_t)((__loop_pool.miss_idx + 1U)
                                        % MR_CFG_XVM_RISCV32_LOOP_MISS_SIZE);
}

static void loop_pool_remove(loop_pool_entry_t *entry) {
    loop_pool_entry_t *cur;
    mr_uint8_t *link;
    mr_uint32_t hash;

    /* Unlink cached loop */
    hash = loop_pool_hash(entry->image_hash, entry->desc.branch_pc);
    link = &__loop_pool.buckets[hash];
    while (*link != 0U) {
        cur = &__loop_pool.entries[*link - 1U];
        if (cur == entry) {
            *link = entry->next;
            entry->image = MR_NULL;
            break;
        }
        link = &cur->next;
    }
}

static mr_bool_t loop_pool_alloc_arena(mr_uint32_t need,
                                       mr_uint16_t *out_start) {
    mr_uint32_t start, end, i, e_start, e_end;
    mr_uint64_t overlap = 0U;
    loop_pool_entry_t *entry;

    /* Wrap arena cursor */
    if (need > MR_CFG_XVM_RISCV32_LOOP_ARENA_SIZE) {
        return MR_FALSE;
    }
    start = (mr_uint32_t)__loop_pool.arena_head;
    if ((start + need) > MR_CFG_XVM_RISCV32_LOOP_ARENA_SIZE) {
        start = 0U;
    }
    end = start + need;

    /* Check pins before removing overlapping loops */
    for (i = 0U; i < LOOP_POOL_SLOTS; i++) {
        entry = &__loop_pool.entries[i];
        if (!entry->image || (entry->desc.kind != LOOP_KIND_DECODED)) {
            continue;
        }
        e_start = entry->desc.u.dec.uop_start;
        e_end = e_start + entry->desc.u.dec.body_count;
        if ((e_start < end) && (e_end > start)) {
            if (entry->pin != 0U) {
                return MR_FALSE;
            }
            overlap |= (1ULL << i);
        }
    }
    for (i = 0U; overlap != 0U; i++, overlap >>= 1) {
        if (overlap & 1U) {
            loop_pool_remove(&__loop_pool.entries[i]);
        }
    }

    /* Commit arena allocation */
    __loop_pool.arena_head = (mr_uint16_t)end;
    *out_start = (mr_uint16_t)start;
    return MR_TRUE;
}

static loop_pool_entry_t *loop_pool_victim(void) {
    loop_pool_entry_t *entry;
    mr_uint32_t i;

    /* Give recently used entries a second chance */
    for (i = 0U; i < (LOOP_POOL_SLOTS * 2U); i++) {
        entry = &__loop_pool.entries[__loop_pool.clock_hand];
        __loop_pool.clock_hand
            = (__loop_pool.clock_hand + 1U) % LOOP_POOL_SLOTS;
        if (entry->pin != 0U) {
            continue;
        }
        if (!entry->image || !entry->used) {
            return entry;
        }
        entry->used = 0U;
    }
    return MR_NULL;
}

static loop_pool_entry_t *loop_pool_insert(const core_t *core) {
    loop_desc_t *desc = &__loop_pool.stage_desc;
    loop_pool_entry_t *entry;
    mr_uint32_t hash, count;
    mr_uint16_t start;

    /* Allocate loop storage */
    entry = loop_pool_victim();
    if (!entry) {
        return MR_NULL;
    }
    if (desc->kind == LOOP_KIND_DECODED) {
        count = desc->u.dec.body_count;
        if (!loop_pool_alloc_arena(count, &start)) {
            return MR_NULL;
        }
        mr_memcpy(&__loop_pool.arena_uops[start], __loop_pool.stage_uops,
                  count * sizeof(loop_uop_t));
        mr_memcpy(&__loop_pool.arena_offs[start], __loop_pool.stage_offs,
                  count);
        desc->u.dec.uop_start = start;
    }

    /* Replace loop in hash chain */
    if (entry->image) {
        loop_pool_remove(entry);
    }
    entry->image = core->bin->image;
    entry->image_size = core->bin->size;
    entry->image_hash = core->image_hash;
    entry->desc = *desc;
    hash = loop_pool_hash(core->image_hash, desc->branch_pc);
    entry->next = __loop_pool.buckets[hash];
    __loop_pool.buckets[hash] = (mr_uint8_t)(entry - __loop_pool.entries + 1);
    return entry;
}

static loop_pool_entry_t *loop_pool_acquire(core_t *core, mr_uint32_t branch_pc,
                                            mr_uint32_t branch_len,
                                            mr_uint32_t branch_raw) {
    loop_private_slot_t *hot = &core->loop_hot;
    loop_pool_entry_t *entry;
    loop_miss_entry_t *miss;
    mr_bool_t built;
    mr_uint32_t i, count, start;
    int mask;

    /* Lock */
    mask = mr_spinlock_lock_irqsave(&__loop_lock);

    /* Check cached loops and miss ring */
    entry = loop_pool_find(core, branch_pc);
    if (!entry && !__loop_pool.building) {
        for (i = 0U; i < MR_CFG_XVM_RISCV32_LOOP_MISS_SIZE; i++) {
            miss = &__loop_pool.misses[i];
            if ((miss->branch_pc == branch_pc)
                && (miss->image_hash == core->image_hash)
                && (miss->image == core->bin->image)
                && (miss->image_size == core->bin->size)) {
                loop_miss_filter_add(core, branch_pc);
                goto _exit;
            }
        }

        /* Claim staging buffer and unlock */
        __loop_pool.building = 1U;
        mr_spinlock_unlock_irqrestore(&__loop_lock, mask);

        /* Decode with interrupts restored */
        built = loop_build_one_pass(
            core, &__loop_pool.stage_desc, __loop_pool.stage_uops,
            __loop_pool.stage_offs, branch_pc, branch_len, branch_raw);

        /* Lock */
        mask = mr_spinlock_lock_irqsave(&__loop_lock);
        __loop_pool.building = 0U;
        if (!built) {
            loop_pool_record_miss(core->bin->image, core->bin->size,
                                  core->image_hash, branch_pc);
            loop_miss_filter_add(core, branch_pc);
            goto _exit;
        }
        entry = loop_pool_insert(core);
    }

    /* Copy short loops and pin long loops */
    if (entry) {
        entry->used = 1U;
        if (entry->desc.kind == LOOP_KIND_DECODED) {
            count = entry->desc.u.dec.body_count;
        } else {
            count = 0U;
        }
        if (count > CORE_LOOP_LOCAL_UOPS) {
            entry->pin++;
        } else {
            hot->desc = entry->desc;
            if (count != 0U) {
                start = entry->desc.u.dec.uop_start;
                mr_memcpy(hot->uops, &__loop_pool.arena_uops[start],
                          count * sizeof(loop_uop_t));
                mr_memcpy(hot->offs, &__loop_pool.arena_offs[start], count);
            }
            entry = MR_NULL;
        }
    }
_exit:
    /* Unlock */
    mr_spinlock_unlock_irqrestore(&__loop_lock, mask);
    return entry;
}

MR_INLINE void loop_pool_release(loop_pool_entry_t *entry) {
    int mask;

    /* Lock */
    mask = mr_spinlock_lock_irqsave(&__loop_lock);

    /* Release loop */
    entry->pin--;

    /* Unlock */
    mr_spinlock_unlock_irqrestore(&__loop_lock, mask);
}
#else
MR_INLINE mr_bool_t loop_private_miss_hit(const core_t *core,
                                          mr_uint32_t branch_pc) {
    mr_uint32_t i;

    /* Check private miss ring */
    for (i = 0U; i < MR_CFG_XVM_RISCV32_LOOP_MISS_SIZE; i++) {
        if (core->loop_miss_pc[i] == branch_pc) {
            return MR_TRUE;
        }
    }
    return MR_FALSE;
}

MR_INLINE void loop_private_record_miss(core_t *core, mr_uint32_t branch_pc) {
    /* Record private loop miss */
    loop_miss_filter_add(core, branch_pc);
    core->loop_miss_pc[core->loop_miss_idx] = branch_pc;
    core->loop_miss_idx = (mr_uint8_t)((core->loop_miss_idx + 1U)
                                       % MR_CFG_XVM_RISCV32_LOOP_MISS_SIZE);
}
#endif /* defined(MR_USE_COMPONENT_XVM_RISCV32_LOOP_SHARED) */

MR_INLINE mr_uint32_t loop_rem_iters_step(mr_uint32_t cur, mr_uint32_t end,
                                          mr_uint8_t b_f3, mr_uint8_t wshift) {
    mr_uint32_t diff;
    mr_uint32_t w;

    /* Compute remaining loop iterations */
    if (b_f3 == 0x1U) {
        /* BNE */
        diff = end - cur;
        w = 1U << wshift;
        if ((diff == 0U) || ((diff & (w - 1U)) != 0U)) {
            return 0U;
        }
        return diff >> wshift;
    }
    if (b_f3 == 0x6U) {
        /* BLTU */
        if (cur >= end) {
            return 0U;
        }
        /* A wrapped pointer still satisfies BLTU */
        diff = ((end - cur - 1U) >> wshift) + 1U;
        return (diff <= ((MR_UINT32_MAX - cur) >> wshift)) ? diff : 0U;
    }
    return 0U;
}

MR_INLINE mr_uint32_t loop_uop_pc(const loop_desc_t *desc,
                                  const mr_uint8_t *pc_offs, mr_uint32_t k) {
    /* Map micro-op to guest PC */
    if ((k >= desc->u.dec.callee_start) && (k < desc->u.dec.callee_end)) {
        return desc->u.dec.callee_pc + pc_offs[k];
    }
    return desc->loop_start + pc_offs[k];
}

MR_INLINE mr_uint32_t loop_fault_retired(const loop_desc_t *desc, mr_uint32_t k,
                                         mr_uint32_t skipped) {
    mr_uint32_t elided;

    /* Count elided instructions before micro-op */
    elided = 0U;
    if (desc->u.dec.callee_end > 0U) {
        if (k >= desc->u.dec.callee_start) {
            elided += desc->u.dec.elided_call;
        }
        if (k >= desc->u.dec.callee_end) {
            elided += desc->u.dec.elided_ret;
        }
    }
    return k + elided - skipped;
}

MR_INLINE mr_uint32_t loop_load_elem(const mr_uint8_t *ptr, mr_uint8_t funct3) {
    /* Load element with extension */
    switch (funct3) {
        /* LB */
        case 0x0U: {
            return (mr_uint32_t)(mr_int8_t)core_load8(ptr);
        }
        /* LH */
        case 0x1U: {
            return (mr_uint32_t)(mr_int16_t)core_load16(ptr);
        }
        /* LW */
        case 0x2U: {
            return core_load32(ptr);
        }
        /* LBU */
        case 0x4U: {
            return (mr_uint32_t)core_load8(ptr);
        }
        /* LHU */
        default: {
            return (mr_uint32_t)core_load16(ptr);
        }
    }
}

static mr_uint32_t exec_loop_decoded(core_t *core, const loop_desc_t *desc,
                                     const loop_uop_t *uops,
                                     const mr_uint8_t *pc_offs,
                                     mr_uint32_t budget, mr_uint32_t irq_en) {
    const loop_uop_t *uop, *uop_end;
    mr_uint32_t *regs;
    mr_uint8_t *mem;
    mr_uint32_t mem_base, retired, skipped, k;
    mr_uint32_t rs1, rs2, addr, mem_addr, val, w;
    mr_size_t mem_size;
    mr_int64_t prod;
    mr_uint8_t br_rd;

    /* Cache hot loop state in locals */
    regs = core->regs.x;
    mem = core->mem;
    mem_base = core->mem_base;
    mem_size = core->mem_size;
    uop_end = uops + desc->u.dec.body_count;
    retired = 0U;

    /* Run decoded iterations within budget */
    while ((budget - retired) >= (mr_uint32_t)desc->instr_count) {
        uop = uops;
        skipped = 0U;
        while (uop < uop_end) {
            switch (uop->op) {
                case UOP_NOP: {
                    break;
                }
                case UOP_ADD: {
                    regs[uop->rd] = regs[uop->rs1] + regs[uop->rs2];
                    break;
                }
                case UOP_SUB: {
                    regs[uop->rd] = regs[uop->rs1] - regs[uop->rs2];
                    break;
                }
                case UOP_SLL: {
                    regs[uop->rd] = regs[uop->rs1] << (regs[uop->rs2] & 0x1fU);
                    break;
                }
                case UOP_SLT: {
                    if ((mr_int32_t)regs[uop->rs1]
                        < (mr_int32_t)regs[uop->rs2]) {
                        regs[uop->rd] = 1U;
                    } else {
                        regs[uop->rd] = 0U;
                    }
                    break;
                }
                case UOP_SLTU: {
                    regs[uop->rd] = (regs[uop->rs1] < regs[uop->rs2]) ? 1U : 0U;
                    break;
                }
                case UOP_XOR: {
                    regs[uop->rd] = regs[uop->rs1] ^ regs[uop->rs2];
                    break;
                }
                case UOP_SRL: {
                    regs[uop->rd] = regs[uop->rs1] >> (regs[uop->rs2] & 0x1fU);
                    break;
                }
                case UOP_SRA: {
                    regs[uop->rd] = core_sra32(regs[uop->rs1], regs[uop->rs2]);
                    break;
                }
                case UOP_OR: {
                    regs[uop->rd] = regs[uop->rs1] | regs[uop->rs2];
                    break;
                }
                case UOP_AND: {
                    regs[uop->rd] = regs[uop->rs1] & regs[uop->rs2];
                    break;
                }
                case UOP_MUL: {
                    regs[uop->rd] = regs[uop->rs1] * regs[uop->rs2];
                    break;
                }
                case UOP_MULH: {
                    prod = (mr_int64_t)(mr_int32_t)regs[uop->rs1]
                         * (mr_int64_t)(mr_int32_t)regs[uop->rs2];
                    regs[uop->rd] = (mr_uint32_t)((mr_uint64_t)prod >> 32);
                    break;
                }
                case UOP_MULHSU: {
                    prod = (mr_int64_t)(mr_int32_t)regs[uop->rs1]
                         * (mr_int64_t)(mr_uint64_t)regs[uop->rs2];
                    regs[uop->rd] = (mr_uint32_t)((mr_uint64_t)prod >> 32);
                    break;
                }
                case UOP_MULHU: {
                    regs[uop->rd]
                        = (mr_uint32_t)(((mr_uint64_t)regs[uop->rs1]
                                         * (mr_uint64_t)regs[uop->rs2])
                                        >> 32);
                    break;
                }
                case UOP_DIV: {
                    rs1 = regs[uop->rs1];
                    rs2 = regs[uop->rs2];
                    if ((rs1 == 0x80000000U) && ((mr_int32_t)rs2 == (-1))) {
                        regs[uop->rd] = 0x80000000U;
                    } else if (rs2 != 0U) {
                        regs[uop->rd]
                            = (mr_uint32_t)((mr_int32_t)rs1 / (mr_int32_t)rs2);
                    } else {
                        regs[uop->rd] = 0xffffffffU;
                    }
                    break;
                }
                case UOP_DIVU: {
                    rs2 = regs[uop->rs2];
                    regs[uop->rd]
                        = (rs2 != 0U) ? (regs[uop->rs1] / rs2) : 0xffffffffU;
                    break;
                }
                case UOP_REM: {
                    rs1 = regs[uop->rs1];
                    rs2 = regs[uop->rs2];
                    if ((rs1 == 0x80000000U) && ((mr_int32_t)rs2 == (-1))) {
                        regs[uop->rd] = 0U;
                    } else if (rs2 != 0U) {
                        regs[uop->rd]
                            = (mr_uint32_t)((mr_int32_t)rs1 % (mr_int32_t)rs2);
                    } else {
                        regs[uop->rd] = rs1;
                    }
                    break;
                }
                case UOP_REMU: {
                    rs1 = regs[uop->rs1];
                    rs2 = regs[uop->rs2];
                    regs[uop->rd] = (rs2 != 0U) ? (rs1 % rs2) : rs1;
                    break;
                }
                case UOP_ADDI: {
                    regs[uop->rd] = regs[uop->rs1] + uop->imm;
                    break;
                }
                case UOP_SLLI: {
                    regs[uop->rd] = regs[uop->rs1] << uop->imm;
                    break;
                }
                case UOP_SLTI: {
                    if ((mr_int32_t)regs[uop->rs1] < (mr_int32_t)uop->imm) {
                        regs[uop->rd] = 1U;
                    } else {
                        regs[uop->rd] = 0U;
                    }
                    break;
                }
                case UOP_SLTIU: {
                    regs[uop->rd] = (regs[uop->rs1] < uop->imm) ? 1U : 0U;
                    break;
                }
                case UOP_XORI: {
                    regs[uop->rd] = regs[uop->rs1] ^ uop->imm;
                    break;
                }
                case UOP_SRLI: {
                    regs[uop->rd] = regs[uop->rs1] >> uop->imm;
                    break;
                }
                case UOP_SRAI: {
                    regs[uop->rd] = core_sra32(regs[uop->rs1], uop->imm);
                    break;
                }
                case UOP_ORI: {
                    regs[uop->rd] = regs[uop->rs1] | uop->imm;
                    break;
                }
                case UOP_ANDI: {
                    regs[uop->rd] = regs[uop->rs1] & uop->imm;
                    break;
                }
                case UOP_LW: {
                    addr = regs[uop->rs1] + uop->imm;
                    mem_addr = addr - mem_base;
                    if (!CORE_ADDR_IS_ALIGN(addr, 4U)) {
                        goto _fallback;
                    }
                    if ((mem_size >= 4U) && (mem_addr <= (mem_size - 4U))) {
                        val = core_load32(mem + mem_addr);
                    } else if (CORE_ADDR_IS_IN_BIN(core, addr, 4U)) {
                        val = core_load32(core->bin->image + addr);
                    } else {
                        goto _fallback;
                    }
                    if (uop->rd != 0U) {
                        regs[uop->rd] = val;
                    }
                    break;
                }
                case UOP_LOAD: {
                    addr = regs[uop->rs1] + uop->imm;
                    mem_addr = addr - mem_base;
                    w = 1U << (uop->rs2 & 0x3U);
                    if (!CORE_ADDR_IS_ALIGN(addr, w)) {
                        goto _fallback;
                    }
                    if ((mem_size >= w) && (mem_addr <= (mem_size - w))) {
                        val = loop_load_elem(mem + mem_addr, uop->rs2);
                    } else if (CORE_ADDR_IS_IN_BIN(core, addr, w)) {
                        val = loop_load_elem(core->bin->image + addr, uop->rs2);
                    } else {
                        goto _fallback;
                    }
                    if (uop->rd != 0U) {
                        regs[uop->rd] = val;
                    }
                    break;
                }
                case UOP_SW: {
                    addr = regs[uop->rs1] + uop->imm;
                    mem_addr = addr - mem_base;
                    if (CORE_ADDR_IS_ALIGN(addr, 4U) && (mem_size >= 4U)
                        && (mem_addr <= (mem_size - 4U))) {
                        core_store32(mem + mem_addr, regs[uop->rs2]);
                    } else {
                        goto _fallback;
                    }
                    break;
                }
                case UOP_STORE: {
                    addr = regs[uop->rs1] + uop->imm;
                    mem_addr = addr - mem_base;
                    w = 1U << uop->rd;
                    if (CORE_ADDR_IS_ALIGN(addr, w) && (mem_size >= w)
                        && (mem_addr <= (mem_size - w))) {
                        if (w == 1U) {
                            core_store8(mem + mem_addr, regs[uop->rs2]);
                        } else {
                            core_store16(mem + mem_addr, regs[uop->rs2]);
                        }
                    } else {
                        goto _fallback;
                    }
                    break;
                }
                case UOP_LUI: {
                    regs[uop->rd] = uop->imm;
                    break;
                }
                case UOP_BR: {
                    br_rd = uop->rd;
                    if (instr_branch_taken((mr_uint8_t)(br_rd & 0x7U),
                                           regs[uop->rs1], regs[uop->rs2])) {
                        k = (mr_uint32_t)(uop - uops);
                        if ((br_rd & 0x80U) != 0U) {
                            CORE_REG_PC(core) = uop->imm;
                            return retired + k + 1U - skipped;
                        }
                        skipped += (uop->imm - k - 1U);
                        uop = uops + uop->imm;
                        continue;
                    }
                    break;
                }
                default: {
                    goto _fallback;
                }
            }
            uop++;
        }

        /* Check loop branch and count retired instructions */
        retired += (mr_uint32_t)desc->instr_count - skipped;
        if (!instr_branch_taken(desc->branch_funct3, regs[desc->r0],
                                regs[desc->r1])) {
            CORE_REG_PC(core) = desc->branch_pc + desc->branch_len;
            return retired;
        }

        /* Yield on pending interrupt */
        if ((irq_en != 0U) && (core->irq_dirty != 0U)) {
            break;
        }
    }
    return retired;

_fallback:
    /* Resume at the unexecuted instruction */
    k = (mr_uint32_t)(uop - uops);
    CORE_REG_PC(core) = loop_uop_pc(desc, pc_offs, k);
    return retired + loop_fault_retired(desc, k, skipped);
}

static mr_uint32_t exec_loop_cached(core_t *core, const loop_desc_t *desc,
                                    const loop_uop_t *uops,
                                    const mr_uint8_t *pc_offs,
                                    mr_uint32_t budget, mr_uint32_t irq_en) {
    mr_uint32_t max_iters, rem_iters, n, w, k, bytes, byte_off;
    mr_uint32_t cur, end, addr0, addr1, off0, off1, val, acc, gap;
    const mr_uint8_t *src;
    mr_bool_t src_in_mem;
    mr_uint8_t *dst;

    /* Dispatch decoded loops */
    if (desc->kind == LOOP_KIND_DECODED) {
        return exec_loop_decoded(core, desc, uops, pc_offs, budget, irq_en);
    }
    max_iters = budget / desc->instr_count;
    if (max_iters == 0U) {
        return 0U;
    }
    cur = CORE_REG_X(core, desc->u.idiom.cmp_reg);
    end = CORE_REG_X(core, desc->u.idiom.r3);

    /* The counter branch was taken */
    if (desc->kind == LOOP_KIND_DELAY) {
        rem_iters = (desc->u.idiom.off0 < 0) ? (cur - end) : (end - cur);
        n = (rem_iters < max_iters) ? rem_iters : max_iters;
        CORE_REG_X(core, desc->r0)
            = (desc->u.idiom.off0 < 0) ? (cur - n) : (cur + n);
        if (n == rem_iters) {
            CORE_REG_PC(core) = desc->branch_pc + desc->branch_len;
        }
        return n * desc->instr_count;
    }

    /* Limit the batch before checking memory bounds */
    rem_iters = loop_rem_iters_step(cur, end, desc->branch_funct3,
                                    desc->u.idiom.width_shift);
    if (rem_iters == 0U) {
        return 0U;
    }
    if ((max_iters > (LOOP_IRQ_MAX_BYTES >> desc->u.idiom.width_shift))
        && (irq_en != 0U)) {
        max_iters = LOOP_IRQ_MAX_BYTES >> desc->u.idiom.width_shift;
    }
    n = (rem_iters < max_iters) ? rem_iters : max_iters;
    w = 1U << desc->u.idiom.width_shift;
    addr0 = CORE_REG_X(core, desc->r0) + (mr_uint32_t)desc->u.idiom.off0;
    if (!CORE_ADDR_IS_ALIGN(addr0, w)) {
        return 0U;
    }

    /* Map the whole span before changing guest state */
    off0 = CORE_ADDR_MEM(core, addr0);
    src_in_mem = (n <= ((core->mem_size - off0) >> desc->u.idiom.width_shift))
              && (off0 <= core->mem_size);
    if (src_in_mem) {
        src = core->mem + off0;
    } else if ((desc->kind != LOOP_KIND_FILL) && (addr0 <= core->bin->size)
               && (n <= ((core->bin->size - addr0)
                         >> desc->u.idiom.width_shift))) {
        src = core->bin->image + addr0;
    } else {
        return 0U;
    }
    bytes = n << desc->u.idiom.width_shift;
    switch (desc->kind) {
        case LOOP_KIND_FILL: {
            /* Perform bulk store */
            dst = core->mem + off0;
            val = CORE_REG_X(core, desc->r1);
            if ((w == 1U) && (n >= LOOP_BULK_MIN_BYTES)) {
                mr_memset(dst, (int)(val & 0xffU), (mr_size_t)n);
            } else if (w == 1U) {
                for (k = 0U; k < n; k++) {
                    core_store8(dst + k, val);
                }
            } else if (w == 2U) {
                for (k = 0U; k < n; k++) {
                    core_store16(dst + (k << 1), val);
                }
            } else {
                for (k = 0U; k < n; k++) {
                    core_store32(dst + (k << 2), val);
                }
            }
            break;
        }
        case LOOP_KIND_SUM: {
            /* Accumulate elements */
            acc = CORE_REG_X(core, desc->u.idiom.r2);
            val = 0U;
            for (k = 0U; k < n; k++) {
                val = loop_load_elem(src + (k << desc->u.idiom.width_shift),
                                     desc->u.idiom.load_funct3);
                acc += val;
            }

            /* Commit value and accumulator */
            CORE_REG_X(core, desc->r1) = val;
            CORE_REG_X(core, desc->u.idiom.r2) = acc;
            break;
        }
        case LOOP_KIND_COPY: {
            /* Copy aligned source into RAM */
            addr1
                = CORE_REG_X(core, desc->r1) + (mr_uint32_t)desc->u.idiom.off1;

            /* Check alignment and destination bounds */
            if (!CORE_ADDR_IS_ALIGN(addr1, w)) {
                return 0U;
            }
            off1 = CORE_ADDR_MEM(core, addr1);
            if ((off1 > core->mem_size)
                || (n
                    > ((core->mem_size - off1) >> desc->u.idiom.width_shift))) {
                return 0U;
            }
            dst = core->mem + off1;

            /* Copy overlapping ranges in guest order */
            gap = (off1 >= off0) ? (off1 - off0) : (off0 - off1);
            if ((bytes >= LOOP_BULK_MIN_BYTES)
                && (!src_in_mem || (gap >= bytes))) {
                mr_memcpy(dst, src, (mr_size_t)bytes);
            } else {
                for (k = 0U; k < n; k++) {
                    byte_off = k << desc->u.idiom.width_shift;
                    if (w == 1U) {
                        core_store8(dst + byte_off, core_load8(src + byte_off));
                    } else if (w == 2U) {
                        core_store16(dst + byte_off,
                                     core_load16(src + byte_off));
                    } else {
                        core_store32(dst + byte_off,
                                     core_load32(src + byte_off));
                    }
                }
            }

            /* Commit last load and destination */
            val = loop_load_elem(dst + ((n - 1U) << desc->u.idiom.width_shift),
                                 desc->u.idiom.load_funct3);
            CORE_REG_X(core, desc->u.idiom.r2) = val;
            CORE_REG_X(core, desc->r1) += bytes;
            break;
        }
        default: {
            return 0U;
        }
    }

    /* Advance pointer and update PC */
    CORE_REG_X(core, desc->r0) += bytes;
    if (n == rem_iters) {
        CORE_REG_PC(core) = desc->branch_pc + desc->branch_len;
    }
    return n * (mr_uint32_t)desc->instr_count;
}

#if defined(MR_USE_COMPONENT_XVM_RISCV32_LOOP_SHARED)
static mr_uint32_t exec_loop_shared(core_t *core, mr_uint32_t branch_pc,
                                    mr_uint32_t branch_len, mr_uint32_t raw,
                                    mr_uint32_t budget, mr_uint32_t irq_en) {
    loop_private_slot_t *hot = &core->loop_hot;
    loop_pool_entry_t *entry = MR_NULL;
    const loop_desc_t *desc;
    mr_uint32_t start, done;

    /* Skip repeated fallbacks, including local hits */
    if ((core->low_yield_skip != 0U) && (core->low_yield_pc == branch_pc)) {
        core->low_yield_skip--;
        return 0U;
    }

    /* Reuse short loops without locking */
    if (hot->desc.branch_pc != branch_pc) {
        entry = loop_pool_acquire(core, branch_pc, branch_len, raw);
    }
    if (entry) {
        desc = &entry->desc;
        start = desc->u.dec.uop_start;
        done
            = exec_loop_decoded(core, desc, &__loop_pool.arena_uops[start],
                                &__loop_pool.arena_offs[start], budget, irq_en);
    } else if (hot->desc.branch_pc == branch_pc) {
        desc = &hot->desc;
        done = exec_loop_cached(core, desc, hot->uops, hot->offs, budget,
                                irq_en);
    } else {
        return 0U;
    }

    /* Back off zero-progress and early-exit loops */
    if ((budget >= desc->instr_count) && (done < desc->instr_count)
        && ((done == 0U)
            || ((CORE_REG_PC(core) != desc->loop_start)
                && (CORE_REG_PC(core) != (branch_pc + branch_len))))) {
        if (core->low_yield_pc != branch_pc) {
            core->low_yield_pc = branch_pc;
            core->low_yield_cnt = 0U;
            core->low_yield_skip = 0U;
        }
        if (++core->low_yield_cnt >= LOOP_LOW_YIELD_LIMIT) {
            core->low_yield_cnt = 0U;
            core->low_yield_skip = LOOP_LOW_YIELD_COOLDOWN;
        }
    } else if (core->low_yield_pc == branch_pc) {
        core->low_yield_cnt = 0U;
    }
    if (entry) {
        loop_pool_release(entry);
    }
    return done;
}
#else
static mr_uint32_t exec_loop_private(core_t *core, mr_uint32_t branch_pc,
                                     mr_uint32_t branch_len, mr_uint32_t raw,
                                     mr_uint32_t budget, mr_uint32_t irq_en) {
    loop_private_slot_t *slot;
    mr_uint32_t i;

    /* Find private loop */
    for (i = 0U; i < MR_CFG_XVM_RISCV32_LOOP_PRIVATE_SLOTS; i++) {
        if (core->loop_slots[i].desc.branch_pc == branch_pc) {
            break;
        }
    }
    if (i == MR_CFG_XVM_RISCV32_LOOP_PRIVATE_SLOTS) {
        if (loop_private_miss_hit(core, branch_pc)) {
            loop_miss_filter_add(core, branch_pc);
            return 0U;
        }

        /* Decode directly into the replacement slot */
#if (MR_CFG_XVM_RISCV32_LOOP_PRIVATE_SLOTS > 1U)
        i = core->loop_slot_next;
#else
        i = 0U;
#endif /* (MR_CFG_XVM_RISCV32_LOOP_PRIVATE_SLOTS > 1U) */
        slot = &core->loop_slots[i];
        /* Keep a cached inner loop when rejecting its outer loop */
        if ((slot->desc.loop_start >= CORE_REG_PC(core))
            && (slot->desc.branch_pc < branch_pc)) {
            loop_private_record_miss(core, branch_pc);
            return 0U;
        }
        if (!loop_build_one_pass(core, &slot->desc, slot->uops, slot->offs,
                                 branch_pc, branch_len, raw)) {
            slot->desc.branch_pc = MR_UINT32_MAX;
            loop_private_record_miss(core, branch_pc);
            return 0U;
        }
    }
#if (MR_CFG_XVM_RISCV32_LOOP_PRIVATE_SLOTS > 1U)
    core->loop_slot_next = (mr_uint8_t)(i ^ 1U);
#endif /* (MR_CFG_XVM_RISCV32_LOOP_PRIVATE_SLOTS > 1U) */
    slot = &core->loop_slots[i];
    return exec_loop_cached(core, &slot->desc, slot->uops, slot->offs, budget,
                            irq_en);
}
#endif /* defined(MR_USE_COMPONENT_XVM_RISCV32_LOOP_SHARED) */

static mr_uint32_t exec_loop_accelerate(core_t *core, mr_uint32_t branch_pc,
                                        mr_uint32_t branch_len, mr_uint32_t raw,
                                        mr_uint32_t budget) {
    mr_uint32_t irq_en;

    /* Skip pending interrupts */
    irq_en = exec_irq_enabled(core);
    if ((irq_en != 0U) && (core->irq_dirty != 0U)) {
        return 0U;
    }
#if defined(MR_USE_COMPONENT_XVM_RISCV32_LOOP_SHARED)
    return exec_loop_shared(core, branch_pc, branch_len, raw, budget, irq_en);
#else
    return exec_loop_private(core, branch_pc, branch_len, raw, budget, irq_en);
#endif /* defined(MR_USE_COMPONENT_XVM_RISCV32_LOOP_SHARED) */
}
#endif /* defined(MR_USE_COMPONENT_XVM_RISCV32_LOOP_ACCEL) */

MR_INLINE void instr_jump(core_t *core, mr_uint32_t raw, mr_uint32_t instr_len,
                          mr_uint32_t imm, mr_uint32_t *pc, mr_uint32_t *cur_i,
                          mr_uint32_t timer_at, mr_bool_t debug_active) {
    mr_uint32_t branch_pc = *pc;

    /* Update PC */
    *pc = branch_pc + imm;
#if defined(MR_USE_COMPONENT_XVM_RISCV32_LOOP_ACCEL)
    /* Check loop acceleration budget */
    if (((mr_int32_t)imm < 0) && !debug_active && (timer_at > *cur_i)
        && ((timer_at - *cur_i) >= (((branch_pc - *pc + 3U) >> 2) + 2U))
        && !loop_miss_filter_hit(core, branch_pc)) {
        CORE_REG_PC(core) = *pc;
        *cur_i += exec_loop_accelerate(core, branch_pc, instr_len, raw,
                                       timer_at - *cur_i - 1U);
        *pc = CORE_REG_PC(core);
    }
#else
    (void)core;
    (void)raw;
    (void)instr_len;
    (void)cur_i;
    (void)timer_at;
    (void)debug_active;
#endif /* defined(MR_USE_COMPONENT_XVM_RISCV32_LOOP_ACCEL) */
}

MR_INLINE int instr_exec_system(core_t *core, mr_uint32_t raw,
                                mr_uint32_t instr_len) {
    mr_uint32_t funct3, rd, rs1_idx, csr_addr;
    mr_uint32_t old_val, new_val, mstatus;
    int ret;

    /* Decode SYSTEM fields */
    funct3 = INSTR_FUNCT3(raw);
    rd = INSTR_RD(raw);
    rs1_idx = INSTR_RS1(raw);
    csr_addr = INSTR_CSR(raw);

    /* Handle trap and return instructions */
    if (funct3 == 0x0U) {
        if ((rd != 0U) || (rs1_idx != 0U)) {
            core->trap_mtval = raw;
            return -MR_XVM_EXCEPT_NR_ILLEGAL;
        }
        switch (csr_addr) {
            /* ECALL */
            case 0x000U: {
                CORE_REG_PC(core) += instr_len;
                return TRAP_TYPE_SYSCALL;
            }
            /* EBREAK */
            case 0x001U: {
                return -MR_XVM_EXCEPT_NR_BREAK;
            }
            /* MRET */
            case 0x302U: {
                mstatus = CORE_REG_MSTATUS(core);
                if (mstatus & REG_MSTATUS_MPIE) {
                    mstatus |= REG_MSTATUS_MIE;
                } else {
                    mstatus &= ~REG_MSTATUS_MIE;
                }
                mstatus |= REG_MSTATUS_MPIE;
                mstatus = (mstatus & ~REG_MSTATUS_MPP_MASK) | REG_MSTATUS_MPP_M;
                CORE_REG_MSTATUS(core) = mstatus;
                CORE_REG_PC(core)
                    = CORE_REG_MEPC(core) & ~(CORE_INSTR_ALIGN - 1U);
                return TRAP_TYPE_NONE;
            }
            default: {
                core->trap_mtval = raw;
                return -MR_XVM_EXCEPT_NR_ILLEGAL;
            }
        }
    }

    /* Execute CSR read-modify-write */
    old_val = 0U;
    switch (funct3) {
        /* CSRRW */
        case 0x1U:
        /* CSRRWI */
        case 0x5U: {
            if (rd != 0U) {
                ret = xvm_riscv32_csr_load(core, csr_addr, &old_val);
                if (ret != 0) {
                    core->trap_mtval = raw;
                    return ret;
                }
            }
            new_val = (funct3 == 0x1U) ? CORE_REG_X(core, rs1_idx) : rs1_idx;
            ret = xvm_riscv32_csr_store(core, csr_addr, new_val);
            if (ret != 0) {
                core->trap_mtval = raw;
                return ret;
            }
            break;
        }
        /* CSRRS */
        case 0x2U:
        /* CSRRSI */
        case 0x6U: {
            ret = xvm_riscv32_csr_load(core, csr_addr, &old_val);
            if (ret != 0) {
                core->trap_mtval = raw;
                return ret;
            }
            if (rs1_idx != 0U) {
                new_val
                    = (funct3 == 0x2U) ? CORE_REG_X(core, rs1_idx) : rs1_idx;
                ret = xvm_riscv32_csr_store(core, csr_addr, old_val | new_val);
                if (ret != 0) {
                    core->trap_mtval = raw;
                    return ret;
                }
            }
            break;
        }
        /* CSRRC */
        case 0x3U:
        /* CSRRCI */
        case 0x7U: {
            ret = xvm_riscv32_csr_load(core, csr_addr, &old_val);
            if (ret != 0) {
                core->trap_mtval = raw;
                return ret;
            }
            if (rs1_idx != 0U) {
                new_val
                    = (funct3 == 0x3U) ? CORE_REG_X(core, rs1_idx) : rs1_idx;
                ret = xvm_riscv32_csr_store(core, csr_addr, old_val & ~new_val);
                if (ret != 0) {
                    core->trap_mtval = raw;
                    return ret;
                }
            }
            break;
        }
        default: {
            core->trap_mtval = raw;
            return -MR_XVM_EXCEPT_NR_ILLEGAL;
        }
    }
    if (rd != 0U) {
        CORE_REG_X(core, rd) = old_val;
    }
    CORE_REG_PC(core) += instr_len;
    return TRAP_TYPE_NONE;
}

MR_INLINE int instr_exec(core_t *core, mr_uint32_t raw, mr_uint32_t instr_len,
                         mr_uint32_t *pc, mr_uint32_t *cur_i,
                         mr_uint32_t *counter_base_i, mr_uint32_t *irq_en,
                         mr_uint32_t *timer_at, mr_uint32_t step,
                         mr_bool_t debug_active) {
    mr_uint32_t opcode, rd, target, funct3;
    int trap;

    /* Fast dispatch for hot RV32IM opcodes */
    opcode = INSTR_OPCODE(raw);
    if (opcode == 0b0010011U) {
        /* OP-IMM: immediate arithmetic */
        trap = instr_exec_op_imm(core, raw);
        if (trap == TRAP_TYPE_NONE) {
            *pc += instr_len;
        }
        return trap;
    }
    if (opcode == 0b0110011U) {
        /* OP: arithmetic and M extension */
        trap = instr_exec_op(core, raw);
        if (trap == TRAP_TYPE_NONE) {
            *pc += instr_len;
        }
        return trap;
    }
    if (opcode == 0b0000011U) {
        /* LOAD: LB/LH/LW/LBU/LHU */
        trap = instr_exec_load(core, raw, *pc, *cur_i, counter_base_i);
        if (trap == TRAP_TYPE_NONE) {
            *pc += instr_len;
        }
        return trap;
    }
    if (opcode == 0b0100011U) {
        /* STORE: SB/SH/SW */
        trap = instr_exec_store(core, raw, *pc, *cur_i, counter_base_i,
                                timer_at, step);
        if (trap == TRAP_TYPE_NONE) {
            *pc += instr_len;
        }
        return trap;
    }
    if (opcode == 0b1100011U) {
        /* BRANCH: BEQ/BNE/BLT/BGE/BLTU/BGEU */
        funct3 = INSTR_FUNCT3(raw);
        if ((funct3 == 0x2U) || (funct3 == 0x3U)) {
            core->trap_mtval = raw;
            return -MR_XVM_EXCEPT_NR_ILLEGAL;
        }
        if (instr_branch_taken(funct3, CORE_REG_X(core, INSTR_RS1(raw)),
                               CORE_REG_X(core, INSTR_RS2(raw)))) {
            instr_jump(core, raw, instr_len, INSTR_B_IMM(raw), pc, cur_i,
                       *timer_at, debug_active);
        } else {
            *pc += instr_len;
        }
        return TRAP_TYPE_NONE;
    }

    switch (opcode) {
        /* JAL (J-type) */
        case 0b1101111U: {
            rd = INSTR_RD(raw);
            if (rd != 0U) {
                CORE_REG_X(core, rd) = *pc + instr_len;
                *pc += INSTR_J_IMM(raw);
            } else {
                instr_jump(core, raw, instr_len, INSTR_J_IMM(raw), pc, cur_i,
                           *timer_at, debug_active);
            }
            return TRAP_TYPE_NONE;
        }
        /* JALR (I-type) */
        case 0b1100111U: {
            if (INSTR_FUNCT3(raw) != 0x0U) {
                core->trap_mtval = raw;
                return -MR_XVM_EXCEPT_NR_ILLEGAL;
            }
            target
                = (CORE_REG_X(core, INSTR_RS1(raw)) + INSTR_I_IMM(raw)) & ~1U;
            rd = INSTR_RD(raw);
            if (rd != 0U) {
                CORE_REG_X(core, rd) = *pc + instr_len;
            }
            *pc = target;
            return TRAP_TYPE_NONE;
        }
        /* LUI (U-type) */
        case 0b0110111U: {
            rd = INSTR_RD(raw);
            if (rd != 0U) {
                CORE_REG_X(core, rd) = INSTR_U_IMM(raw);
            }
            *pc += instr_len;
            return TRAP_TYPE_NONE;
        }
        /* AUIPC (U-type) */
        case 0b0010111U: {
            rd = INSTR_RD(raw);
            if (rd != 0U) {
                CORE_REG_X(core, rd) = *pc + INSTR_U_IMM(raw);
            }
            *pc += instr_len;
            return TRAP_TYPE_NONE;
        }
        /* SYSTEM: ECALL/EBREAK/MRET/CSR */
        case 0b1110011U: {
            CORE_REG_PC(core) = *pc;
            exec_counter_flush(core, *cur_i, counter_base_i);
            trap = instr_exec_system(core, raw, instr_len);
            *pc = CORE_REG_PC(core);
            if (trap == TRAP_TYPE_NONE) {
                *irq_en = exec_irq_enabled(core);
                *timer_at = exec_timer_at(core, *counter_base_i, step);
                if (*irq_en != 0U) {
                    core->irq_dirty = 1U;
                }
            }
            return trap;
        }
        /* FENCE */
        case 0b0001111U: {
            *pc += instr_len;
            return TRAP_TYPE_NONE;
        }
        default: {
            core->trap_mtval = raw;
            return -MR_XVM_EXCEPT_NR_ILLEGAL;
        }
    }
}

mr_xvm_return_t xvm_riscv32_exec_run(mr_xvm_t *xvm, core_t *core,
                                     mr_xvm_event_t *event, mr_uint32_t step) {
    mr_uint32_t i, counter_base_i, irq_en, timer_at, except_nr;
    mr_uint32_t pc, raw, instr_len;
    const mr_uint8_t *image;
    mr_bool_t debug_active;
    mr_size_t image_size;
    int trap;

#if defined(MR_USE_COMPONENT_XVM_DEBUG)
    debug_active = (xvm->debug.breaktable.num != 0U);
#else
    (void)xvm;
    debug_active = MR_FALSE;
#endif /* defined(MR_USE_COMPONENT_XVM_DEBUG) */

    /* Write back syscall result */
    xvm_riscv32_syscall_writeback(core);

    /* Cache image, PC and timer state */
    image = core->bin->image;
    image_size = core->bin->size;
    pc = CORE_REG_PC(core);
    counter_base_i = 0U;
    irq_en = exec_irq_enabled(core);
    timer_at = exec_timer_at(core, 0U, step);

    /* Fetch, decode and execute instructions */
    for (i = 0U; i < step; i++) {
        /* Check interrupts on timer or state change */
        if ((i >= timer_at) || ((irq_en != 0U) && (core->irq_dirty != 0U))) {
            CORE_REG_PC(core) = pc;
            exec_counter_flush(core, i, &counter_base_i);
            core->irq_dirty = 0U;
            if (xvm_riscv32_interrupt_enter(core)) {
                pc = CORE_REG_PC(core);
                counter_base_i = i + 1U;
                irq_en = 0U;
                timer_at = step;
                continue;
            }
            timer_at = exec_timer_at(core, counter_base_i, step);
        }

#if defined(MR_USE_COMPONENT_XVM_DEBUG)
        /* Fast-path breakpoint check */
        if (debug_active && mr_xvm_debug_break_hit(xvm, pc)) {
            CORE_REG_PC(core) = pc;
            exec_counter_flush(core, i, &counter_base_i);
            event->except.nr = MR_XVM_EXCEPT_NR_BREAK;
            return MR_XVM_RETURN_EXCEPT;
        }
#endif /* defined(MR_USE_COMPONENT_XVM_DEBUG) */

        /* Fetch instruction */
        trap = instr_fetch(core, image, image_size, pc, &raw, &instr_len);
        if (trap != 0) {
            CORE_REG_PC(core) = pc;
            exec_counter_flush(core, i, &counter_base_i);
            except_nr = (mr_uint32_t)-trap;

            /* Enter trap */
            if (xvm_riscv32_trap_enter(core, except_nr, core->trap_mtval)) {
                pc = CORE_REG_PC(core);
                counter_base_i = i + 1U;
                irq_en = 0U;
                timer_at = step;
                continue;
            }
            event->except.nr = except_nr;
            return MR_XVM_RETURN_EXCEPT;
        }

        /* Decode and execute instruction */
        trap = instr_exec(core, raw, instr_len, &pc, &i, &counter_base_i,
                          &irq_en, &timer_at, step, debug_active);
        if (trap == 0) {
            continue;
        }

        /* Flush PC and counters before trap */
        CORE_REG_PC(core) = pc;
        exec_counter_flush(core, i, &counter_base_i);

        /* Handle exception */
        if (trap < 0) {
            except_nr = (mr_uint32_t)-trap;

            /* Enter trap for non-break exception */
            if (except_nr != MR_XVM_EXCEPT_NR_BREAK) {
                if (xvm_riscv32_trap_enter(core, except_nr, core->trap_mtval)) {
                    pc = CORE_REG_PC(core);
                    counter_base_i = i + 1U;
                    irq_en = 0U;
                    timer_at = step;
                    continue;
                }
            }

            /* Return exception event */
            event->except.nr = except_nr;
            return MR_XVM_RETURN_EXCEPT;
        }

        /* Handle syscall */
        return xvm_riscv32_syscall_handle(core, event);
    }

    /* Flush PC, counters and step count */
    CORE_REG_PC(core) = pc;
    exec_counter_flush(core, i, &counter_base_i);
    event->none.step = i;
    return MR_XVM_RETURN_NONE;
}
#endif /* defined(MR_USE_COMPONENT_XVM_RISCV32) */
