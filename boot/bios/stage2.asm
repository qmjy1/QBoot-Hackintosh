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
    mov [selected_menu_index], al
    xor bx, bx
    mov bl, al
    mov si, partition_numbers
    add si, bx
    mov al, [si]
    mov [selected_partition_number], al
    xor bx, bx
    mov bl, [selected_menu_index]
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
    jc chainload_read_error
    cmp word [0x7DFE], 0xAA55
    jne chainload_signature_error
    mov si, chainload_message
    call puts
    mov dl, [boot_drive]
    jmp 0x0000:0x7C00

invalid_partition:
    mov si, no_entry
    call puts
    jmp wait_key

chainload_read_error:
    mov [bios_error_status], ah
    mov si, chainload_read_failed
    call puts
    mov si, chainload_read_code
    call puts
    call print_chainload_context
    mov si, bios_ah_text
    call puts
    mov al, [bios_error_status]
    call print_hex8
    mov si, newline
    call puts
    jmp wait_key

chainload_signature_error:
    mov si, chainload_signature_failed
    call puts
    mov si, chainload_signature_code
    call puts
    call print_chainload_context
    mov si, expected_vbr_signature
    call puts
    mov ax, 0xAA55
    call print_hex16
    mov si, observed_vbr_signature
    call puts
    mov ax, [0x7DFE]
    call print_hex16
    mov si, newline
    call puts
    jmp wait_key

print_chainload_context:
    mov si, chainload_drive_text
    call puts
    mov al, [boot_drive]
    call print_hex8
    mov si, chainload_partition_text
    call puts
    mov al, [selected_partition_number]
    call print_hex8
    mov si, newline
    call puts
    ret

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
    ; Legacy BIOS path is MBR-only. Expose at most four MBR entries in one menu.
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
    mov bx, 0x55AA
    mov dl, [boot_drive]
    mov ah, 0x41
    int 0x13
    jc .edd_unavailable
    cmp bx, 0xAA55
    jne .edd_unavailable
    test cx, 1
    jz .edd_unavailable
    mov si, disk_dap
    mov dl, [boot_drive]
    mov ah, 0x42
    int 0x13
    jc .read_error
    cmp word [0x61FE], 0xAA55
    jne .bad_signature

    mov byte [partition_count], 0
    mov byte [primary_index], 1
    mov byte [has_extended], 0
    mov si, 0x61BE
    mov cx, 4
.next_entry:
    mov al, [si+4]
    test al, al
    jz .next
    cmp al, 0xEE
    je .gpt
    cmp al, 0x05
    je .extended
    cmp al, 0x0F
    je .extended
    cmp al, 0x85
    je .extended
    cmp byte [si], 0
    je .primary_status_ok
    cmp byte [si], 0x80
    jne .next
.primary_status_ok:
    mov eax, [si+8]
    test eax, eax
    jz .next
    mov [scan_partition_start], eax
    mov edx, [si+12]
    test edx, edx
    jz .next
    dec edx
    add eax, edx
    jc .next
    cmp byte [partition_count], 4
    jae .next
    push cx
    movzx bx, byte [partition_count]
    shl bx, 1
    shl bx, 1
    mov di, partition_lbas
    add di, bx
    mov eax, [scan_partition_start]
    mov [di], eax
    movzx bx, byte [partition_count]
    mov di, partition_numbers
    add di, bx
    mov al, [primary_index]
    mov [di], al
    inc byte [partition_count]
    pop cx
    jmp .next

.extended:
    cmp byte [has_extended], 1
    je .next
    cmp byte [si], 0
    je .extended_status_ok
    cmp byte [si], 0x80
    jne .next
.extended_status_ok:
    mov eax, [si+8]
    test eax, eax
    jz .next
    mov [extended_base], eax
    mov edx, [si+12]
    test edx, edx
    jz .next
    add eax, edx
    jc .next
    mov [extended_limit], eax
    mov byte [has_extended], 1

.next:
    inc byte [primary_index]
    add si, 16
    dec cx
    jz .primary_entries_done
    jmp near .next_entry

.primary_entries_done:
    cmp byte [has_extended], 1
    jne .report
    call scan_ebr_chain
.report:
    cmp byte [ebr_error_reason], 0
    je .report_entries
    call report_ebr_error
.report_entries:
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
    xor bx, bx
    mov byte [menu_index], 1
.list_entries:
    cmp bl, [partition_count]
    jae .done
    mov si, menu_entry_text
    call puts
    mov al, [menu_index]
    call print_hex8
    mov si, mbr_partition_text
    call puts
    mov al, [partition_numbers+bx]
    call print_hex8
    mov si, newline
    call puts
    inc bl
    inc byte [menu_index]
    jmp .list_entries
.gpt:
    mov si, gpt_unsupported
    call puts
    mov si, gpt_unsupported_code
    call puts
    jmp .done
.edd_unavailable:
    mov [mbr_error_status], ah
    mov byte [mbr_error_reason], 1
    jmp .report_error
.read_error:
    mov [mbr_error_status], ah
    mov byte [mbr_error_reason], 2
    jmp .report_error
.bad_signature:
    mov ax, [0x61FE]
    mov [mbr_error_signature], ax
    mov byte [mbr_error_reason], 3
.report_error:
    call report_mbr_error
.done:
    ret

report_mbr_error:
    mov al, [mbr_error_reason]
    cmp al, 1
    je .edd
    cmp al, 2
    je .read
    cmp al, 3
    je .signature
    ret
.edd:
    mov si, mbr_edd_failed
    call puts
    mov si, mbr_edd_code
    call puts
    call print_mbr_context
    mov si, bios_ah_text
    call puts
    mov al, [mbr_error_status]
    call print_hex8
    mov si, newline
    call puts
    ret
.read:
    mov si, mbr_read_failed
    call puts
    mov si, mbr_read_code
    call puts
    call print_mbr_context
    mov si, bios_ah_text
    call puts
    mov al, [mbr_error_status]
    call print_hex8
    mov si, newline
    call puts
    ret
.signature:
    mov si, mbr_signature_failed
    call puts
    mov si, mbr_signature_code
    call puts
    call print_mbr_context
    mov si, expected_mbr_signature
    call puts
    mov ax, 0xAA55
    call print_hex16
    mov si, observed_mbr_signature
    call puts
    mov ax, [mbr_error_signature]
    call print_hex16
    mov si, newline
    call puts
    ret

print_mbr_context:
    mov si, chainload_drive_text
    call puts
    mov al, [boot_drive]
    call print_hex8
    mov si, newline
    call puts
    ret

; EBR entry 0 is relative to the current EBR; entry 1 is relative to the
; extended-partition base. Bound traversal to 32 distinct EBR sectors.
scan_ebr_chain:
    mov eax, [extended_base]
    mov [current_ebr], eax
    mov dword [ebr_link_target], 0
    mov byte [ebr_error_reason], 0
    mov byte [ebr_depth], 0
    mov byte [logical_number], 5
.next_ebr:
    mov dword [ebr_link_target], 0
    cmp byte [ebr_depth], 32
    jae .depth_limit
    mov eax, [current_ebr]
    cmp eax, [extended_base]
    jb .invalid_link
    cmp eax, [extended_limit]
    jae .invalid_link
    xor cx, cx
    mov cl, [ebr_depth]
    mov di, ebr_visited
.check_visited:
    jcxz .record_visited
    cmp eax, [di]
    je .cycle
    add di, 4
    dec cx
    jmp .check_visited
.record_visited:
    movzx bx, byte [ebr_depth]
    shl bx, 1
    shl bx, 1
    mov [ebr_visited+bx], eax
    inc byte [ebr_depth]
    mov [disk_dap+8], eax
    mov dword [disk_dap+12], 0
    mov word [disk_dap+2], 1
    mov word [disk_dap+4], 0x6000
    mov word [disk_dap+6], 0
    mov si, disk_dap
    mov dl, [boot_drive]
    mov ah, 0x42
    int 0x13
    jc .read_error
    cmp word [0x61FE], 0xAA55
    jne .bad_signature

    ; Entry 0 is a data partition relative to this EBR.
    mov si, 0x61BE
    mov al, [si+4]
    test al, al
    jnz .logical_entry_present
    cmp dword [si+8], 0
    jne .invalid_entry
    cmp dword [si+12], 0
    jne .invalid_entry
    jmp .next_link

.logical_entry_present:
    cmp al, 0x05
    je .invalid_entry
    cmp al, 0x0F
    je .invalid_entry
    cmp al, 0x85
    je .invalid_entry
    cmp byte [si], 0
    je .logical_status_ok
    cmp byte [si], 0x80
    jne .invalid_entry
.logical_status_ok:
    mov eax, [si+8]
    test eax, eax
    jz .invalid_entry
    mov [ebr_relative], eax
    mov eax, [si+12]
    test eax, eax
    jz .invalid_entry
    mov [ebr_size], eax
    mov eax, [current_ebr]
    add eax, [ebr_relative]
    jc .invalid_entry
    cmp eax, [current_ebr]
    jbe .invalid_entry
    mov [ebr_part_first], eax
    mov edx, [ebr_size]
    dec edx
    add eax, edx
    jc .invalid_entry
    mov [ebr_part_last], eax
    mov eax, [ebr_part_first]
    cmp eax, [extended_base]
    jb .invalid_entry
    mov eax, [ebr_part_last]
    cmp eax, [extended_limit]
    jae .invalid_entry
    cmp byte [partition_count], 4
    jae .menu_limit
    movzx bx, byte [partition_count]
    shl bx, 1
    shl bx, 1
    mov di, partition_lbas
    add di, bx
    mov eax, [ebr_part_first]
    mov [di], eax
    movzx bx, byte [partition_count]
    mov di, partition_numbers
    add di, bx
    mov al, [logical_number]
    mov [di], al
    inc byte [partition_count]
    inc byte [logical_number]

.next_link:
    mov si, 0x61CE
    mov al, [si+4]
    test al, al
    jnz .link_entry_present
    cmp dword [si+8], 0
    jne .invalid_link
    cmp dword [si+12], 0
    jne .invalid_link
    ret

.link_entry_present:
    cmp al, 0x05
    je .link_type_ok
    cmp al, 0x0F
    je .link_type_ok
    cmp al, 0x85
    jne .invalid_link
.link_type_ok:
    cmp byte [si], 0
    je .link_status_ok
    cmp byte [si], 0x80
    jne .invalid_link
.link_status_ok:
    mov eax, [si+8]
    test eax, eax
    jz .invalid_link
    mov [ebr_link_relative], eax
    mov eax, [si+12]
    test eax, eax
    jz .invalid_link
    mov [ebr_link_size], eax
    mov eax, [extended_base]
    add eax, [ebr_link_relative]
    jc .invalid_link
    mov [ebr_link_target], eax
    cmp eax, [extended_base]
    jb .invalid_link
    cmp eax, [extended_limit]
    jae .invalid_link
    add eax, [ebr_link_size]
    jc .invalid_link
    cmp eax, [extended_limit]
    ja .invalid_link
    mov eax, [ebr_link_target]
    mov [current_ebr], eax
    jmp .next_ebr

.read_error:
    mov [ebr_error_status], ah
    mov byte [ebr_error_reason], 1
    jmp .record_error
.bad_signature:
    mov ax, [0x61FE]
    mov [ebr_error_signature], ax
    mov byte [ebr_error_reason], 2
    jmp .record_error
.cycle:
    mov byte [ebr_error_reason], 3
    jmp .record_error
.invalid_link:
    mov byte [ebr_error_reason], 4
    jmp .record_error
.invalid_entry:
    mov byte [ebr_error_reason], 5
    jmp .record_error
.depth_limit:
    mov byte [ebr_error_reason], 6
    jmp .record_error
.menu_limit:
    mov byte [ebr_error_reason], 7
.record_error:
    mov eax, [current_ebr]
    mov [ebr_error_lba], eax
    ret

report_ebr_error:
    mov al, [ebr_error_reason]
    cmp al, 1
    je .read
    cmp al, 2
    je .signature
    cmp al, 3
    je .cycle
    cmp al, 4
    je .link
    cmp al, 5
    je .entry
    cmp al, 6
    je .limit
    cmp al, 7
    je .menu_limit
    ret
.read:
    mov si, ebr_read_failed
    call puts
    mov si, ebr_read_code
    call puts
    call print_ebr_context
    mov si, bios_ah_text
    call puts
    mov al, [ebr_error_status]
    call print_hex8
    mov si, newline
    call puts
    ret
.signature:
    mov si, ebr_signature_failed
    call puts
    mov si, ebr_signature_code
    call puts
    call print_ebr_context
    mov si, ebr_expected_signature
    call puts
    mov ax, 0xAA55
    call print_hex16
    mov si, ebr_observed_signature
    call puts
    mov ax, [ebr_error_signature]
    call print_hex16
    mov si, newline
    call puts
    ret
.cycle:
    mov si, ebr_cycle_failed
    call puts
    mov si, ebr_cycle_code
    call puts
    call print_ebr_context
    ret
.link:
    mov si, ebr_link_failed
    call puts
    mov si, ebr_link_code
    call puts
    call print_ebr_context
    call print_ebr_link_target
    ret
.entry:
    mov si, ebr_entry_failed
    call puts
    mov si, ebr_entry_code
    call puts
    call print_ebr_context
    ret
.limit:
    mov si, ebr_limit_failed
    call puts
    mov si, ebr_limit_code
    call puts
    call print_ebr_context
    ret
.menu_limit:
    mov si, ebr_menu_capacity
    call puts
    mov si, ebr_menu_warning_code
    call puts
    call print_ebr_context
    ret

print_ebr_context:
    mov si, chainload_drive_text
    call puts
    mov al, [boot_drive]
    call print_hex8
    mov si, ebr_lba_text
    call puts
    mov eax, [ebr_error_lba]
    call print_hex32
    mov si, newline
    call puts
    ret

print_ebr_link_target:
    mov eax, [ebr_link_target]
    test eax, eax
    jz .done
    mov si, ebr_link_target_text
    call puts
    mov eax, [ebr_link_target]
    call print_hex32
    mov si, newline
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

print_hex32:
    mov [hex_dword], eax
    mov ax, [hex_dword+2]
    call print_hex16
    mov ax, [hex_dword]
    call print_hex16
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
selected_menu_index db 0
selected_partition_number db 0
bios_error_status db 0
mbr_error_reason db 0
mbr_error_status db 0
mbr_error_signature dw 0
ebr_error_reason db 0
ebr_error_status db 0
ebr_error_signature dw 0
ebr_error_lba dd 0
ebr_link_target dd 0
cpu_386_flag db 0
partition_count db 0
partition_lbas dd 0, 0, 0, 0
partition_numbers db 0, 0, 0, 0
primary_index db 1
has_extended db 0
ebr_depth db 0
logical_number db 5
menu_index db 1
extended_base dd 0
extended_limit dd 0
current_ebr dd 0
scan_partition_start dd 0
ebr_relative dd 0
ebr_size dd 0
ebr_part_first dd 0
ebr_part_last dd 0
ebr_link_relative dd 0
ebr_link_size dd 0
ebr_visited times 32 dd 0
conventional_kb dw 0
e820_count dw 0
hex_byte db 0
hex_word dw 0
hex_dword dd 0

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
gpt_unsupported db 'GPT partitioning detected; use UEFI boot for this disk.',13,10,0
gpt_unsupported_code db 'QBOOT_ERROR=QBD-BIOS-GPT-UNSUPPORTED-0004',13,10,0
mbr_edd_failed db 13,10,'QBOOT: BIOS EDD is unavailable for this drive.',13,10,0
mbr_edd_code db 'QBOOT_ERROR=QBD-BIOS-MBR-EDD-0001',13,10,0
mbr_read_failed db 13,10,'QBOOT: BIOS could not read the MBR.',13,10,0
mbr_read_code db 'QBOOT_ERROR=QBD-BIOS-MBR-READ-0002',13,10,0
mbr_signature_failed db 13,10,'QBOOT: MBR was read, but its signature is invalid.',13,10,0
mbr_signature_code db 'QBOOT_ERROR=QBD-BIOS-MBR-SIGNATURE-0003',13,10,0
expected_mbr_signature db 13,10,'Expected MBR signature: 0x',0
observed_mbr_signature db 13,10,'Observed MBR signature: 0x',0
mbr_found db 'Disk label: MBR',13,10,0
partition_count_text db 'MBR partitions available: 0x',0
menu_entry_text db 'Menu entry 0x',0
mbr_partition_text db ' = MBR partition 0x',0
chainload_message db 13,10,'QBOOT: chainloading selected partition',13,10,0
chainload_read_failed db 13,10,'QBOOT: BIOS failed to read the selected partition boot sector.',13,10,0
chainload_read_code db 'QBOOT_ERROR=QBD-BIOS-CHAINLOAD-READ-0001',13,10,0
chainload_signature_failed db 13,10,'QBOOT: selected partition sector was read, but its boot signature is invalid.',13,10,0
chainload_signature_code db 'QBOOT_ERROR=QBD-BIOS-CHAINLOAD-SIGNATURE-0002',13,10,0
chainload_drive_text db 'Affected BIOS drive: 0x',0
chainload_partition_text db 13,10,'Affected MBR partition: 0x',0
bios_ah_text db 13,10,'BIOS AH status: 0x',0
expected_vbr_signature db 13,10,'Expected VBR signature: 0x',0
observed_vbr_signature db 13,10,'Observed VBR signature: 0x',0
ebr_read_failed db 13,10,'QBOOT: EBR read failed.',13,10,0
ebr_read_code db 'QBOOT_ERROR=QBD-BIOS-EBR-READ-0001',13,10,0
ebr_signature_failed db 13,10,'QBOOT: EBR signature invalid.',13,10,0
ebr_signature_code db 'QBOOT_ERROR=QBD-BIOS-EBR-SIGNATURE-0002',13,10,0
ebr_cycle_failed db 13,10,'QBOOT: EBR cycle detected.',13,10,0
ebr_cycle_code db 'QBOOT_ERROR=QBD-BIOS-EBR-CYCLE-0003',13,10,0
ebr_link_failed db 13,10,'QBOOT: EBR link invalid.',13,10,0
ebr_link_code db 'QBOOT_ERROR=QBD-BIOS-EBR-LINK-0004',13,10,0
ebr_entry_failed db 13,10,'QBOOT: EBR partition entry invalid.',13,10,0
ebr_entry_code db 'QBOOT_ERROR=QBD-BIOS-EBR-ENTRY-0005',13,10,0
ebr_limit_failed db 13,10,'QBOOT: EBR scan limit reached.',13,10,0
ebr_limit_code db 'QBOOT_ERROR=QBD-BIOS-EBR-LIMIT-0006',13,10,0
ebr_menu_capacity db 13,10,'QBOOT: logical-partition menu limit reached.',13,10,0
ebr_menu_warning_code db 'QBOOT_WARNING=QBW-BIOS-EBR-MENU-CAPACITY-0001',13,10,0
ebr_lba_text db 13,10,'Affected EBR LBA: 0x',0
ebr_link_target_text db 13,10,'EBR link target LBA: 0x',0
ebr_expected_signature db 13,10,'Expected EBR signature: 0x',0
ebr_observed_signature db 13,10,'Observed EBR signature: 0x',0
menu db 13,10,'BOOT MANAGER',13,10
     db '1-4: chainload listed primary/logical MBR partition',13,10
     db 'ESC: diagnostics',13,10
     db 'R: reboot',13,10,0
no_entry db 13,10,'No boot entry selected.',13,10,0
diagnostics_text db 13,10,'QBOOT DIAGNOSTICS',13,10,0
cpu_status db 'CPU status shown above; no unsupported mode transition attempted.',13,10,0
memory_status db 'Read-only firmware memory discovery complete.',13,10,0
