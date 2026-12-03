; Upload exactly 80 bytes from HL. Caller sets VDC address, excludes IRQs,
; preserves BIOS registers and waits for completion before restoring them.
; Poll each byte; BC always holds the full D600/D601 port address.
SECTION code_user
PUBLIC _vdc_stream80
_vdc_stream80:
    ld bc,$d600
    ld a,31
    out (c),a
    ld e,80
stream_next:
    in a,(c)
    or a
    jp p,stream_next
    inc c
    ld a,(hl)
    out (c),a
    dec c
    inc hl
    dec e
    jr nz,stream_next
    ret

; Copy at most (_flt_max) characters (1..79) from (_flt_src) to (_flt_dst), replacing
; anything outside 32..126 with '?', stop at NUL, terminate the copy.
; Leaves _flt_src (and HL) at the first character not copied.
; C equivalent (host build): filter79() in windows.c.
PUBLIC _filter79
EXTERN _flt_src, _flt_dst, _flt_max
_filter79:
    ld a,(_flt_max)     ; 1..79
    ld b,a
    ld hl,(_flt_src)
    ld de,(_flt_dst)
filter_next:
    ld a,(hl)
    or a
    jr z,filter_done
    inc hl
    cp 32
    jr c,filter_bad
    cp 127
    jr c,filter_ok
filter_bad:
    ld a,'?'
filter_ok:
    ld (de),a
    inc de
    djnz filter_next
filter_done:
    xor a
    ld (de),a
    ld (_flt_src),hl
    ret

; Read the UCI response bytes while CTRL ($DF1C) bit 7 (DATA_AV) is set,
; at most 896, storing the first 258 at _reply. Returns the number read
; in HL. Same loop as exchange() in net.c: 16-bit port addresses in BC.
PUBLIC _uci_drain
EXTERN _reply
_uci_drain:
    ld hl,_reply
    ld de,0
    ld bc,$df1c
drain_next:
    in a,(c)
    and $80
    jr z,drain_done
    ld a,d              ; stop at 896 = $0380
    cp $03
    jr c,drain_read
    ld a,e
    cp $80
    jr nc,drain_done
drain_read:
    ld c,$1e
    in a,(c)
    ld c,$1c
    push af             ; keep the byte; store only the first 258 ($0102)
    ld a,d
    or a
    jr nz,drain_skip_hi
    pop af
    ld (hl),a
    inc hl
    jr drain_count
drain_skip_hi:
    cp 1
    jr nz,drain_skip
    ld a,e
    cp 2
    jr nc,drain_skip
    pop af
    ld (hl),a
    inc hl
    jr drain_count
drain_skip:
    pop af
drain_count:
    inc de
    jr drain_next
drain_done:
    ex de,hl
    ret

; editing_keys(set) - fastcall, L=1: save the user's key-table entries for the
; editing keys and set the stock 28 May 87 codes; L=0: put the saved entries back.
; Why and sources: see the comment above keyboard_mode() in input.c. In short:
; CXEQU key$tbl (FD09, common) points to the bank-0 key table (CXKYCODE.ASM,
; 4 codes per matrix position); it is copied with BDOS 50 -> BIOS XMOVE (29:
; C=source bank, B=dest bank) then MOVE (25: DE=source, HL=dest, BC=count).
; CXIO inter$bank$move bounces the bytes through @buffer FE00 (max(count,2)
; bytes), so FE00-FE13 is saved here and put back at the end. The parameter
; block and the bounce buffer must be on the stack (common memory): in VICE a
; block or buffer in bank-1 bss came back wrong.
; Frame at IX: +0..19 bytes copied, +20..27 BDOS 50 block, +28..47 saved @buffer.
; If RETURN (position 1) is not 0D 0D 0D 0D, FD09 is not a Commodore key table:
; _key_table stays 0 and nothing is changed now or on restore.
PUBLIC _editing_keys
_editing_keys:
    push ix
    push iy
    ld ix,-48
    add ix,sp
    ld sp,ix
    ld a,l
    ld (ek_set),a
    push ix
    pop hl
    ld de,28
    add hl,de
    ex de,hl
    ld hl,$fe00
    ld bc,20
    ldir                ; save @buffer
    ld a,(ek_set)
    or a
    jr z,ek_go          ; restore: use the table found when setting (0 = none)
    ld hl,($fd09)       ; key$tbl
    ld (_key_table),hl
    ld de,4
    add hl,de           ; RETURN entry
    ld b,4
    xor a
    call ek_xfer
    ld b,4
    push ix
    pop hl
ek_check:
    ld a,(hl)
    cp 13
    jr nz,ek_bad
    inc hl
    djnz ek_check
    jr ek_go
ek_bad:
    ld hl,0
    ld (_key_table),hl
ek_go:
    ld hl,(_key_table)
    ld a,h
    or l
    jr z,ek_end
    ld hl,_key_saved
    ld (ek_save),hl
    ld iy,ek_ranges
ek_loop:
    ld a,(iy+2)         ; length, 0 = end of list
    or a
    jr z,ek_end
    ld l,(iy+0)
    ld h,(iy+1)
    ld de,(_key_table)
    add hl,de
    push hl             ; bank-0 address of this range
    ld a,(ek_set)
    or a
    ld hl,(ek_save)
    jr z,ek_put         ; restore: write the saved bytes back
    pop hl
    push hl
    ld b,(iy+2)
    xor a
    call ek_xfer        ; user's entries -> frame
    push ix
    pop hl
    ld de,(ek_save)
    ld c,(iy+2)
    ld b,0
    ldir                ; -> _key_saved
    push iy
    pop hl
    inc hl
    inc hl
    inc hl              ; the stock codes follow the length byte
ek_put:
    push ix
    pop de
    ld c,(iy+2)
    ld b,0
    ldir                ; bytes to write -> frame
    ld hl,(ek_save)
    ld c,(iy+2)
    add hl,bc
    ld (ek_save),hl
    pop hl
    ld b,(iy+2)
    ld a,1
    call ek_xfer        ; frame -> key table
    ld c,(iy+2)
    ld b,0
    add iy,bc
    inc iy
    inc iy
    inc iy
    jr ek_loop
ek_end:
    push ix
    pop hl
    ld de,28
    add hl,de
    ld de,$fe00
    ld bc,20
    ldir                ; put @buffer back
    ld hl,48
    add hl,sp
    ld sp,hl
    pop iy
    pop ix
    ret

; HL = bank-0 address, B = count (1..20), A = 0: table -> frame, 1: frame -> table
ek_xfer:
    ld (ix+22),a        ; XMOVE C = source bank
    xor 1
    ld (ix+23),a        ; XMOVE B = destination bank
    push bc
    push hl
    ld (ix+20),29       ; XMOVE
    call ek_bdos50
    pop de              ; DE = bank-0 address
    pop bc
    push ix
    pop hl              ; HL = frame
    ld a,(ix+22)
    or a
    jr z,ek_xfer1
    ex de,hl            ; writing: source = frame, destination = table
ek_xfer1:
    ld (ix+22),b        ; BC = count
    ld (ix+23),0
    ld (ix+24),e        ; DE = source
    ld (ix+25),d
    ld (ix+26),l        ; HL = destination
    ld (ix+27),h
    ld (ix+20),25       ; MOVE
ek_bdos50:
    push ix
    pop hl
    ld de,20
    add hl,de
    ex de,hl            ; DE = parameter block
    ld c,50             ; BDOS 50: direct BIOS call
    push ix
    push iy
    call 5
    pop iy
    pop ix
    ret

SECTION rodata_user
; key-table offset (position*4 + column), length, stock codes (the live 1987 table, read in VICE)
ek_ranges:
    defw 8              ; positions 2-6: CRSR left/right, F7, F1, F3, F5
    defb 20
    defb 6,6,1,1, $86,$86,$87,$87, $80,$80,$81,$81, $82,$82,$83,$83, $84,$84,$85,$85
    defw 107            ; position 26 (G), CONTROL column only: ^G
    defb 1
    defb 7
    defw 332            ; positions 83-86: top up, down, left, right arrow keys
    defb 16
    defb 5,5,5,$12, $18,$18,$18,3, $13,$13,$13,$8d, 4,4,4,$8e
    defw 0
    defb 0

SECTION bss_user
PUBLIC _key_table, _key_saved
_key_table: defs 2
_key_saved: defs 37
ek_save:    defs 2
ek_set:     defs 1
