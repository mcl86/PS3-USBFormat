from PIL import Image,ImageDraw,ImageFont
f=ImageFont.truetype('/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf',64)
chars=''.join(chr(c) for c in range(32,127))+''.join(chr(c) for c in range(0x410,0x450))+'Ёё№÷×−±⌫←↑→↓✕○□△—«»'
out=['#define GH 80','#define NG %d'%len(chars)]
data=[];info=[]
for ch in chars:
    w=max(1,round(f.getlength(ch)))
    im=Image.new('L',(w,80),0); ImageDraw.Draw(im).text((0,4),ch,font=f,fill=255)
    info.append('{%d,%d,%d}'%(ord(ch),w,len(data))); data+=list(im.tobytes())
out.append('static const struct { int code, w, off; } glyphs[NG] = {%s};'%','.join(info))
out.append('static const unsigned char alpha[] = {%s};'%','.join(map(str,data)))
open('include/font.h','w').write('\n'.join(out))
