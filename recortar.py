import sys
from PIL import Image, ImageDraw
import numpy as np
from scipy import ndimage
src, out = sys.argv[1], sys.argv[2]
im = Image.open(src).convert("RGB")
B = dict(
 feliz=(10,50,204,257), triste=(405,50,581,257), sorprendido=(778,48,963,257), enojado=(1158,52,1344,257),
 dormilon=(8,310,205,485), avergonzado=(405,310,583,486), decidido=(780,308,962,486), decepcionado=(1163,310,1345,486),
 furioso=(8,533,204,690), alegre=(405,534,590,690), preocupado=(785,544,966,690), timido=(1163,540,1345,690),
 enfadado=(8,729,197,851), confiado=(403,731,594,851), conmovido=(783,732,969,851), especial=(1167,732,1345,851))
sheet = Image.new("RGB",(800,840),(90,90,110))
for i,(n,b) in enumerate(B.items()):
    c = im.crop(b); a = np.array(c).astype(int)
    m = a.max(axis=2) > 45
    m = np.pad(m, 20)
    y,x = np.ogrid[-9:10,-9:10]
    m = ndimage.binary_closing(m, structure=x*x+y*y<=81)
    m = ndimage.binary_fill_holes(m)
    m = ndimage.binary_dilation(m, iterations=2)[20:-20,20:-20]
    # la cara es negra igual que el fondo: rellenar entre sombrero y bufanda
    g = (a[:,:,1]>150)&(a[:,:,0]<130); p = (a[:,:,0]>180)&(a[:,:,1]<140)&(a[:,:,2]>90)
    if n != "especial":
        W = a.shape[1]
        for x in range(int(W*.30), int(W*.74)):
            ys = np.where(g[:,x]|p[:,x])[0]
            if len(ys): m[ys[0]:ys[-1]+1, x] = True
    # quitar restos de los marcos de titulo (tiras planas arriba)
    lab,_ = ndimage.label(m)
    for k,sl in enumerate(ndimage.find_objects(lab)):
        if sl[0].start < 8 and sl[0].stop < 14: m[lab==k+1] = False
    m[:5,:] = False
    r = c.convert("RGBA"); r.putalpha(Image.fromarray((m*255).astype(np.uint8)))
    r.save(f"{out}/{n}.png")
    sheet.paste(r,((i%4)*200,(i//4)*210),r)
sheet.save("/tmp/sheet.png")
