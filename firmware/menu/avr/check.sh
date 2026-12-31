#!/bin/bash
# Assembles the *.S files and compares them with the bytes in the menu.   avr/check.sh   needs: pip install ziglang (PYTHON=its python)
set -e; cd "$(dirname "$0")"; T=$(mktemp -d); P=${PYTHON:-python3}
for n in blink volt button; do $P -m ziglang cc -target avr-freestanding-none -mcpu=attiny85 -c $n.S -o "$T/$n.o" 2>/dev/null; done
$P -I - "$T" ../src/core/avr_programs.h <<'P'
import re,struct,sys
bad=0
for n in ('blink','volt','button'):
    o=open(f'{sys.argv[1]}/{n}.o','rb').read(); off,=struct.unpack_from('<I',o,32); es,cnt,si=struct.unpack_from('<HHH',o,46)      # ELF32: find .text
    S=[struct.unpack_from('<10I',o,off+i*es) for i in range(cnt)]; name=lambda s:o[S[si][4]+s[0]:].split(b'\0')[0]
    t=next(o[s[4]:s[4]+s[5]] for s in S if name(s)==b'.text'); a=list(struct.unpack(f'<{len(t)//2}H',t))
    sym=next(s for s in S if name(s)==b'.symtab')
    for r in (s for s in S if name(s).startswith(b'.rela.text')):                    # the jumps: do the linker's work
        for i in range(0,r[5],12):
            at,info,add=struct.unpack_from('<IIi',o,r[4]+i); d=(struct.unpack_from('<I',o,sym[4]+16*(info>>8)+4)[0]+add-at-2)//2
            if info&255==3: assert -2048<=d<2048; a[at//2]=a[at//2]&0xF000|(d&0xFFF)          # R_AVR_13_PCREL
            else: assert info&255==2 and -64<=d<64; a[at//2]=a[at//2]&0xFC07|(d&0x7F)<<3   # R_AVR_7_PCREL
    m=re.search(r'AVR_%s\[\] = \{(.*?)\};'%n.upper(),open(sys.argv[2]).read(),re.S); w=[int(x,16) for x in re.findall(r'0x([0-9A-F]{4})\b',m[1])] if m else []
    ok=a==w; bad|=not ok; print(n,len(a),'words','OK, the same' if ok else 'DIFFERENT')
    if not ok: print('\n'.join('  '+' '.join(f'0x{x:04X},' for x in a[i:i+10]) for i in range(0,len(a),10)))
sys.exit(bad)
P
