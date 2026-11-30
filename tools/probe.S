    .syntax unified
    .arm
    .global _start
_start:
    @ mknod("/dev/kmsg", S_IFCHR|0600, makedev(1,11))
    adr r0, kmsgpath
    ldr r1, =0x2180
    ldr r2, =267
    mov r7, #14
    svc #0
    @ mknod("/dev/cache", S_IFBLK|0600, makedev(259,11))
    adr r0, cachepath
    ldr r1, =0x6180
    ldr r2, =66315
    mov r7, #14
    svc #0
    @ open+write /dev/kmsg
    adr r0, kmsgpath
    mov r1, #1
    mov r2, #0
    mov r7, #5
    svc #0
    mov r4, r0
    cmp r4, #0
    blt 1f
    mov r0, r4
    adr r1, msg
    ldr r2, =msglen
    mov r7, #4
    svc #0
1:
    @ open+write /dev/cache
    adr r0, cachepath
    mov r1, #1
    mov r2, #0
    mov r7, #5
    svc #0
    mov r5, r0
    cmp r5, #0
    blt 2f
    mov r0, r5
    adr r1, msg
    ldr r2, =msglen
    mov r7, #4
    svc #0
2:
    @ reboot(RESTART2, "recovery")
    ldr r0, =0xfee1dead
    ldr r1, =672274793
    ldr r2, =0xA1B2C3D4
    adr r3, recov
    mov r7, #88
    svc #0
3:  mov r7, #29
    svc #0
    b 3b
kmsgpath:  .asciz "/dev/kmsg"
cachepath: .asciz "/dev/cache"
recov:     .asciz "recovery"
msg:       .ascii "PORTINIT-PROBE-OK mknod-path-verified-kernel34 0123456789ABCDEF\n"
msglen = . - msg
