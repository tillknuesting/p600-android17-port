@ Bulletproof self-recovering PID-1 wrapper for Android 17 BOOT (TWRP in RECOVERY).
@ 1. Sets /proc/sys/kernel/panic = 5 so EVEN HARD KERNEL PANICS / OOPS auto-reboot
@    in 5 seconds instead of halting forever.
@ 2. Sets OTA/MISC BCB (mmcblk0p11 = 259:3) to "boot-recovery" + fsync so panic
@    reboots land straight in TWRP with /proc/last_kmsg intact.
@ 3. Creates /dev/kmsg (1:11) + dup2 onto fds 0..2, and /dev/portcache (259:11).
@ 4. Forks a pure-syscall watchdog child (PID 2) that sleeps 60s; if /dev/.a17_adb_ok
@    does not exist, calls sync() + reboot(RESTART2, "recovery") -> TWRP.
@ 5. Parent (PID 1) execve("/init.real", {"/init", NULL}, {NULL}).
    .syntax unified
    .arm
    .text
    .global _start
_start:
    @ 0. Ensure /dev and /proc exist, mount /proc temporarily to set panic_timeout=5
    ldr r0, =devdir
    ldr r1, =0755
    mov r7, #39                 @ __NR_mkdir
    svc #0

    ldr r0, =procdir
    ldr r1, =0755
    mov r7, #39
    svc #0

    ldr r0, =fstype_proc
    ldr r1, =procdir
    ldr r2, =fstype_proc
    mov r3, #0
    mov r4, #0
    mov r7, #21                 @ __NR_mount
    svc #0

    @ write("5\n") -> /proc/sys/kernel/panic (auto-reboot 5s after any kernel panic!)
    ldr r0, =panic_path
    mov r1, #1                  @ O_WRONLY
    mov r2, #0
    mov r7, #5                  @ __NR_open
    svc #0
    mov r4, r0
    cmp r4, #0
    blt 0f
    mov r0, r4
    ldr r1, =panic_val
    mov r2, #2
    mov r7, #4                  @ __NR_write
    svc #0
    mov r0, r4
    mov r7, #6                  @ __NR_close
    svc #0
0:
    @ umount2("/proc", 0) so FirstStageMain's mount("proc", "/proc", ...) succeeds cleanly!
    ldr r0, =procdir
    mov r1, #0
    mov r7, #52                 @ __NR_umount2
    svc #0

    @ 1. Create /dev/kmsg (chr 1:11) and dup2 onto fds 0, 1, 2
    ldr r0, =kmsgpath
    ldr r1, =0x21B6             @ S_IFCHR | 0666
    ldr r2, =267                @ (1 << 8) | 11
    mov r7, #14                 @ __NR_mknod
    svc #0

    ldr r0, =kmsgpath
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
    @ 2. Write "boot-recovery" BCB into OTA/MISC (mmcblk0p11 = blk 259:3) + fsync
    ldr r0, =miscpath
    ldr r1, =0x6180             @ S_IFBLK | 0600
    ldr r2, =66307              @ (259 << 8) | 3
    mov r7, #14                 @ __NR_mknod
    svc #0

    ldr r0, =miscpath
    mov r1, #1                  @ O_WRONLY
    mov r2, #0
    mov r7, #5                  @ __NR_open
    svc #0
    mov r5, r0
    cmp r5, #0
    blt 2f
    mov r0, r5
    ldr r1, =bcb_recovery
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
    @ 3. Create /dev/portcache (CACHE = mmcblk0p19 = blk 259:11), stamp slot 8 + clear slot 9
    ldr r0, =cachepath
    ldr r1, =0x6180
    ldr r2, =66315              @ (259 << 8) | 11
    mov r7, #14
    svc #0

    ldr r0, =cachepath
    mov r1, #1
    mov r2, #0
    mov r7, #5
    svc #0
    mov r6, r0
    cmp r6, #0
    blt 3f
    mov r0, r6
    mov r1, #512                @ slot 8
    mov r2, #0
    mov r7, #19                 @ __NR_lseek
    svc #0
    mov r0, r6
    ldr r1, =stub_payload       @ 64B slot 8 + 64B zeros64
    mov r2, #128
    mov r7, #4
    svc #0
    mov r0, r6
    mov r7, #118                @ __NR_fsync
    svc #0
    mov r0, r6
    mov r7, #6                  @ __NR_close
    svc #0
3:
    @ 4. Fork 60s recovery watchdog child: pid = fork() (__NR_fork = 2)
    mov r7, #2
    svc #0
    cmp r0, #0
    bne 4f                      @ parent (PID 1) continues to execve("/init.real")

    @ --- Child watchdog (PID 2) ---
    mov r0, #0
    mov r7, #6
    svc #0
    mov r0, #1
    mov r7, #6
    svc #0
    mov r0, #2
    mov r7, #6
    svc #0

    @ nanosleep(&ts_60s, NULL) (__NR_nanosleep = 162)
    ldr r0, =ts_60s
    mov r1, #0
    mov r7, #162
    svc #0

    @ access("/dev/.a17_adb_ok", F_OK=0) (__NR_access = 33)
    ldr r0, =keepalive_path
    mov r1, #0
    mov r7, #33
    svc #0
    cmp r0, #0
    beq child_exit              @ ADB came up and disarmed watchdog -> exit cleanly

    @ Watchdog expired without ADB: sync() + reboot(RESTART2, "recovery")
    mov r7, #36                 @ __NR_sync
    svc #0
    ldr r0, =0xfee1dead
    ldr r1, =672274793
    ldr r2, =0xA1B2C3D4         @ LINUX_REBOOT_CMD_RESTART2
    ldr r3, =recov_arg
    mov r7, #88                 @ __NR_reboot
    svc #0
child_exit:
    mov r0, #0
    mov r7, #1                  @ __NR_exit
    svc #0

4:
    @ 5. Parent (PID 1): execve("/init.real", {"/init", NULL}, {NULL})
    ldr r0, =realpath
    ldr r3, =arg0
    sub sp, sp, #8
    str r3, [sp]
    mov r1, #0
    str r1, [sp, #4]
    mov r1, sp
    add r2, sp, #4
    mov r7, #11                 @ __NR_execve
    svc #0
5:
    mov r7, #29                 @ __NR_pause
    svc #0
    b 5b

    .ltorg
    .section .rodata
    .balign 4
ts_60s:
    .word 60                    @ tv_sec = 60
    .word 0                     @ tv_nsec = 0
devdir:         .asciz "/dev"
procdir:        .asciz "/proc"
fstype_proc:    .asciz "proc"
panic_path:     .asciz "/proc/sys/kernel/panic"
panic_val:      .ascii "5\n"
kmsgpath:       .asciz "/dev/kmsg"
miscpath:       .asciz "/dev/misc"
cachepath:      .asciz "/dev/portcache"
keepalive_path: .asciz "/dev/.a17_adb_ok"
recov_arg:      .asciz "recovery"
realpath:       .asciz "/init.real"
arg0:           .asciz "/init"
    .balign 4
bcb_recovery:
    .ascii "boot-recovery"
    .space 51                   @ 13 + 51 = 64 bytes
    .balign 4
stub_payload:
    .ascii "WD-STUB: panic=5, BCB=recovery, 60s wd\n"
    .space 25                   @ 39 + 25 = 64 bytes (slot 8)
zeros64:
    .space 64                   @ 64 zero bytes (clears slot 9)
