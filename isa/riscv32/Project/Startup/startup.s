    .section .text.init, "ax", @progbits
    .align 2
    .globl _start
    .type _start, @function

_start:
    /* Set SP to 16-byte aligned stack top */
    la sp, _stack_top

    /* Initialize GP without linker relaxation */
.option push
.option norelax
    la gp, __global_pointer$
.option pop

    /* Configure vectored trap mode: mtvec = _vector_table | 0x1 */
.option push
.option arch, +zicsr
    la t0, _vector_table
    ori t0, t0, 0x1
    csrw mtvec, t0
.option pop

    /* Copy initialized .data from FLASH to RAM */
    la t0, _sidata
    la t1, _sdata
    la t2, _edata
copy_data_loop:
    bgeu t1, t2, zero_bss
    lw t3, 0(t0)
    sw t3, 0(t1)
    addi t0, t0, 4
    addi t1, t1, 4
    j copy_data_loop

    /* Zero-initialize .bss */
zero_bss:
    la t0, _sbss
    la t1, _ebss
zero_bss_loop:
    bgeu t0, t1, call_main
    sw zero, 0(t0)
    addi t0, t0, 4
    j zero_bss_loop

    /* Initialize system and enter C main (return code stays in a0) */
call_main:
    call SystemInit
    call main

    /* Exit XVM cleanly via syscall 0 (MR_XVM_RETURN_EXIT) */
    .globl _exit
_exit:
    li a7, 0
    ecall
    j _exit

    /* ---- Interrupt vector table (RISC-V vectored mode, 4 bytes/slot) ---- */
    .section .vector, "ax", @progbits
    .align 2
.option push
.option norvc
_vector_table:
    j HardFault_Handler             /*  0: Synchronous exceptions */
    j HardFault_Handler             /*  1: Reserved */
    j HardFault_Handler             /*  2: Reserved */
    j MachineSoftware_Handler       /*  3: Machine Software Interrupt (CLINT MSIP) */
    j HardFault_Handler             /*  4: Reserved */
    j HardFault_Handler             /*  5: Reserved */
    j HardFault_Handler             /*  6: Reserved */
    j MachineTimer_Handler          /*  7: Machine Timer Interrupt (CLINT MTIP) */
    j HardFault_Handler             /*  8: Reserved */
    j HardFault_Handler             /*  9: Reserved */
    j HardFault_Handler             /* 10: Reserved */
    j MachineExternal_Handler       /* 11: Machine External Interrupt (PLIC MEIP) */
.option pop

    /* ---- Caller-saved context wrapper for C interrupt handlers ---- */
    .macro IRQ_WRAPPER entry_name, c_handler
    .section .text.trap.\entry_name, "ax", @progbits
    .align 2
    .type \entry_name, @function
\entry_name:
    addi sp, sp, -64
    sw ra,  0(sp)
    sw t0,  4(sp)
    sw t1,  8(sp)
    sw t2, 12(sp)
    sw t3, 16(sp)
    sw t4, 20(sp)
    sw t5, 24(sp)
    sw t6, 28(sp)
    sw a0, 32(sp)
    sw a1, 36(sp)
    sw a2, 40(sp)
    sw a3, 44(sp)
    sw a4, 48(sp)
    sw a5, 52(sp)
    sw a6, 56(sp)
    sw a7, 60(sp)

    call \c_handler

    lw ra,  0(sp)
    lw t0,  4(sp)
    lw t1,  8(sp)
    lw t2, 12(sp)
    lw t3, 16(sp)
    lw t4, 20(sp)
    lw t5, 24(sp)
    lw t6, 28(sp)
    lw a0, 32(sp)
    lw a1, 36(sp)
    lw a2, 40(sp)
    lw a3, 44(sp)
    lw a4, 48(sp)
    lw a5, 52(sp)
    lw a6, 56(sp)
    lw a7, 60(sp)
    addi sp, sp, 64
    mret
    .endm

    IRQ_WRAPPER MachineSoftware_Handler, MSI_Handler
    IRQ_WRAPPER MachineTimer_Handler,    MTI_Handler
    IRQ_WRAPPER MachineExternal_Handler, MEI_Handler

    /* ---- Weak default trap/interrupt handlers ---- */
    .section .text.trap.HardFault_Handler, "ax", @progbits
    .align 2
    .weak HardFault_Handler
    .type HardFault_Handler, @function
HardFault_Handler:
    ebreak
    j HardFault_Handler

    .section .text.trap.MSI_Handler, "ax", @progbits
    .align 2
    .weak MSI_Handler
    .type MSI_Handler, @function
MSI_Handler:
    ret

    .section .text.trap.MTI_Handler, "ax", @progbits
    .align 2
    .weak MTI_Handler
    .type MTI_Handler, @function
MTI_Handler:
    ret

    .section .text.trap.MEI_Handler, "ax", @progbits
    .align 2
    .weak MEI_Handler
    .type MEI_Handler, @function
MEI_Handler:
    ret
