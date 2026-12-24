"""Put renders next to the reference photos and on top of them (50 %). The photos stay outside the repo.

    python compare.py cams.json <photo dir> <render dir> <out dir> [look]
"""
import json, os, sys
from PIL import Image, ImageDraw

cams_path, photos, renders, out = sys.argv[1:5]
look = sys.argv[5] if len(sys.argv) > 5 else 'colour'
os.makedirs(out, exist_ok=True)
for name, c in json.load(open(cams_path))['cams'].items():
    path = f'{renders}/{name}_{look}.png'
    if not os.path.exists(path):
        continue
    render = Image.open(path).convert('RGB')
    raw = Image.open(f'{photos}/{c["file"]}').convert('RGBA')
    photo = Image.new('RGB', raw.size, 'white')
    photo.paste(raw, (0, 0), raw)
    photo = photo.resize(render.size, Image.LANCZOS)
    side = Image.new('RGB', (render.width * 2, render.height), 'white')
    side.paste(photo, (0, 0))
    side.paste(render, (render.width, 0))
    ImageDraw.Draw(side).line([(render.width, 0), (render.width, render.height)], fill='black', width=4)
    side.save(f'{out}/{name}_{look}_side_by_side.jpg', quality=92)
    Image.blend(photo, render, 0.5).save(f'{out}/{name}_{look}_overlay.jpg', quality=92)
