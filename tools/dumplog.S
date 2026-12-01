@ Minimal static ARM32 /init that dumps /proc/last_kmsg (4096B reads) into
@ CACHE (mmcblk0p19 = 259:11) at offset 1 MiB (0x100000), preserves slots 0..47,
@ fsyncs, and calls reboot(RESTART2, "recovery") -> TWRP.
    .syntax unified
    .arm
    .text
    .global _start
_start:
    @ mkdir("/proc", 0755)
    ldr r0, =procdir
    ldr r1, =0755
    mov r7, #39                 @ __NR_mkdir
    svc #0

    @ mkdir("/dev", 0755)
    ldr r0, =devdir
    ldr r1, =0755
    mov r7, #39
    svc #0

    @ mount("proc", "/proc", "proc", 0, NULL)
    ldr r0, =fstype_proc
    ldr r1, =procdir
    ldr r2, =fstype_proc
    mov r3, #0
    mov r4, #0
    mov r7, #21                 @ __NR_mount
    svc #0

    @ mknod("/dev/portcache", S_IFBLK|0600, makedev(259,11))
    ldr r0, =cachepath
    ldr r1, =0x6180
    ldr r2, =66315              @ (259 << 8) | 11
    mov r7, #14                 @ __NR_mknod
    svc #0

    @ fd_out (r4) = open("/dev/portcache", O_WRONLY)
    ldr r0, =cachepath
    mov r1, #1
    mov r2, #0
    mov r7, #5                  @ __NR_open
    svc #0
    mov r4, r0
    cmp r4, #0
    blt do_reboot

    @ lseek(fd_out, 0x100000, SEEK_SET) -> 1 MiB offset (safe from slots 0..47)
    mov r0, r4
    ldr r1, =0x100000
    mov r2, #0
    mov r7, #19                 @ __NR_lseek
    svc #0

    @ write header marker
    mov r0, r4
    ldr r1, =hdr_msg
    mov r2, #32
    mov r7, #4                  @ __NR_write
    svc #0

    @ fd_in (r5) = open("/proc/last_kmsg", O_RDONLY)
    ldr r0, =kmsg_in
    mov r1, #0
    mov r2, #0
    mov r7, #5                  @ __NR_open
    svc #0
    mov r5, r0
    cmp r5, #0
    blt write_end

    @ copy up to 1 MiB (256 * 4096 B) in 4096 B chunks
    mov r6, #256
copy_loop:
    cmp r6, #0
    ble close_in
    mov r0, r5
    ldr r1, =copy_buf
    mov r2, #4096
    mov r7, #3                  @ __NR_read
    svc #0
    cmp r0, #0
    ble close_in
    mov r2, r0                  @ n bytes read
    mov r0, r4
    ldr r1, =copy_buf
    mov r7, #4                  @ __NR_write
    svc #0
    sub r6, r6, #1
    b copy_loop

close_in:
    mov r0, r5
    mov r7, #6                  @ __NR_close
    svc #0

write_end:
    mov r0, r4
    ldr r1, =end_msg
    mov r2, #64
    mov r7, #4                  @ __NR_write
    svc #0
    mov r0, r4
    mov r7, #118                @ __NR_fsync
    svc #0
    mov r0, r4
    mov r7, #6                  @ __NR_close
    svc #0
    mov r7, #36                 @ __NR_sync
    svc #0

do_reboot:
    ldr r0, =0xfee1dead
    ldr r1, =672274793
    ldr r2, =0xA1B2C3D4         @ LINUX_REBOOT_CMD_RESTART2
    ldr r3, =recov_arg
    mov r7, #88                 @ __NR_reboot
    svc #0

hang:
    mov r7, #29                 @ __NR_pause
    svc #0
    b hang

    .ltorg
    .section .rodata
    .balign 4
procdir:     .asciz "/proc"
devdir:      .asciz "/dev"
fstype_proc: .asciz "proc"
cachepath:   .asciz "/dev/portcache"
kmsg_in:     .asciz "/proc/last_kmsg"
recov_arg:   .asciz "recovery"
hdr_msg:     .ascii "===DUMPLOG-LAST-KMSG-BEGIN===\n\0\0"
end_msg:     .ascii "\n===DUMPLOG-LAST-KMSG-END===\n"
             .space 35

    .bss
    .balign 4096
copy_buf:
    .space 4096
