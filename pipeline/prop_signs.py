"""Sign faces as textures. Alfabeto is not available, so a bold sans serif font stands in."""
from PIL import Image, ImageDraw, ImageFont

FONT = 'C:/Windows/Fonts/arialbd.ttf'
BLUE, WHITE, BLACK, RED = (20, 60, 140), (245, 245, 240), (18, 18, 20), (190, 20, 28)
SCALE = 2       # drawn larger, then reduced: smooth edges


def font(size):
    return ImageFont.truetype(FONT, size * SCALE)


def canvas(width, height, colour):
    im = Image.new('RGB', (width * SCALE, height * SCALE), colour)
    return im, ImageDraw.Draw(im)


def finish(im):
    return im.resize((im.width // SCALE, im.height // SCALE), Image.LANCZOS)


def text(draw, at, value, size, colour, width, anchor='mm'):
    """Text that shrinks until it fits the width."""
    while draw.textlength(value, font=font(size)) > width * SCALE and size > 10:
        size -= 2
    draw.text((at[0] * SCALE, at[1] * SCALE), value, fill=colour, font=font(size), anchor=anchor)


def border(draw, w, h, inset, line, radius, colour):
    draw.rounded_rectangle([inset * SCALE, inset * SCALE, (w - inset) * SCALE, (h - inset) * SCALE],
                           radius * SCALE, outline=colour, width=line * SCALE)


def village(de, it):
    w, h = 1024, 420
    im, d = canvas(w, h, WHITE)
    border(d, w, h, 14, 14, 36, BLACK)
    text(d, (w / 2, 135), de.upper(), 190, BLACK, w - 100)
    text(d, (w / 2, 305), it.upper(), 150, BLACK, w - 100)
    return finish(im)


def speed(value):
    w = 512
    im, d = canvas(w, w, WHITE)
    d.ellipse([0, 0, w * SCALE - 1, w * SCALE - 1], fill=WHITE)
    d.ellipse([10 * SCALE, 10 * SCALE, (w - 10) * SCALE, (w - 10) * SCALE], outline=RED, width=56 * SCALE)
    text(d, (w / 2, w / 2 + 6), value, 230, BLACK, 340)
    return finish(im)


def arrow(draw, centre, turn, size, colour):
    """A road sign arrow: turn is 'left', 'straight' or 'right'."""
    shape = [(0, -.5), (.42, -.05), (.14, -.05), (.14, .5), (-.14, .5), (-.14, -.05), (-.42, -.05)]
    for i, (x, y) in enumerate(shape):
        shape[i] = {'straight': (x, y), 'left': (y, -x), 'right': (-y, x)}[turn]
    draw.polygon([((centre[0] + x * size) * SCALE, (centre[1] + y * size) * SCALE) for x, y in shape], fill=colour)


def direction(name, turn, local):
    """One plate: white for places in the village, blue for places further away."""
    w, h = 1280, 256
    back, ink = (WHITE, BLACK) if local else (BLUE, WHITE)
    im, d = canvas(w, h, back)
    border(d, w, h, 10, 8, 22, ink)
    de, _, it = name.partition(' / ')
    left = 260 if turn == 'left' else 60
    room = w - 320
    if it:
        text(d, (left, 82), de, 104, ink, room, 'lm')
        text(d, (left, 182), it, 92, ink, room, 'lm')
    else:
        text(d, (left, h / 2), de, 124, ink, room, 'lm')
    arrow(d, (135 if turn == 'left' else w - 135, h / 2), turn, 170, ink)
    return finish(im)


def chevron(turn, background, ink):
    w = 512
    im, d = canvas(w, w, tuple(background))
    pts = [(120, 60), (300, 60), (440, 256), (300, 452), (120, 452), (260, 256)]
    if turn == 'left':
        pts = [(w - x, y) for x, y in pts]
    d.polygon([(x * SCALE, y * SCALE) for x, y in pts], fill=tuple(ink))
    border(d, w, w, 8, 8, 24, tuple(ink))
    return finish(im)
