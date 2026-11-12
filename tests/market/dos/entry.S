/* The payload's entry (32-bit flat protected mode, CS = 0x08, data 0x10; the loader jumps here with EBX = the
   offset of its 16-bit way back, selector 0x18, and ESI = the linear address of its text buffer) and its interrupt handlers (bench.c builds the IDT). */
    .code32
    .section .text.start, "ax"
    .globl _start
_start:
    movw $0x10, %ax
    movw %ax, %ds
    movw %ax, %es
    movw %ax, %fs
    movw %ax, %gs
    movw %ax, %ss
    movl $0x400000, %esp            /* the stack: below the payload */
    movl %ebx, ret_far
    movl %esi, result_lin           /* the loader's buffer for the text */
    movl $__bss_start, %edi         /* .bss is not in the flat binary */
    movl $__bss_end, %ecx
    subl %edi, %ecx
    xorl %eax, %eax
    cld
    rep stosb
    call bench_main
back:
    cli
    ljmp *ret_far

    .text
    .globl isr_tick, isr_m, isr_s, isr_fault
isr_tick:
    pushl %eax
    incl ticks
    movb $0x20, %al
    outb %al, $0x20
    popl %eax
    iret
isr_m:
    pushl %eax
    movb $0x20, %al
    outb %al, $0x20
    popl %eax
    iret
isr_s:
    pushl %eax
    movb $0x20, %al
    outb %al, $0xA0
    outb %al, $0x20
    popl %eax
    iret
isr_fault:                          /* an exception: say so in the result, then back to DOS (the loader resets SP) */
    cli
    movl result_lin, %edi
    movl $0x4C554146, (%edi)        /* "FAUL" */
    movl $0x000A2054, 4(%edi)       /* "T \n\0" */
    movw $0x10, %ax
    movw %ax, %ds
    ljmp *ret_far

    .data
    .globl ret_far
ret_far:
    .long 0
    .word 0x18
    .globl result_lin
result_lin:
    .long 0
