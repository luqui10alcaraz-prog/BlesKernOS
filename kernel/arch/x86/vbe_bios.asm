; Legacy INT 10h calls from a uniprocessor kernel. Physical 7000h is
; supervisor identity-mapped, above the AP startup region, below Stage 2.
; The transfer buffer is at 7400h. The stack grows down from the end of
; discarded Stage 2 (8E00h), below the floppy DMA buffer at 9000h.
bits 32
%ifidn __OUTPUT_FORMAT__,elf32
section .text
global x86_vbe_int10
%endif

%define LOW 0x7000
%define BUFFER 0x7400
%define LOWADDR(x) (LOW + x - low_start)

x86_vbe_int10:
    pushfd
    cli
    pushad
    mov esi, low_start
    mov edi, LOW
    mov ecx, low_end - low_start
    cld
    rep movsb
    mov eax, [esp + 40]
    mov ebx, [esp + 44]
    mov ecx, [esp + 48]
    mov edx, [esp + 52]
    mov esi, LOW
    jmp esi

.resume:
    popad
    mov eax, [LOWADDR(result)]
    popfd
    ret

low_start:
    mov [LOWADDR(stack)], esp
    mov [LOWADDR(ds_saved)], ds
    mov [LOWADDR(es_saved)], es
    mov [LOWADDR(fs_saved)], fs
    mov [LOWADDR(gs_saved)], gs
    mov [LOWADDR(ss_saved)], ss
    mov [LOWADDR(cs_saved)], cs
    mov dword [LOWADDR(return_ip)], x86_vbe_int10.resume
    sgdt [LOWADDR(gdt_saved)]
    sidt [LOWADDR(idt_saved)]
    mov esi, cr0
    mov [LOWADDR(cr0_saved)], esi
    mov esi, cr3
    mov [LOWADDR(cr3_saved)], esi
    push eax
    in al, 0x21
    mov [LOWADDR(pic_saved)], al
    in al, 0xA1
    mov [LOWADDR(pic_saved) + 1], al
    mov al, 0xFF
    out 0x21, al
    out 0xA1, al
    pop eax
    lgdt [LOWADDR(gdt_ptr)]
    mov esi, cr0
    and esi, 0x7FFFFFFF
    mov cr0, esi
    jmp word 0x18:LOWADDR(pm16)

bits 16
pm16:
    mov si, 0x20
    mov ds, si
    mov es, si
    mov fs, si
    mov gs, si
    mov ss, si
    mov esp, 0x8E00
    mov esi, cr0
    and esi, 0xFFFFFFFE
    mov cr0, esi
    jmp 0:LOWADDR(real)

real:
    xor si, si
    mov ds, si
    mov es, si
    mov ss, si
    mov fs, si
    mov gs, si
    lidt [LOWADDR(real_idt)]
    mov di, BUFFER
    cld
    int 0x10
    cli
    mov [cs:LOWADDR(result)], ax
    mov [cs:LOWADDR(result) + 2], bx
    lgdt [cs:LOWADDR(gdt_ptr)]
    mov eax, cr0
    or eax, 1
    mov cr0, eax
    jmp dword 0x08:LOWADDR(pm32)

bits 32
pm32:
    mov ax, 0x10
    mov ds, ax
    mov es, ax
    mov ss, ax
    mov eax, [LOWADDR(cr3_saved)]
    mov cr3, eax
    mov eax, [LOWADDR(cr0_saved)]
    mov cr0, eax
    lgdt [LOWADDR(gdt_saved)]
    lidt [LOWADDR(idt_saved)]
    mov ax, [LOWADDR(ss_saved)]
    mov ss, ax
    mov esp, [LOWADDR(stack)]
    mov al, [LOWADDR(pic_saved) + 1]
    out 0xA1, al
    mov al, [LOWADDR(pic_saved)]
    out 0x21, al
    mov ds, [LOWADDR(ds_saved)]
    mov es, [LOWADDR(es_saved)]
    mov fs, [LOWADDR(fs_saved)]
    mov gs, [LOWADDR(gs_saved)]
    jmp far [LOWADDR(return_ip)]

align 8
gdt:
    dq 0, 0x00CF9A000000FFFF, 0x00CF92000000FFFF
    dq 0x00009A000000FFFF, 0x000092000000FFFF
gdt_ptr:
    dw gdt_ptr - gdt - 1
    dd LOWADDR(gdt)
real_idt:
    dw 0x03FF
    dd 0
gdt_saved: times 6 db 0
idt_saved: times 6 db 0
stack: dd 0
cr0_saved: dd 0
cr3_saved: dd 0
return_ip: dd 0
cs_saved: dw 0
ds_saved: dw 0
es_saved: dw 0
fs_saved: dw 0
gs_saved: dw 0
ss_saved: dw 0
pic_saved: dw 0
result: dd 0
low_end:

%if low_end - low_start > BUFFER - LOW
    %error VBE thunk overlaps the transfer buffer
%endif

%ifidn __OUTPUT_FORMAT__,elf32
section .note.GNU-stack noalloc noexec nowrite progbits
%endif
