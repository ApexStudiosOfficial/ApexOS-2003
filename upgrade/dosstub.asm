; dosstub.asm - the DOS part of SETUP.EXE on the ApexOS 2003 disc (ApexOS 2003).
; ApexOS runs SETUP.EXE as an Apex program (the upgrade from Apex99); Apex97, which runs on APEX-DOS, runs
; its DOS stub instead, and this is it: it explains that Apex97 is upgraded by starting the computer from the
; disc, and offers to restart now. tools/dosstub.py puts it in front of SETUP.EXE's PE headers.
bits 16
org 0
start:
    push cs
    pop ds
    mov dx, msg
    mov ah, 9
    int 21h
.key:
    xor ah, ah                  ; wait for a key
    int 16h
    or al, 20h
    cmp al, 'y'
    je reboot
    cmp al, 'n'
    jne .key
    mov dx, crlf
    mov ah, 9
    int 21h
    mov ax, 4C00h
    int 21h
reboot:
    mov ah, 0Dh                 ; write the disk buffers out first
    int 21h
    mov ax, 40h
    mov es, ax
    mov word [es:72h], 1234h    ; a warm start
    jmp 0FFFFh:0000h
msg db 'ApexOS 2003 Setup', 13, 10, 13, 10
    db 'To upgrade Apex97 to ApexOS 2003, start the computer from this disc:', 13, 10
    db 'leave it in, and press a key when asked to start from the CD.', 13, 10, 13, 10
    db 'Restart now? (Y/N) $'
crlf db 13, 10, '$'
