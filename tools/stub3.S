    .syntax unified
    .arm
    .global _start
_start:
    @ mknod("/dev/kmsg", S_IFCHR|0666, makedev(1,11))
    adr r0, kmsgpath
    ldr r1, =0x21B6
    ldr r2, =267
    mov r7, #14
    svc #0
    @ open("/dev/kmsg", O_WRONLY)
    adr r0, kmsgpath
    mov r1, #1
    mov r2, #0
    mov r7, #5
    svc #0
    mov r4, r0
    cmp r4, #0
    blt 1f
    @ dup2(kmsg, 0), dup2(kmsg, 1), dup2(kmsg, 2)
    mov r0, r4
    mov r1, #0
    mov r7, #63
    svc #0
    mov r0, r4
    mov r1, #1
    mov r7, #63
    svc #0
    mov r0, r4
    mov r1, #2
    mov r7, #63
    svc #0
1:
    @ clear BCB in MISC (mmcblk0p11)
    adr r0, miscpath
    ldr r1, =0x6180
    ldr r2, =(259*256+3)
    mov r7, #14
    svc #0
    adr r0, miscpath
    mov r1, #1
    mov r2, #0
    mov r7, #5
    svc #0
    mov r5, r0
    cmp r5, #0
    blt 2f
    mov r0, r5
    adr r1, zeros
    mov r2, #32
    mov r7, #4
    svc #0
2:
    @ execve("/init.real", {"/init.real", NULL}, NULL)
    adr r0, realpath
    sub sp, sp, #8
    str r0, [sp]
    mov r1, #0
    str r1, [sp, #4]
    mov r1, sp
    mov r2, #0
    mov r7, #11
    svc #0
3:
    mov r7, #29
    svc #0
    b 3b
kmsgpath: .asciz "/dev/kmsg"
miscpath: .asciz "/dev/misc"
realpath: .asciz "/init.real"
zeros:    .space 32
