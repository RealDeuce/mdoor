; SPDX-License-Identifier: GPL-2.0-or-later

; Check the mappings and carrier, echo 256 bytes and leave the last
; transmit byte for the emulator to drain.
bits 16
org 100h
    mov dx, drop
    mov ax, 3d00h
    int 21h
    jc fail
    mov bx, ax
    mov ah, 3eh
    int 21h
    mov dx, drop
    mov ax, 3d02h
    int 21h
    jnc fail
    mov dx, 3feh
    in al, dx
    test al, 80h
    jz fail
    mov cx, 256
receive:
    mov dx, 3fdh
    in al, dx
    test al, 1
    jz receive
    mov dx, 3f8h
    in al, dx
    mov bl, al
transmit:
    mov dx, 3fdh
    in al, dx
    test al, 20h
    jz transmit
    mov dx, 3f8h
    mov al, bl
    out dx, al
    loop receive
    mov ax, 4c2ah
    int 21h
fail:
    mov ax, 4c01h
    int 21h
drop db 'D:\OTHER.TXT', 0
