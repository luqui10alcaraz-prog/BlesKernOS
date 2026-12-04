#!/usr/bin/env python3
"""Run the actual 16-bit OEM walker in QEMU with a deliberately hostile BIOS."""
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]
source = (ROOT / 'boot/stage2.asm').read_text()
start = source.index('find_vbe_oem_exact:')
walker = source[start:source.index('\n%endif', start)]
boot = r'''
bits 16
org 0x7c00
cli
xor ax,ax
mov ds,ax
mov es,ax
mov ss,ax
mov sp,0x7c00
sti
mov bx,0x7e00
mov ax,0x0208
mov cx,2
xor dh,dh
int 0x13
jc $
jmp 0:0x7e00
times 510-($-$$) db 0
dw 0xaa55
'''
program = r'''
bits 16
org 0x7e00
VBE_INFO equ 0x900
VBE_MODEINFO equ 0x800
xor ax,ax
mov ds,ax
mov word [0x40],bios
mov word [0x42],0
mov word [vbe_search_width],1400
mov word [vbe_search_height],1050
mov byte [vbe_search_bpp],32
mov byte [case_id],0
.case:
mov word [queries],0
; A bounded list with no terminator must stop at exactly 512 entries.
mov di,0x2000
mov cx,512
mov ax,0x1a7
rep stosw
mov word [0x2002],0xffff
cmp byte [case_id],3
jne .not_long
mov word [0x2002],0x1a7
.not_long:
mov word [0xfffe],0x145
; Write the entry beyond a 64-KiB boundary without truncating its address.
mov edi,0x10000
mov word [edi],0x1a7
mov bx,0x1234
mov cx,0x2345
mov dx,0x3456
mov esi,0xabc45678
mov di,0x5678
mov ax,0x6789
mov fs,ax
mov ax,0x789a
mov es,ax
call find_vbe_oem_exact
cmp bx,0x1234
jne fail
cmp cx,0x2345
jne fail
cmp dx,0x3456
jne fail
cmp esi,0xabc45678
jne fail
cmp di,0x5678
jne fail
mov bx,fs
cmp bx,0x6789
jne fail
mov bx,es
cmp bx,0x789a
jne fail
cmp byte [case_id],0
je .found
cmp byte [case_id],5
je .found
cmp byte [case_id],9
je .found
cmp byte [case_id],10
je .found
test ax,ax
jnz fail
cmp byte [case_id],3
jne .next
cmp word [queries],512
jne fail
jmp .next
.found:
cmp ax,0x1a7
jne fail
cmp byte [case_id],5
jne .next
cmp word [queries],2
jne fail
.next:
xor ax,ax
mov es,ax
inc byte [case_id]
cmp byte [case_id],9
jne .not16
mov byte [vbe_search_bpp],16
.not16:
cmp byte [case_id],10
jne .not8
mov byte [vbe_search_bpp],8
.not8:
cmp byte [case_id],11
jne .not32
mov byte [vbe_search_bpp],32
.not32:
cmp byte [case_id],13
jb .case
mov al,'P'
out 0xe9,al
mov al,16
out 0xf4,al
hlt
fail:
mov al,'F'
out 0xe9,al
mov al,17
out 0xf4,al
hlt

bios:
cmp ax,0x4f00
je .controller
cmp ax,0x4f01
jne fail
inc word [queries]
mov word [0x800],0x99
mov word [0x812],1400
mov word [0x814],1050
mov byte [0x818],1
mov al,[vbe_search_bpp]
mov byte [0x819],al
mov byte [0x81b],6
cmp al,8
jne .not_packed
mov byte [0x81b],4
.not_packed:
cmp cx,0x145
jne .native
mov word [0x812],800
.native:
cmp byte [case_id],2
je .wrong_width
cmp byte [case_id],3
je .wrong_width
cmp byte [case_id],12
jne .width_ok
.wrong_width:
mov word [0x812],1024
.width_ok:
cmp byte [case_id],6
je .bad_status
cmp byte [case_id],7
jne .attr_ok
mov word [0x800],0x19
.attr_ok:
cmp byte [case_id],8
jne .planes_ok
mov byte [0x818],2
.planes_ok:
cmp byte [case_id],11
jne .good
mov byte [0x81b],4
jmp .good
.controller:
cmp dword [0x900],0x32454256
jne fail
mov dword [0x900],0x41534556
mov word [0x904],0x0200
mov dword [0x90e],0x00002000
cmp byte [case_id],1
jne .sig_ok
mov dword [0x900],0
.sig_ok:
cmp byte [case_id],4
jne .ptr_ok
mov dword [0x90e],0xffffffff
.ptr_ok:
cmp byte [case_id],5
jne .good
mov dword [0x90e],0x0000fffe
.good:
mov ax,0x004f
jmp .clobber
.bad_status:
mov ax,0x014f
.clobber:
; Simulate firmware that destroys general and segment registers.
mov bx,0x1111
mov cx,bx
mov dx,bx
mov esi,0xdeadbeef
mov di,bx
mov ds,bx
mov es,bx
mov fs,bx
iret

case_id db 0
queries dw 0
vbe_search_width dw 0
vbe_search_height dw 0
vbe_search_bpp db 0
''' + walker
with tempfile.TemporaryDirectory(prefix='bk-oem-') as tmp:
    out = Path(tmp)
    for name, asm in [('boot', boot), ('program', program)]:
        (out / (name + '.asm')).write_text(asm)
        subprocess.run(['nasm', '-f', 'bin', str(out / (name + '.asm')),
                        '-o', str(out / (name + '.bin'))], check=True)
    payload = (out / 'program.bin').read_bytes()
    assert len(payload) <= 4096
    image = out / 'test.img'
    image.write_bytes(((out / 'boot.bin').read_bytes() + payload).ljust(1474560, b'\0'))
    log = out / 'debug.log'
    result = subprocess.run(['qemu-system-i386', '-accel', 'tcg', '-cpu', 'pentium3',
        '-m', '16', '-drive', f'file={image},format=raw,if=floppy', '-boot', 'a',
        '-display', 'none', '-serial', 'none', '-monitor', 'none', '-no-reboot',
        '-debugcon', 'file:' + str(log), '-device', 'isa-debug-exit,iobase=0xf4,iosize=0x04'],
        timeout=20, capture_output=True)
    assert result.returncode == 33 and log.read_bytes() == b'P', (result, log.read_bytes())
print('PASS: actual 16-bit BIOS walker: OEM mode, invalid signature/status/attributes/planes/layout, 512-entry bound, 20-bit pointer guard, 64-KiB crossing, 8/16/32 bpp and clobbered registers')
