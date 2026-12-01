    .syntax unified
    .arm
    .global _start
_start:
    @ 0. Ensure /dev exists in initramfs: mkdir("/dev", 0755)
    adr r0, devdir
    ldr r1, =0755
    mov r7, #39                 @ __NR_mkdir
    svc #0

    @ 1. mknod("/dev/kmsg", S_IFCHR|0666, makedev(1,11)) + dup2 onto fds 0, 1, 2
    adr r0, kmsgpath
    ldr r1, =0x21B6
    ldr r2, =267                @ (1 << 8) | 11
    mov r7, #14                 @ __NR_mknod
    svc #0

    adr r0, kmsgpath
    mov r1, #1                  @ O_WRONLY
    mov r2, #0
    mov r7, #5                  @ __NR_open
    svc #0
    mov r4, r0
    cmp r4, #0
    blt 1f
    mov r0, r4
    mov r1, #0
    mov r7, #63                 @ __NR_dup2
    svc #0
    mov r0, r4
    mov r1, #1
    mov r7, #63
    svc #0
    mov r0, r4
    mov r1, #2
    mov r7, #63
    svc #0
    cmp r4, #2
    ble 1f
    mov r0, r4
    mov r7, #6                  @ __NR_close
    svc #0
1:
    @ 2. Clear BCB in OTA/MISC (mmcblk0p11 = blk 259:3) + fsync + close
    adr r0, miscpath
    ldr r1, =0x6180             @ S_IFBLK | 0600
    ldr r2, =66307              @ (259 << 8) | 3
    mov r7, #14                 @ __NR_mknod
    svc #0

    adr r0, miscpath
    mov r1, #1                  @ O_WRONLY
    mov r2, #0
    mov r7, #5                  @ __NR_open
    svc #0
    mov r5, r0
    cmp r5, #0
    blt 2f
    mov r0, r5
    adr r1, zeros64
    mov r2, #64
    mov r7, #4                  @ __NR_write
    svc #0
    mov r0, r5
    mov r7, #118                @ __NR_fsync
    svc #0
    mov r0, r5
    mov r7, #6                  @ __NR_close
    svc #0
2:
    @ 3. mknod("/dev/portcache", S_IFBLK|0600, makedev(259,11)) [mmcblk0p19 = CACHE]
    adr r0, cachepath
    ldr r1, =0x6180             @ S_IFBLK | 0600
    ldr r2, =66315              @ (259 << 8) | 11
    mov r7, #14                 @ __NR_mknod
    svc #0

    @ Seek to offset 512 (slot 8), write 128 B (slot 8 = E1-STUB, slot 9 = 64 zeros), fsync, close
    adr r0, cachepath
    mov r1, #1                  @ O_WRONLY
    mov r2, #0
    mov r7, #5                  @ __NR_open
    svc #0
    mov r6, r0
    cmp r6, #0
    blt 3f
    mov r0, r6
    mov r1, #512                @ slot 8 = 8 * 64
    mov r2, #0                  @ SEEK_SET
    mov r7, #19                 @ __NR_lseek
    svc #0
    mov r0, r6
    adr r1, stub_payload        @ 64B slot 8 + 64B zeros64 (clears slot 9)
    mov r2, #128
    mov r7, #4                  @ __NR_write
    svc #0
    mov r0, r6
    mov r7, #118                @ __NR_fsync
    svc #0
    mov r0, r6
    mov r7, #6                  @ __NR_close
    svc #0
3:
    @ 4. execve("/init.real", {"/init", NULL}, {NULL})
    adr r0, realpath
    adr r3, arg0
    sub sp, sp, #8
    str r3, [sp]
    mov r1, #0
    str r1, [sp, #4]
    mov r1, sp
    add r2, sp, #4
    mov r7, #11                 @ __NR_execve
    svc #0

    @ 5. Reached ONLY if execve() failed: write E1-EXECFAIL into slot 9 (offset 576) + fsync
    adr r0, cachepath
    mov r1, #1
    mov r2, #0
    mov r7, #5
    svc #0
    mov r6, r0
    cmp r6, #0
    blt 4f
    mov r0, r6
    mov r1, #576                @ slot 9 = 9 * 64
    mov r2, #0
    mov r7, #19
    svc #0
    mov r0, r6
    adr r1, execfail_msg
    mov r2, #64
    mov r7, #4
    svc #0
    mov r0, r6
    mov r7, #118
    svc #0
4:
    mov r7, #29                 @ __NR_pause
    svc #0
    b 4b

    .ltorg
    .balign 4
devdir:       .asciz "/dev"
    .balign 4
kmsgpath:     .asciz "/dev/kmsg"
    .balign 4
miscpath:     .asciz "/dev/misc"
    .balign 4
cachepath:    .asciz "/dev/portcache"
    .balign 4
realpath:     .asciz "/init.real"
    .balign 4
arg0:         .asciz "/init"
    .balign 4
stub_payload:
    .ascii "E1-STUB: portcache(259,11) ready, pre-execve\n"
    .space 19                   @ 45 + 19 = 64 bytes (slot 8)
zeros64:
    .space 64                   @ 64 zero bytes (clears BCB and zeroes slot 9)
    .balign 4
execfail_msg:
    .ascii "E1-EXECFAIL: execve(/init.real) returned error\n"
    .space 17                   @ 47 + 17 = 64 bytes (slot 9 on execve failure)
