; QBoot-Hackintosh: first Legacy BIOS boot-sector prototype.
; Keep this file within the original 8086 instruction set.
BITS 16
ORG 0x7C00

start:
    cli
    xor ax, ax
    mov ds, ax
    mov es, ax
    mov ss, ax
    mov sp, 0x7C00
    sti
    mov [boot_drive], dl

    mov ax, 0x0003
    int 0x10
    call serial_init

    mov si, banner
    call puts
    mov si, drive_line
    call puts
    mov al, [boot_drive]
    call print_hex8
    mov si, menu
    call puts

.wait_key:
    xor ah, ah
    int 0x16
    cmp al, 'r'
    je reboot
    cmp al, 'R'
    je reboot
    cmp al, 27
    je diagnostics
    mov si, no_entries
    call puts
    jmp .wait_key

diagnostics:
    mov si, diag_line
    call puts
    mov al, [boot_drive]
    call print_hex8
    mov si, diag_tail
    call puts
    jmp .wait_key

reboot:
    int 0x19
    jmp $

; Print a NUL-terminated string to VGA text mode and COM1.
puts:
    lodsb
    test al, al
    jz .done
    push si
    push ax
    mov ah, 0x0E
    xor bh, bh
    int 0x10
    pop ax
    pop si
    call serial_putc
    jmp puts
.done:
    ret

; Initialize COM1, 115200 baud, 8N1.
serial_init:
    xor al, al
    mov dx, 0x3F9
    out dx, al
    mov dx, 0x3FB
    mov al, 0x80
    out dx, al
    mov dx, 0x3F8
    mov al, 0x01
    out dx, al
    mov dx, 0x3F9
    xor al, al
    out dx, al
    mov dx, 0x3FB
    mov al, 0x03
    out dx, al
    mov dx, 0x3FA
    mov al, 0xC7
    out dx, al
    mov dx, 0x3FC
    mov al, 0x0B
    out dx, al
    ret

; Send AL to COM1, preserving AX and DX.
serial_putc:
    push ax
    push dx
    push cx
    mov dx, 0x3FD
    mov cx, 0x0100
.wait:
    in al, dx
    test al, 0x20
    jnz .ready
    loop .wait
    jmp .done
.ready:
    mov dx, 0x3F8
    pop cx
    pop dx
    pop ax
    mov dx, 0x3F8
    out dx, al
    ret
.done:
    pop cx
    pop dx
    pop ax
    ret

; Print the byte in AL as two hexadecimal digits.
print_hex8:
    mov [hex_value], al
    mov al, [hex_value]
    shr al, 1
    shr al, 1
    shr al, 1
    shr al, 1
    call hex_nibble
    mov al, [hex_value]
    and al, 0x0F
    call hex_nibble
    ret

hex_nibble:
    cmp al, 9
    jbe .digit
    add al, ('A' - 10)
    jmp .emit
.digit:
    add al, '0'
.emit:
    push ax
    mov ah, 0x0E
    xor bh, bh
    int 0x10
    pop ax
    call serial_putc
    ret

boot_drive db 0
hex_value  db 0

banner db 13, 10, 'QBoot BIOS', 13, 10
       db '----------------', 13, 10, 0
drive_line db 'Drive: 0x', 0
menu db 13, 10, 'BOOT MENU', 13, 10
     db 'No boot entry configured', 13, 10
     db 'ESC: diagnostics', 13, 10
     db 'R: reboot', 13, 10, 0
no_entries db 13, 10, 'No boot entry yet.', 13, 10, 0
diag_line db 13, 10, 'DIAGNOSTICS', 13, 10, 'Drive: 0x', 0
diag_tail db 13, 10, 'Real mode: 16-bit', 13, 10
           db 'CPU scan: pending', 13, 10, 0

times 510 - ($ - $$) db 0
dw 0xAA55
