# Review helper: tiles out/frames/*.jpg into contact sheets (out/sheets/), 4 frames per sheet.
import glob, os, sys
from PIL import Image, ImageDraw
root = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'out')
files = sorted(glob.glob(os.path.join(root, 'frames', '*.jpg')))
os.makedirs(os.path.join(root, 'sheets'), exist_ok=True)
for old in glob.glob(os.path.join(root, 'sheets', '*.jpg')): os.remove(old)
for i in range(0, len(files), 4):
    sheet = Image.new('RGB', (1920, 1080), 'black')
    for k, f in enumerate(files[i:i+4]):
        im = Image.open(f).resize((960, 540), Image.LANCZOS)
        ImageDraw.Draw(im).text((8, 4), os.path.basename(f), fill='white')
        sheet.paste(im, ((k % 2) * 960, (k // 2) * 540))
    sheet.save(os.path.join(root, 'sheets', 'sheet%02d.jpg' % (i // 4)), quality=88)
print(len(files), 'frames')
