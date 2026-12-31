; Test program for the ATtiny85: LED on leg 3 (PB4), 0.5 s on, 0.5 s off.
; The watchdog's own 128 kHz clock gives the time, so the speed does not depend on the clock fuses.
; Build and compare with src/core/avr_blink.h: avr/check.sh
.equ MCUSR, 0x34
.equ WDTCR, 0x21
.equ PINB,  0x16
.equ DDRB,  0x17
        cli
        ldi  r16, 0
        out  MCUSR, r16         ; forget an old watchdog reset
        ldi  r16, 0x18          ; WDCE | WDE: allow the change
        ldi  r17, 0xC5          ; WDIF | WDIE | 0.5 s, no reset
        wdr
        out  WDTCR, r16
        out  WDTCR, r17
        sbi  DDRB, 4
loop:   in   r18, WDTCR
        sbrs r18, 7             ; WDIF: half a second is over
        rjmp loop
        out  WDTCR, r17         ; clear it
        sbi  PINB, 4            ; writing 1 to PIN changes the output
        rjmp loop
