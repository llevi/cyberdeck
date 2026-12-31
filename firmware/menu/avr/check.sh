#!/bin/bash
# Assembles blink.S and compares it with the bytes in the menu.   avr/check.sh   needs: pip install ziglang (PYTHON=its python)
set -e; cd "$(dirname "$0")"; T=$(mktemp -d); P=${PYTHON:-python3}
$P -m ziglang cc -target avr-freestanding-none -mcpu=attiny85 -c blink.S -o "$T/b.o"
$P -I - "$T/b.o" ../src/core/avr_blink.h <<'P'
import re,struct,sys
o=open(sys.argv[1],'rb').read(); off,=struct.unpack_from('<I',o,32); es,n,si=struct.unpack_from('<HHH',o,46)      # ELF32: find .text
S=[struct.unpack_from('<10I',o,off+i*es) for i in range(n)]; name=lambda s:o[S[si][4]+s[0]:].split(b'\0')[0]
t=next(o[s[4]:s[4]+s[5]] for s in S if name(s)==b'.text'); rel=[s for s in S if name(s).startswith(b'.rela.text')]
w=[int(x,16) for x in re.findall(r'0x([0-9A-F]{4})\b',open(sys.argv[2]).read())]; a=list(struct.unpack(f'<{len(t)//2}H',t))
sym=next(s for s in S if name(s)==b'.symtab')
for r in rel:                                                                    # the jumps: do the linker's work (R_AVR_13_PCREL)
    for i in range(0,r[5],12):
        at,info,add=struct.unpack_from('<IIi',o,r[4]+i); assert info&255==3; to=struct.unpack_from('<I',o,sym[4]+16*(info>>8)+4)[0]+add
        a[at//2]=0xC000|((to-at-2)//2&0xFFF)
bad=[(i,hex(x),hex(y)) for i,(x,y) in enumerate(zip(a,w)) if x!=y]; print('assembler:',' '.join(f'{x:04X}' for x in a)); print('OK, the same' if not bad and len(a)==len(w) else f'DIFFERENT {len(a)} {len(w)} {bad}'); sys.exit(bool(bad or len(a)!=len(w)))
P
