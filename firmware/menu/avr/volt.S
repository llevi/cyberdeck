; The ATtiny85 measures its own supply: the internal 1.1 V reference (about, +-10 %) against VCC.
; Result in the EEPROM: 0,1 = sum of 64 readings, 2 = check byte, 3 = marker. The marker is written last.
; The deck changes the first two instructions: ADC speed for this chip's clock, and a new marker for every run.
.equ ADCH,   0x05
.equ ADCL,   0x04
.equ ADCSRA, 0x06
.equ ADMUX,  0x07
.equ EECR,   0x1C
.equ EEDR,   0x1D
.equ EEARL,  0x1E
.equ EEARH,  0x1F
.equ WDTCR,  0x21
.equ MCUSR,  0x34
.equ MCUCR,  0x35
.macro save reg
1:      sbic EECR, 1            ; the last write is not ready
        rjmp 1b
        out  EEARL, r26
        out  EEDR, \reg
        sbi  EECR, 2
        sbi  EECR, 1
        inc  r26
.endm
        ldi  r20, 0xC3          ; ADC on, start, clock / 8
        ldi  r19, 0x00          ; marker
        ldi  r21, 0
        out  MCUSR, r21         ; watchdog off, whatever ran before
        ldi  r16, 0x18
        out  WDTCR, r16
        out  WDTCR, r21
        ldi  r16, 0x0C          ; input = 1.1 V reference, compared with VCC
        out  ADMUX, r16
        ldi  r24, 0
        ldi  r25, 0
        ldi  r18, 128           ; 64 readings to settle, 64 that count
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
        mov  r22, r24
        eor  r22, r25
        com  r22
        ldi  r26, 0
        out  EEARH, r21
        save r24
        save r25
        save r22
        save r19
last:   sbic EECR, 1
        rjmp last
        ldi  r16, 0x30          ; sleep, power down
        out  MCUCR, r16
end:    sleep
        rjmp end
