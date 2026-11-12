; BENCH.COM: the market's DOS bench loader (no extender, no toolchain: nasm). Through XMS it loads BENCH.BIN (the
; 32-bit payload, linked at 4 MB) and STATE.BIN (at 6 MB), switches to 32-bit flat protected mode, jumps to the
; payload (EBX: the way back, ESI: the linear address of buf for its text), comes back to real mode and writes
; that text to stdout.
; Memory: XMS block locked at or below 0x3E0000 and reaching 32 MB (DOSBox-X memsize=64, ems=false).
bits 16
org 100h

PAYLOAD equ 400000h
STATEA  equ 600000h
BLOCKKB equ 40960

start:
    mov ax, cs
    mov [rmseg], ax
    mov [savesp], sp
    mov ax, 4300h                   ; XMS?
    int 2Fh
    cmp al, 80h
    mov dx, m_xms
    jne fail
    mov ax, 4310h
    int 2Fh
    mov [xms], bx
    mov [xms+2], es
    push cs
    pop es
    mov ah, 05h                     ; local A20 on
    call far [xms]
    mov dx, m_a20
    test ax, ax
    jz fail
    mov ah, 09h                     ; allocate
    mov dx, BLOCKKB
    call far [xms]
    test ax, ax
    jz e_alloc
    mov [handle], dx
    mov ah, 0Ch                     ; lock: DX:BX = the block's address
    mov dx, [handle]
    call far [xms]
    test ax, ax
    jz e_lock
    mov [phys], bx
    mov [phys+2], dx
    cmp dword [phys], 3E0000h
    ja e_addr
    mov dx, f_bin
    mov ebx, PAYLOAD
    call load
    mov dx, f_state
    mov ebx, STATEA
    call load

    xor eax, eax                    ; the 16-bit descriptors and the GDT's base: this segment
    mov ax, cs
    shl eax, 4
    mov [code16+2], ax
    mov [data16+2], ax
    mov ecx, eax
    shr ecx, 16
    mov [code16+4], cl
    mov [data16+4], cl
    add eax, gdt
    mov [gdtr+2], eax
    mov ah, 03h                     ; A20 on, globally (DOS may turn the local one off again)
    call far [xms]
    cli
    in al, 92h                      ; and through the fast gate, right before protected mode
    or al, 2
    and al, 0FEh
    out 92h, al
    o32 lgdt [gdtr]
    mov eax, cr0
    or al, 1
    mov cr0, eax
    xor esi, esi                    ; ESI: where the payload writes its text (buf, conventional memory)
    mov si, cs
    shl esi, 4
    add esi, buf
    mov byte [buf], 0
    mov ebx, pm16_back
    jmp dword 08h:PAYLOAD

pm16_back:                          ; 16-bit protected mode (CS = 18h): real-mode limits, then real mode
    mov ax, 20h
    mov ds, ax
    mov es, ax
    mov fs, ax
    mov gs, ax
    mov ss, ax
    mov eax, cr0
    and al, 0FEh
    mov cr0, eax
    db 0EAh
    dw rm_back
rmseg dw 0
rm_back:
    mov ax, cs
    mov ds, ax
    mov es, ax
    mov fs, ax
    mov gs, ax
    mov ss, ax
    mov sp, [savesp]
    o32 lidt [rmidt]
    sti

    mov cx, 0                       ; its length (NUL-terminated, at most 4096)
    mov di, buf
.len:
    cmp byte [di], 0
    je .lend
    inc di
    inc cx
    cmp cx, 4096
    jb .len
.lend:
    mov bx, 1                       ; to stdout (run.sh: > OUT.TXT; a file created here stayed empty on the host)
    mov ah, 40h
    mov dx, buf
    int 21h
.free:
    mov ah, 0Dh                     ; unlock, free
    mov dx, [handle]
    call far [xms]
    mov ah, 0Ah
    mov dx, [handle]
    call far [xms]
    mov ax, 4C00h
    int 21h

e_alloc:
    mov dx, m_alloc
    jmp fail
e_lock:
    mov dx, m_lock
    jmp fail
e_addr:
    mov dx, m_addr
fail:                               ; DX = the message ($-terminated)
    mov ah, 09h
    int 21h
    mov ax, 4C01h
    int 21h

; load the file named at DX to the linear address EBX (32 KB chunks through buf)
load:
    mov ax, 3D00h
    int 21h
    jc .err
    mov [fh], ax
.next:
    push ebx
    mov ah, 3Fh
    mov bx, [fh]
    mov cx, 8000h
    mov dx, buf
    int 21h
    pop ebx
    jc .err
    test ax, ax
    jz .done
    movzx eax, ax
    push eax
    inc eax                         ; (XMS moves an even count)
    and al, 0FEh
    mov [mv_len], eax
    mov word [mv_sh], 0
    mov word [mv_so], buf
    mov [mv_so+2], cs
    mov ax, [handle]
    mov [mv_dh], ax
    mov eax, ebx
    sub eax, [phys]
    mov [mv_do], eax
    mov si, mv
    mov ah, 0Bh
    push ebx
    call far [xms]
    pop ebx
    pop ecx
    test ax, ax
    jz .err
    add ebx, ecx
    jmp .next
.done:
    mov ah, 3Eh
    mov bx, [fh]
    int 21h
    ret
.err:
    mov dx, m_file
    jmp fail

align 8
gdt:    dq 0
code32: dw 0FFFFh, 0
        db 0, 9Ah, 0CFh, 0
data32: dw 0FFFFh, 0
        db 0, 92h, 0CFh, 0
code16: dw 0FFFFh, 0
        db 0, 9Ah, 0, 0
data16: dw 0FFFFh, 0
        db 0, 92h, 0, 0
gdtr:   dw 5 * 8 - 1
        dd 0
rmidt:  dw 3FFh
        dd 0
xms:    dd 0
handle: dw 0
phys:   dd 0
savesp: dw 0
fh:     dw 0
mv:                                 ; the XMS move (function 0Bh)
mv_len: dd 0
mv_sh:  dw 0
mv_so:  dd 0
mv_dh:  dw 0
mv_do:  dd 0
f_bin:    db 'BENCH.BIN', 0
f_state:  db 'STATE.BIN', 0
m_xms:   db 'no XMS$'
m_a20:   db 'A20 failed$'
m_alloc: db 'XMS: no 40 MB block$'
m_lock:  db 'XMS: lock failed$'
m_addr:  db 'XMS block above 3E0000h$'
m_file:  db 'file error$'

align 16
buf:
