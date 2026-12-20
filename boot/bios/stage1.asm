BITS 16
ORG 0x7C00
start:
 cli
 xor ax,ax
 mov ds,ax
 mov es,ax
 mov ss,ax
 mov sp,0x7C00
 sti
 mov [boot_drive],dl
 mov ax,3
 int 0x10
 call serial_init
 mov si,loading
 call puts
 mov dl,[boot_drive]
 mov bx,0x55AA
 mov ah,0x41
 int 0x13
 jc no_edd
 cmp bx,0xAA55
 jne no_edd
 test cx,1
 jz no_edd
 mov si,dap
 mov dl,[boot_drive]
 mov ah,0x42
 int 0x13
 jnc launch
 mov [bios_status],ah
 cmp byte [boot_drive],0x80
 jae edd_read_error
 jmp chs
no_edd:
 cmp byte [boot_drive],0x80
 jae edd_unavailable_error
chs:
 cmp byte [boot_drive],0x80
 jae edd_unavailable_error
 mov ax,0x0800
 mov es,ax
 xor bx,bx
 mov ax,0x0210
 mov cx,2
 xor dx,dx
 mov dl,[boot_drive]
 int 0x13
 jc chs_read_error
launch:
 mov dl,[boot_drive]
 jmp 0:0x8000

edd_unavailable_error:
 mov si,error_edd
 call puts
 call report_drive
 jmp stop
edd_read_error:
 mov si,error_edd_read
 call puts
 call report_drive
 call report_status
 jmp stop
chs_read_error:
 mov [bios_status],ah
 mov si,error_chs
 call puts
 call report_drive
 call report_status
stop:
 int 0x18
.halt:
 cli
 hlt
 jmp .halt

report_drive:
 mov si,drive_text
 call puts
 mov al,[boot_drive]
 call print_hex8
 mov si,newline
 call puts
 ret
report_status:
 mov si,bios_ah_text
 call puts
 mov al,[bios_status]
 call print_hex8
 mov si,newline
 call puts
 ret

puts:
 lodsb
 test al,al
 jz .done
 push ax
 push si
 mov ah,0x0E
 xor bh,bh
 int 0x10
 pop si
 pop ax
 call serial_putc
 jmp puts
.done:
 ret

serial_init:
 xor al,al
 mov dx,0x3F9
 out dx,al
 mov dx,0x3FB
 mov al,0x80
 out dx,al
 mov dx,0x3F8
 mov al,1
 out dx,al
 mov dx,0x3F9
 xor al,al
 out dx,al
 mov dx,0x3FB
 mov al,3
 out dx,al
 mov dx,0x3FA
 mov al,0xC7
 out dx,al
 mov dx,0x3FC
 mov al,0x0B
 out dx,al
 ret

serial_putc:
 push ax
 push dx
 push cx
 mov dx,0x3FD
 mov cx,0x0100
.wait:
 in al,dx
 test al,0x20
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
 mov dx,0x3F8
 out dx,al
 ret

print_hex8:
 mov [hex_byte],al
 mov al,[hex_byte]
 mov cl,4
 shr al,cl
 call hex_nibble
 mov al,[hex_byte]
 and al,0x0F
 call hex_nibble
 ret
hex_nibble:
 cmp al,9
 jbe .digit
 add al,'A'-10
 jmp .emit
.digit:
 add al,'0'
.emit:
 push ax
 mov ah,0x0E
 xor bh,bh
 int 0x10
 pop ax
 call serial_putc
 ret

boot_drive db 0
bios_status db 0
hex_byte db 0
loading db 13,10,'QBOOT STAGE1: loading stage2',13,10,0
error_edd db 13,10,'QBOOT_ERROR=QBD-BIOS-STAGE1-EDD-0001',13,10,0
error_edd_read db 13,10,'QBOOT_ERROR=QBD-BIOS-STAGE1-EDD-READ-0002',13,10,0
error_chs db 13,10,'QBOOT_ERROR=QBD-BIOS-STAGE1-CHS-READ-0003',13,10,0
drive_text db 'BIOS DL=0x',0
bios_ah_text db 'BIOS AH=0x',0
newline db 13,10,0
dap:
 db 0x10,0
 dw 16
 dw 0
 dw 0x0800
 dq 1
times 446-($-$$) db 0
; Leave bytes 446..509 for the MBR partition table.
times 64 db 0
dw 0xAA55
