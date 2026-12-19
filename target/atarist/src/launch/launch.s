; md-console's launch image: the cartridge the ST boots a game from.
; (C) 2023-2026 by Diego Parrilla
; License: GPL v3
;
; After a launch the RP serves this image instead of the menu's. It is the
; Drives Emulator's floppy (floppy.s and inc/, copied unchanged from
; md-drives-emulator v1.2.2, the build the collection's verdicts were made
; with) behind this header, which replaces its main.s: no setup screen, no
; GEMDRIVE, ACSI, RTC or pool fix, as the collection's tests ran it. The ST
; boots, TOS runs pre_auto after GEMDOS's init and before booting from disk,
; and floppy.s hooks the disk vectors and boots the game's disk from drive A.
;
; Header format: https://www.atari-forum.com/viewtopic.php?t=14086

ROM4_ADDR           equ $FA0000
FLOPPYEMUL          equ $FA2A00     ; floppy.s, where launch.ld places it

; From inc/sidecart_functions.s (which floppy.s includes for its command
; senders; this header sends no commands).
_p_cookies              equ $5a0        ; pointer to the system Cookie-Jar
COOKIE_JAR_MEGASTE      equ $00010010   ; Mega STE computer
MEGASTE_SPEED_CACHE_REG equ $FFFF8E21   ; Mega STE: bit 0 the cache, bit 1 16 MHz

    include inc/sidecart_macros.s
    include inc/tos.s

; The Drives Emulator's main.s: the Mega STE's setting, given back after.
megaste_hand_back   macro
                    tst.b (sp)
                    beq.s .\@megaste_none
                    move.b 1(sp), MEGASTE_SPEED_CACHE_REG.w
.\@megaste_none:
                    addq.l #2, sp
                    endm

    section
    org ROM4_ADDR
    dc.l $abcdef42                  ; magic number
first:
    dc.l 0                          ; CA_NEXT: no other program
    dc.l $08000000 + pre_auto       ; CA_INIT: after GEMDOS init, before booting from disks
    dc.l 0                          ; CA_RUN
    dc.w GEMDOS_TIME                ; time
    dc.w GEMDOS_DATE                ; date
    dc.l end_pre_auto - pre_auto
    dc.b "LAUNCH",0
    even

pre_auto:
    clr.w -(sp)                     ; the Mega STE's setting, if it is one
    bsr megaste_take                ; at 8 MHz, no cache, as the tests ran
    jsr FLOPPYEMUL                  ; hooks the disk vectors and boots drive A
    megaste_hand_back
    rts

; The Drives Emulator's main.s, unchanged: on a Mega STE, the speed and cache
; register's setting kept in the word on the stack, then 8 MHz.
megaste_take:
    move.l _p_cookies.w, d0
    beq.s .megaste_take_done
    move.l d0, a0
.megaste_take_next:
    move.l (a0)+, d0
    beq.s .megaste_take_done
    cmp.l #'_MCH', d0
    beq.s .megaste_take_mch
    addq.w #4, a0
    bra.s .megaste_take_next
.megaste_take_mch:
    cmp.l #COOKIE_JAR_MEGASTE, (a0)
    bne.s .megaste_take_done
    st 4(sp)                        ; a setting to put back
    move.b MEGASTE_SPEED_CACHE_REG.w, 5(sp)
    bclr #0, MEGASTE_SPEED_CACHE_REG.w
.megaste_take_done:
    rts

end_pre_auto:
    even
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
launch_end:
