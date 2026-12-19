; QBoot BIOS stage 2. Real-mode core, with guarded 386+/CPUID probing.
BITS 16
ORG 0x8000

start:
    cli
    xor ax, ax
    mov ds, ax
    mov es, ax
    mov ss, ax
    mov sp, 0x7000
    sti
    mov [boot_drive], dl
    mov ax, 0x0003
    int 0x10
    call serial_init

    mov si, banner
    call puts
    mov si, drive_text
    call puts
    mov al, [boot_drive]
    call print_hex8
    mov si, newline
    call puts

    call detect_cpu
    call collect_memory
    call scan_disk

    mov si, menu
    call puts
wait_key:
    xor ah, ah
    int 0x16
    cmp al, 'r'
    je reboot
    cmp al, 'R'
    je reboot
    cmp al, '1'
    jb .other_key
    cmp al, '4'
    jbe select_partition
.other_key:
    cmp al, 27
    je diagnostics
    mov si, no_entry
    call puts
    jmp wait_key

select_partition:
    sub al, '1'
    xor ah, ah
    cmp al, [partition_count]
    jae invalid_partition
    xor bx, bx
    mov bl, al
    shl bx, 1
    shl bx, 1
    mov si, partition_lbas
    add si, bx
    mov eax, [si]
    mov [disk_dap+8], eax
    mov dword [disk_dap+12], 0
    mov word [disk_dap+2], 1
    mov word [disk_dap+4], 0x7C00
    mov word [disk_dap+6], 0
    mov si, disk_dap
    mov dl, [boot_drive]
    mov ah, 0x42
    int 0x13
    jc chainload_error
    cmp word [0x7DFE], 0xAA55
    jne chainload_error
    mov si, chainload_message
    call puts
    mov dl, [boot_drive]
    jmp 0x0000:0x7C00

invalid_partition:
    mov si, no_entry
    call puts
    jmp wait_key

chainload_error:
    mov si, chainload_failed
    call puts
    jmp wait_key

diagnostics:
    mov si, diagnostics_text
    call puts
    mov si, cpu_status
    call puts
    mov si, memory_status
    call puts
    jmp wait_key
reboot:
    int 0x19
.halt:
    cli
    hlt
    jmp .halt

; First use only 8086 instructions. IOPL/NT bits are mutable on 386+,
; while the corresponding high FLAGS bits are fixed on earlier x86 CPUs.
detect_cpu:
    pushf
    pop ax
    mov cx, ax
    xor ax, 0x7000
    push ax
    popf
    pushf
    pop ax
    push cx
    popf
    xor ax, cx
    and ax, 0x7000
    cmp ax, 0x7000
    jne .pre386
    mov byte [cpu_386_flag], 1
    mov si, cpu_386
    call puts

    ; EFLAGS.ID must toggle before CPUID is executed.
    pushfd
    pop eax
    mov ecx, eax
    xor eax, 0x00200000
    push eax
    popfd
    pushfd
    pop eax
    push ecx
    popfd
    xor eax, ecx
    test eax, 0x00200000
    jz .no_cpuid

    mov eax, 0
    cpuid
    mov si, cpu_cpuid
    call puts
    mov eax, 0x80000000
    cpuid
    cmp eax, 0x80000001
    jb .done
    mov eax, 0x80000001
    cpuid
    test edx, 0x20000000
    jz .done
    mov si, cpu_long
    call puts
.done:
    ret
.no_cpuid:
    mov si, cpu_no_cpuid
    call puts
    ret
.pre386:
    mov si, cpu_pre386
    call puts
    ret

collect_memory:
    int 0x12
    mov [conventional_kb], ax

    ; E820 is called only after the guarded 386-class check.
    cmp byte [cpu_386_flag], 1
    jne .fallback
    xor eax, eax
    xor ebx, ebx
    mov di, 0x5000
    mov word [e820_count], 0
.next:
    cmp word [e820_count], 32
    jae .done
    mov dword [es:di+20], 1
    mov eax, 0xE820
    mov edx, 0x534D4150
    mov ecx, 24
    int 0x15
    jc .fallback
    cmp eax, 0x534D4150
    jne .fallback
    test ecx, ecx
    jz .fallback
    inc word [e820_count]
    add di, 24
    test ebx, ebx
    jnz .next
.done:
    mov si, memory_e820
    call puts
    mov ax, [e820_count]
    call print_hex16
    mov si, newline
    call puts
    ret
.fallback:
    mov si, memory_int12
    call puts
    mov ax, [conventional_kb]
    call print_hex16
    mov si, kb_text
    call puts
    ret

scan_disk:
    ; BIOS chainload support is limited to 386+ EDD disks and primary MBR entries.
    ; The stage 2 occupies LBA 1..8, so this legacy BIOS layout is not a GPT layout.
    cmp byte [cpu_386_flag], 1
    jne .done
    cmp byte [boot_drive], 0x80
    jb .done

    mov word [disk_dap+2], 1
    mov word [disk_dap+4], 0x6000
    mov word [disk_dap+6], 0
    mov dword [disk_dap+8], 0
    mov dword [disk_dap+12], 0
    mov si, disk_dap
    mov dl, [boot_drive]
    mov ah, 0x42
    int 0x13
    jc .done
    cmp word [0x61FE], 0xAA55
    jne .done

    mov byte [partition_count], 0
    mov si, 0x61BE
    mov cx, 4
.next_entry:
    mov al, [si+4]
    test al, al
    jz .next
    cmp al, 0xEE
    je .gpt
    ; Extended entries identify EBR containers, not boot sectors.
    ; The current Stage 2 chainloader supports primary partitions only.
    cmp al, 0x05
    je .next
    cmp al, 0x0F
    je .next
    cmp al, 0x85
    je .next
    cmp byte [si], 0
    je .status_ok
    cmp byte [si], 0x80
    jne .next
.status_ok:
    mov eax, [si+8]
    test eax, eax
    jz .next
    mov edx, [si+12]
    test edx, edx
    jz .next
    push cx
    xor bx, bx
    mov bl, [partition_count]
    shl bx, 1
    shl bx, 1
    mov di, partition_lbas
    add di, bx
    mov [di], eax
    inc byte [partition_count]
    pop cx
.next:
    add si, 16
    loop .next_entry

    cmp byte [partition_count], 0
    je .done
    mov si, mbr_found
    call puts
    mov si, partition_count_text
    call puts
    mov al, [partition_count]
    call print_hex8
    mov si, newline
    call puts
    ret
.gpt:
    mov si, gpt_unsupported
    call puts
.done:
    ret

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

print_hex8:
    mov [hex_byte], al
    mov al, [hex_byte]
    mov cl, 4
    shr al, cl
    call hex_nibble
    mov al, [hex_byte]
    and al, 0x0F
    call hex_nibble
    ret

print_hex16:
    mov [hex_word], ax
    mov al, [hex_word+1]
    call print_hex8
    mov al, [hex_word]
    call print_hex8
    ret

hex_nibble:
    and al, 0x0F
    cmp al, 9
    jbe .digit
    add al, 'A' - 10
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
cpu_386_flag db 0
partition_count db 0
partition_lbas dd 0, 0, 0, 0
conventional_kb dw 0
e820_count dw 0
hex_byte db 0
hex_word dw 0

disk_dap:
    db 0x10, 0
    dw 1
    dw 0x6000
    dw 0
    dq 0

banner db 13,10,'QBOOT STAGE2',13,10,'------------------------',13,10,0
drive_text db 'BIOS drive: 0x',0
newline db 13,10,0
cpu_386 db 'CPU class: 386 or newer',13,10,0
cpu_pre386 db 'CPU class: pre-386; legacy fallback',13,10,0
cpu_cpuid db 'CPUID: available',13,10,0
cpu_no_cpuid db 'CPUID: unavailable',13,10,0
cpu_long db 'CPU feature: long mode',13,10,0
memory_e820 db 'E820 entries: 0x',0
memory_int12 db 'INT12 conventional memory KB: 0x',0
kb_text db ' KB',13,10,0
gpt_unsupported db 'GPT partitioning detected; BIOS MBR chainload is not used.',13,10,0
mbr_found db 'Disk label: MBR',13,10,0
partition_count_text db 'Primary partitions available: 0x',0
chainload_message db 13,10,'QBOOT: chainloading selected partition',13,10,0
chainload_failed db 13,10,'QBOOT: partition boot sector read/validation failed',13,10,0
menu db 13,10,'BOOT MANAGER',13,10
     db '1-4: chainload listed MBR primary partition',13,10
     db 'ESC: diagnostics',13,10
     db 'R: reboot',13,10,0
no_entry db 13,10,'No boot entry selected.',13,10,0
diagnostics_text db 13,10,'QBOOT DIAGNOSTICS',13,10,0
cpu_status db 'CPU status shown above; no unsupported mode transition attempted.',13,10,0
memory_status db 'Read-only firmware memory discovery complete.',13,10,0
