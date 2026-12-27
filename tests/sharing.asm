; SPDX-License-Identifier: GPL-2.0-or-later
; Run the same program from two nodes. Report progress over COM1.
bits 16
org 100h

    mov dx, drop
    mov ax, 3d00h
    int 21h
    jc fail
    mov bx, ax
    mov dx, node
    mov cx, 1
    mov ah, 3fh
    int 21h
    jc fail
    mov ah, 3eh
    int 21h

    cmp byte [node], 'B'
    jne create_turn
    ; Node A already holds GAME.DAT open, so deny-all must fail.
    mov dx, game
    mov ax, 3d12h
    int 21h
    call expect_denied

    ; A created TURN.DAT and denies writes. Create-new must report
    ; "file exists" and even a read-only replacement would truncate it.
    mov dx, turn
    xor cx, cx
    mov ah, 5bh
    int 21h
    jnc fail
    cmp ax, 50h
    jne fail
    mov si, turn
    mov bx, 40h
    xor cx, cx
    mov dx, 2
    mov ax, 6c00h
    int 21h
    call expect_denied
    call rename_turn
    call expect_denied
    mov dx, turn
    mov ah, 41h
    int 21h
    call expect_denied
    jmp open_shared
create_turn:
    mov si, turn
    mov bx, 22h         ; read/write, deny write
    xor cx, cx
    mov dx, 10h         ; create only if absent
    mov ax, 6c00h
    int 21h
    jc fail
    cmp cx, 2
    jne fail
    mov bx, ax
    call write_id       ; leave TURN.DAT open until exit or hangup
open_shared:
    mov dx, game
    mov ax, 3d42h       ; read/write, deny none
    int 21h
    jc fail
    mov bx, ax
    cmp byte [node], 'B'
    je second
    call reserve
    jc fail
    call write_id
    call ready          ; A holds bytes 0 through 65535 until signalled
    mov ax, 5c01h
    call region
    jc fail
    jmp success
second:
    mov ax, 5c00h
    xor cx, cx
    mov dx, 0ffffh
    xor si, si
    mov di, 1
    int 21h             ; overlapping byte
    jnc fail
    cmp ax, 21h
    jne fail
    mov ax, 5c00h
    mov cx, 1
    xor dx, dx
    xor si, si
    mov di, 1
    int 21h             ; adjacent byte
    jc fail
    call ready
    call reserve        ; A has now unlocked or disconnected
    jc fail
    call write_id
    call rename_turn
    jc fail
    mov dx, done
    mov ah, 41h
    int 21h
    jc fail
success:
    mov al, '!'
    call transmit
    mov ax, 4c00h
    int 21h
fail:
    mov al, '?'
    call transmit
    mov ax, 4c01h
    int 21h

expect_denied:
    jnc fail
    cmp ax, 5           ; access denied
    jne fail
    ret

rename_turn:
    mov dx, turn
    mov di, done
    mov ah, 56h
    int 21h
    ret

reserve:
    mov ax, 5c00h
region:
    xor cx, cx
    xor dx, dx
    mov si, 1
    xor di, di
    int 21h
    ret

write_id:
    mov cx, 1
    mov dx, node
    mov ah, 40h
    int 21h
    jc fail
    cmp ax, 1
    jne fail
    ret

ready:
    mov al, [node]
    call transmit
    mov dx, 3fdh
.wait:
    in al, dx
    test al, 1
    jz .wait
    mov dx, 3f8h
    in al, dx
    ret

transmit:
    mov ah, al
    mov dx, 3fdh
.wait:
    in al, dx
    test al, 20h
    jz .wait
    mov dx, 3f8h
    mov al, ah
    out dx, al
    ret

node db 0
drop db 'D:\DOOR.SYS', 0
game db 'C:\GAME.DAT', 0
turn db 'C:\TURN.DAT', 0
done db 'C:\DONE.DAT', 0
