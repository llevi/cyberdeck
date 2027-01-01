; ATtiny85: push button + voltage. Button from leg 2 (PB3) to GND, output on leg 3 (PB4). Two versions, chosen by the deck:
;   LED version:   leg 3 high = on. A press changes the LED.
;   power version: leg 3 low = on, for a PNP transistor or a P-channel MOSFET in the plus wire.
;                  A press switches on. When it is on, only a press of 1 second switches off.
; Both: held for 5 seconds = always off. Off after every start, and a button that is held at the start does nothing until it is released.
; Against noise: a press or release counts only after about 50 ms without a break, and after every change new presses are ignored for 0.3 s.
; It sleeps while nobody presses or asks. The deck can ask for the voltage while this runs: it pulls leg 7 (PB2) low, the chip
; measures and pulls leg 6 (PB1) low when it is ready, then sends 7 bytes: a new bit after every rise of leg 7. A lost deck is given up after a short time.
; The deck fills in the four numbers after "start": ADC speed for this chip's clock, the chip's two factory bytes, and the version.
.equ ADCH,   0x05
.equ ADCL,   0x04
.equ ADCSRA, 0x06
.equ ADMUX,  0x07
.equ ACSR,   0x08
.equ DIDR0,  0x14
.equ PCMSK,  0x15
.equ PINB,   0x16
.equ DDRB,   0x17
.equ PORTB,  0x18
.equ WDTCR,  0x21
.equ MCUSR,  0x34
.equ MCUCR,  0x35
.equ GIFR,   0x3A
.equ GIMSK,  0x3B
.equ STACKL,    0x3D
.equ STACKH,    0x3E
; times in steps of 16 ms
.equ REAL,   4                  ; 48 to 64 ms: a press or release is real
.equ QUIET,  19                 ; 0.3 s: no new press after a change
.equ OFF1,   63                 ; 1 s: power off
.equ HOLD,   313                ; 5 s: always off
; r15 quiet time, r18 button now, r19, r23 factory bytes, r20 ADC start, r21 zero, r26 check byte, r27 bit 0: power version
; r29 debounce, r31:r30 time the button is held
; r28 bit 0: button is down (debounced), bit 1: leg 7 was high, so a new question may come, bit 2: watchdog clock runs,
;     bit 4: it was on before this press, bit 5: on
        rjmp start
        reti                    ; not used
        reti                    ; pin change: only wakes the chip
start:  ldi  r20, 0xC3
        ldi  r19, 0x00
        ldi  r23, 0x00
        ldi  r27, 0x00
        ldi  r21, 0
        ldi  r16, 0x5F          ; stack at the end of the RAM
        out  STACKL, r16
        ldi  r16, 0x02
        out  STACKH, r16
        out  MCUSR, r21
        ldi  r16, 0x18
        out  WDTCR, r16
        out  WDTCR, r21
        ldi  r28, 1             ; off, and the button must be up once before it counts
        ldi  r16, 0x0C          ; pull-ups for the button and leg 7
        out  PORTB, r16
        rcall apply             ; first the level, then the output: no short "on"
        ldi  r16, 0x10
        out  DDRB, r16
        ldi  r16, 0x03
        out  DIDR0, r16
        ldi  r16, 0x80
        out  ACSR, r16
        ldi  r16, 0x0C          ; both legs wake the chip
        out  PCMSK, r16
        ldi  r16, 0x20
        out  GIMSK, r16
        ldi  r16, 0x30          ; sleep = power down
        out  MCUCR, r16
        mov  r15, r21
        ldi  r29, 0
        ldi  r30, 0
        ldi  r31, 0
        clt

main:   sbic PINB, 2
        rjmp high
        sbrs r28, 1
        rjmp button
        ldi  r16, 200           ; a question is long, noise is short
sure:   sbic PINB, 2
        rjmp high
        dec  r16
        brne sure
        andi r28, 0xFD
        rcall talk
        rjmp main
high:   ori  r28, 2
button: sbrc r28, 0
        rjmp active
        sbis PINB, 3
        rjmp active
        ldi  r29, 0
        cp   r15, r21
        brne active
        ; nothing to do
        ldi  r16, 0x80          ; watchdog clock off
        out  WDTCR, r16
        andi r28, 0xFB
        ldi  r16, 0x20
        out  GIFR, r16
        sbis PINB, 3            ; look again: a change from here on wakes the chip
        rjmp main
        sbis PINB, 2
        rjmp low
        sbrs r28, 1
        rjmp main
        rjmp doze
low:    sbrc r28, 1
        rjmp main
doze:   sei
        sleep
        cli
        rjmp main

active: sbrc r28, 2
        rjmp look
        ori  r28, 4
        wdr
        ldi  r16, 0xC0          ; watchdog as a 16 ms clock, no reset
        out  WDTCR, r16
look:   ldi  r18, 0
        sbis PINB, 3
        ldi  r18, 1
        mov  r17, r28
        andi r17, 1
        cpse r18, r17
        rjmp tick
        ldi  r29, 0             ; every short break starts the count again
tick:   in   r16, WDTCR
        sbrs r16, 7
        rjmp main
        ldi  r16, 0xC0
        out  WDTCR, r16
        cp   r15, r21
        breq 1f
        dec  r15
1:      cp   r18, r17
        breq same
        sbrs r18, 0
        rjmp count
        cp   r15, r21           ; a new press, but too soon after a change
        breq count
        ldi  r29, 0
        rjmp main
count:  inc  r29
        cpi  r29, REAL
        brsh real
        rjmp main
real:   ldi  r29, 0
        ldi  r30, 0
        ldi  r31, 0
        ldi  r17, 1
        eor  r28, r17
        andi r28, 0xEF
        sbrs r28, 0
        rjmp main               ; released
        sbrc r27, 0
        rjmp power
        ldi  r17, 0x20          ; LED version: change it
        eor  r28, r17
        rjmp change
power:  sbrc r28, 5
        rjmp ison
        ori  r28, 0x20
        rjmp change
ison:   ori  r28, 0x10          ; off comes after 1 second
        rjmp main
same:   sbrs r28, 0
        rjmp main
        adiw r30, 1
        sbrs r28, 4
        rjmp five
        cpi  r30, OFF1
        brlo five
        andi r28, 0xCF
        rjmp change
five:   cpi  r30, lo8(HOLD)
        ldi  r16, hi8(HOLD)
        cpc  r31, r16
        brsh long
        rjmp main
long:   sbiw r30, 1
        sbrs r28, 5
        rjmp main
        andi r28, 0xDF
change: ldi  r16, QUIET
        mov  r15, r16
        rcall apply
        rjmp main

apply:  mov  r16, r28           ; on or off to leg 3
        swap r16
        lsr  r16                ; bit 5 is bit 0 now
        eor  r16, r27
        sbrc r16, 0
        sbi  PORTB, 4
        sbrs r16, 0
        cbi  PORTB, 4
        ret

talk:   ldi  r16, 0x0C          ; 1.1 V reference against VCC, as in volt.S
        out  ADMUX, r16
        ldi  r24, 0
        ldi  r25, 0
        ldi  r18, 128
next:   out  ADCSRA, r20
wait:   sbic ADCSRA, 6
        rjmp wait
        in   r16, ADCL
        in   r17, ADCH
        cpi  r18, 65
        brsh skip
        add  r24, r16
        adc  r25, r17
skip:   dec  r18
        brne next
        out  ADCSRA, r21
        cbi  PORTB, 1           ; leg 6 low = ready
        sbi  DDRB, 1
        ldi  r26, 0xFF
        ldi  r22, 0xA5
        rcall send
        ldi  r22, 0             ; bit 0: on, bit 1: button, bit 2: power version
        sbrc r28, 5
        ori  r22, 1
        sbrc r28, 0
        ori  r22, 2
        sbrc r27, 0
        ori  r22, 4
        rcall send
        mov  r22, r24
        rcall send
        mov  r22, r25
        rcall send
        mov  r22, r19
        rcall send
        mov  r22, r23
        rcall send
        mov  r22, r26
        rcall send
        cbi  DDRB, 1
        cbi  PORTB, 1
        clt
        ret

send:   eor  r26, r22
        ldi  r18, 8
bit:    rcall rise
        sbrc r22, 7
        sbi  PORTB, 1
        sbrs r22, 7
        cbi  PORTB, 1
        add  r22, r22
        rcall fall
        dec  r18
        brne bit
        ret

rise:   ldi  r16, 0             ; T = the deck is gone: do not wait any more
        ldi  r17, 0x80
rise1:  brts done
        sbic PINB, 2
        ret
        subi r16, 1
        sbci r17, 0
        brne rise1
        set
done:   ret
fall:   ldi  r16, 0
        ldi  r17, 0x80
fall1:  brts done
        sbis PINB, 2
        ret
        subi r16, 1
        sbci r17, 0
        brne fall1
        set
        ret
