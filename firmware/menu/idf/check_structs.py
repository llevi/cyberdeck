# Finds structs that have a different size in different parts of the program.   odr.py <elf>
import sys, collections
from elftools.elf.elffile import ELFFile
d=ELFFile(open(sys.argv[1],'rb')).get_dwarf_info(); S=collections.defaultdict(lambda: collections.defaultdict(set))
def walk(die,prefix,cu,depth):
    for c in die.iter_children():
        t=c.tag
        n=c.attributes.get('DW_AT_name'); n=n.value.decode() if n else None
        if t in('DW_TAG_structure_type','DW_TAG_class_type','DW_TAG_union_type'):
            s=c.attributes.get('DW_AT_byte_size')
            if n and s and 'DW_AT_declaration' not in c.attributes: S[prefix+n][s.value].add(cu)
            if n and depth<4 and c.has_children: walk(c,prefix+n+'::',cu,depth+1)
        elif t=='DW_TAG_typedef' and depth==0 and n and 'DW_AT_type' in c.attributes:
            r=c.get_DIE_from_attribute('DW_AT_type'); s=r.attributes.get('DW_AT_byte_size')
            if s and 'DW_AT_name' not in r.attributes and r.tag in('DW_TAG_structure_type','DW_TAG_union_type'): S[prefix+n][s.value].add(cu)
        elif t=='DW_TAG_namespace': walk(c,prefix+(n or '(anon)')+'::',cu,depth)
for cu in d.iter_CUs():
    top=cu.get_top_DIE(); walk(top,'',top.attributes['DW_AT_name'].value.decode(errors='replace'),0)
bad=0
for n,v in sorted(S.items()):
    if len(v)>1 and '(anon)' not in n:
        bad+=1; print(n,{s:(len(c),sorted(x.split('/work/')[-1][-70:] for x in c)[:2]) for s,c in v.items()})
print(len(S),'structs,',bad,'with different sizes')
sys.exit(bad>0)
