    .syntax unified
    .arm
    .global _start
_start:
    @ mknod("/dev/misc", S_IFBLK|0600, makedev(259,3))   [MISC/OTA = mmcblk0p11]
    adr r0, miscpath
    ldr r1, =0x6180
    ldr r2, =(259*256+3)
    mov r7, #14
    svc #0
    @ open("/dev/misc", O_WRONLY) and write BCB command "boot-recovery"
    adr r0, miscpath
    mov r1, #1
    mov r2, #0
    mov r7, #5
    svc #0
    mov r4, r0
    cmp r4, #0
    blt 1f
    mov r0, r4
    adr r1, bcb
    mov r2, #32
    mov r7, #4
    svc #0
1:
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
2:
    mov r7, #29
    svc #0
    b 2b
miscpath: .asciz "/dev/misc"
realpath: .asciz "/init.real"
bcb:      .ascii "boot-recovery"
          .space 19
