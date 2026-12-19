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
    call serial_init
    mov si, message
    call puts
.halt:
    cli
    hlt
    jmp .halt

puts:
    lodsb
    test al, al
    jz .done
    push ax
    push si
    mov ah, 0x0E
    xor bh, bh
    int 0x10
    pop si
    pop ax
    call serial_putc
    jmp puts
.done:
    ret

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
    pop cx
    pop dx
    pop ax
    ret
.ready:
    pop cx
    pop dx
    pop ax
    mov dx, 0x3F8
    out dx, al
    ret

message db 13,10,'QBOOT CHAINLOAD PASS',13,10,0
times 510-($-$$) db 0
dw 0xAA55
