.org $C000
start:
    lda #0
    sta $0F00
    sta $0F01
    sei
    cld
    ldx #$FF
    txs
    jsr fat_mount
    jsr check
    .if P06_HIGH_CLUSTER
    lda #0
    sta FS_ALLOC_NEXT
    sta FS_ALLOC_NEXT+1
    sta FS_ALLOC_NEXT+3
    lda #1
    sta FS_ALLOC_NEXT+2
    .endif
    lda #<msg_mount
    ldx #>msg_mount
    jsr puts
    ldx #10
name_loop:
    lda name,x
    sta FAT_NAME,x
    dex
    bpl name_loop
    jsr fat_create
    jsr check
    lda #<msg_create
    ldx #>msg_create
    jsr puts
    lda #0
    sta $10
    sta $11
write_loop:
    lda $10
    jsr fat_putc
    jsr check
    inc $10
    bne write_loop
    inc $11
    lda $11
    cmp #9
    bne write_loop
    jsr fat_close
    jsr check
    lda #<msg_write
    ldx #>msg_write
    jsr puts
    jsr fat_unmount
    jsr check
    jsr fat_mount
    jsr check
    jsr fat_open_read
    jsr check
    lda #0
    sta $10
    sta $11
read_loop:
    jsr fat_getc
    jsr check
    cmp $10
    beq test_branch_1
    jmp fail
test_branch_1:
    inc $10
    bne read_loop
    inc $11
    lda $11
    cmp #9
    bne read_loop
    jsr fat_getc
    bcs test_branch_2
    jmp fail
test_branch_2:
    cmp #1
    beq test_branch_3
    jmp fail
test_branch_3:
    jsr fat_close
    jsr check
    lda #<msg_read
    ldx #>msg_read
    jsr puts
    ; Append to a partially filled sector, then cross its boundary.
    jsr fat_open_append
    jsr check
    lda #0
    sta $10
append_loop:
    lda #$A5
    jsr fat_putc
    jsr check
    inc $10
    bne append_loop
    lda #$5A
    jsr fat_putc
    jsr check
    jsr fat_close
    jsr check
    lda #<msg_append
    ldx #>msg_append
    jsr puts
    jsr fat_unmount
    jsr check
    jsr fat_mount
    jsr check
    jsr fat_open_read
    jsr check
    ; offset 511, then 512 across sector boundary.
    lda #$FF
    sta FAT_SEEK_OFFSET
    lda #1
    sta FAT_SEEK_OFFSET+1
    lda #0
    sta FAT_SEEK_OFFSET+2
    sta FAT_SEEK_OFFSET+3
    jsr fat_seek
    jsr check
    jsr fat_getc
    jsr check
    cmp #$FF
    beq seek_512
    jmp fail
seek_512:
    lda #0
    sta FAT_SEEK_OFFSET
    lda #2
    sta FAT_SEEK_OFFSET+1
    jsr fat_seek
    jsr check
    jsr fat_getc
    jsr check
    cmp #0
    beq seek_tail
    jmp fail
seek_tail:
    lda #$FF
    sta FAT_SEEK_OFFSET
    lda #8
    sta FAT_SEEK_OFFSET+1
    jsr fat_seek
    jsr check
    jsr fat_getc
    jsr check
    cmp #$FF
    beq seek_appended
    jmp fail
seek_appended:
    jsr fat_getc
    jsr check
    cmp #$A5
    beq seek_last
    jmp fail
seek_last:
    lda #0
    sta FAT_SEEK_OFFSET
    lda #10
    sta FAT_SEEK_OFFSET+1
    jsr fat_seek
    jsr check
    jsr fat_getc
    jsr check
    cmp #$5A
    beq seek_eof
    jmp fail
seek_eof:
    jsr fat_getc
    bcs seek_eof_code
    jmp fail
seek_eof_code:
    cmp #1
    beq seek_invalid
    jmp fail
seek_invalid:
    lda #2
    sta FAT_SEEK_OFFSET
    jsr fat_seek
    bcs seek_invalid_code
    jmp fail
seek_invalid_code:
    cmp #ERR_MODE
    beq seek_close
    jmp fail
seek_close:
    jsr fat_close
    jsr check
    lda #<msg_seek
    ldx #>msg_seek
    jsr puts
    ; Create 20 short-name files, enough to extend a one-sector FAT32 root.
    lda #0
    sta $10
more_files:
    ldx #10
more_name:
    lda name,x
    sta FAT_NAME,x
    dex
    bpl more_name
    lda $10
    clc
    adc #'A'
    sta FAT_NAME
    lda #'X'
    sta FAT_NAME+1
    jsr fat_create
    jsr check
    jsr fat_close
    jsr check
    inc $10
    lda $10
    cmp #20
    bne more_files
    jsr fat_dir_first
    jsr check
    lda #1
    sta $10
enum_next:
    jsr fat_dir_next
    bcs enum_done
    inc $10
    jmp enum_next
enum_done:
    cmp #ERR_EOF
    beq enum_count
    jmp fail
enum_count:
    lda $10
    cmp #21
    beq enum_ok
    jmp fail
enum_ok:
    lda #<msg_dir
    ldx #>msg_dir
    jsr puts
    ldx #10
delete_name:
    lda name,x
    sta FAT_NAME,x
    dex
    bpl delete_name
    lda #'A'
    sta FAT_NAME
    lda #'X'
    sta FAT_NAME+1
    ; Grow the empty AX6.BIN file through two sectors before deleting it.
    jsr fat_open_append
    jsr check
    lda #0
    sta $10
    sta $11
delete_fill:
    lda #$DA
    jsr fat_putc
    jsr check
    inc $10
    bne delete_fill
    inc $11
    lda $11
    cmp #3
    bne delete_fill
    jsr fat_close
    jsr check
    jsr fat_delete
    jsr check
    jsr fat_open_read
    bcs delete_missing
    jmp fail
delete_missing:
    cmp #ERR_NOT_FOUND
    beq delete_ok
    jmp fail
delete_ok:
    lda #<msg_delete
    ldx #>msg_delete
    jsr puts
    ; Reuse deleted slot; leave both files for independent host verification.
    jsr fat_create
    jsr check
    lda #$C3
    jsr fat_putc
    jsr check
    jsr fat_close
    jsr check
    jsr fat_unmount
    jsr check
    ldx #0
pass_loop:
    lda pass,x
    beq done
    sta $9030
    inx
    bne pass_loop
check:
    bcs fail
    rts
fail:
    sta $0F01
    lda #<msg_fail
    ldx #>msg_fail
    jsr puts
    lda #$FF
    sta $0F00
    jmp halt
done:
    lda #1
    sta $0F00
halt:
    jmp halt
puts:
    sta $12
    stx $13
    ldy #0
puts_loop:
    lda ($12),y
    beq puts_done
    sta $9030
    iny
    bne puts_loop
puts_done:
    rts
msg_mount: .byte "MOUNT PASS",10,0
msg_create: .byte "CREATE PASS",10,0
msg_write: .byte "WRITE PASS",10,0
msg_read: .byte "READ PASS",10,0
msg_append: .byte "APPEND PASS",10,0
msg_seek: .byte "SEEK PASS",10,0
msg_dir: .byte "DIRECTORY PASS",10,0
msg_delete: .byte "DELETE PASS",10,0
msg_fail: .byte "FAIL",10,0
name: .byte "P06     BIN"
pass: .byte "ALL PASS",10,0
