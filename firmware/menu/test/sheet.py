"""One picture of all test screens: python sheet.py <work folder> [name part]"""
import glob,sys
from PIL import Image, ImageDraw
B=sys.argv[1]; part=sys.argv[2] if len(sys.argv)>2 else ''
fs=sorted(f for f in glob.glob(B+'/out/*.pgm') if part in f.split('/')[-1]); W=min(6,max(1,len(fs))); k=2 if len(fs)>12 else 3
im=Image.new('L',(W*(128*k+10),-(-len(fs)//W)*(64*k+24)),90); d=ImageDraw.Draw(im)
for i,f in enumerate(fs):
    x,y=i%W*(128*k+10)+5,i//W*(64*k+24)+16
    im.paste(Image.open(f).resize((128*k,64*k),0),(x,y)); d.text((x,y-13),f.split('/')[-1][:-4],fill=255)
im.save(B+'/sheet.png')
