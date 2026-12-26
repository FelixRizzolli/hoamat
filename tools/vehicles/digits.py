"""Draws the figures for digital instruments: 0-9 , P R N D and a free cell side by side, white on black.

    python tools/vehicles/digits.py [picture, default build/vehicles/T_VehicleDigits.png]

The font is of Windows; only the finished picture goes into the game. Needs Pillow.
"""
import os
import sys

from PIL import Image, ImageDraw, ImageFont

CELL, HEIGHT, SIGNS = 128, 256, '0123456789,PRND '
WIDEST = 112      # pixels, a cell has 128
FIGURE = .8       # height of a figure, part of the picture


def draw(path):
    font = ImageFont.truetype(r'C:\Windows\Fonts\bahnschrift.ttf', 100)
    top, bottom = font.getbbox('0')[1::2]
    font = ImageFont.truetype(r'C:\Windows\Fonts\bahnschrift.ttf', 100 * FIGURE * HEIGHT / (bottom - top))
    left, top, right, bottom = font.getbbox('0')
    picture = Image.new('L', (CELL * len(SIGNS), HEIGHT))
    for i, sign in enumerate(SIGNS):
        a, _, b, _ = font.getbbox(sign)
        one = Image.new('L', (2 * CELL, HEIGHT))
        ImageDraw.Draw(one).text((CELL - (a + b) / 2, HEIGHT / 2 - (top + bottom) / 2), sign, 255, font)
        # a broad sign is squeezed, or it would touch its neighbour
        half = CELL / 2 * max(1, (b - a) / WIDEST)
        picture.paste(one.resize((CELL, HEIGHT), Image.Resampling.LANCZOS, (CELL - half, 0, CELL + half, HEIGHT)), (CELL * i, 0))
    os.makedirs(os.path.dirname(os.path.abspath(path)), exist_ok=True)
    picture.save(path)


if __name__ == '__main__':
    draw(sys.argv[1] if len(sys.argv) > 1 else os.path.dirname(os.path.abspath(__file__)) + '/../../build/vehicles/T_VehicleDigits.png')
