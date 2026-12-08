"""The Steam Deck's pad art (docs/features/gamepad.md, D54-D56): our own drawings, nothing of Valve's.

Writes into dist/pirates64_assets/pad/, as a PNG master and the 32-bit TGA the game reads (ui/PadGlyphs.cpp):

  deck_<button>.png/.tga      128 x 128 glyphs in the other families' material (dark iron, bevel from the upper left,
                              cream legends, a halo of an eighth of the width, gold for a pressed d-pad arm and the
                              stick-click arrow): a b x y (round, one colour: the Deck's face buttons are not the
                              Xbox's colours), l1 r1 l2 r2, l4 l5 r4 r5 (the back grips; no tag uses them yet),
                              ls rs l3 r3, dpad and its four directions, view, menu
  deck_controller.png/.tga    2048 x 1024: a line drawing of the Deck's front for the Controller Layout page
  deck_controller_anchors.json  where each button is in it (the callouts' ends), by glyph name

    python3 -I tools/assets/make_deck_glyphs.py [--out DIR] [--sheet FILE]

--sheet also writes a contact sheet of the glyphs (on parchment and on sea blue) for looking at them.
Needs Pillow and a bold sans: Liberation Sans Bold, else DejaVu Sans Bold (looked for under /usr/share/fonts).
"""
import argparse
import json
import sys
from pathlib import Path

from PIL import Image, ImageChops, ImageDraw, ImageFilter, ImageFont

ROOT = Path(__file__).resolve().parents[2]
PAD = ROOT / 'dist' / 'pirates64_assets' / 'pad'
FONTS = [
    '/usr/share/fonts/truetype/liberation/LiberationSans-Bold.ttf',
    '/usr/share/fonts/truetype/liberation2/LiberationSans-Bold.ttf',
    '/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf',
]

# Glyphs are drawn at four times their size and scaled down.
SIZE = 128
SS = 4
W = SIZE * SS
# The button's box: the canvas less the halo's eighth on each side.
LO = W // 8
HI = W - W // 8
MID = W // 2

CREAM = (243, 236, 214)
CREAM_LOW = (222, 213, 186)
HALO = (228, 215, 182)
INK = (22, 19, 16)
IRON_TOP = (108, 99, 87)
IRON_BOTTOM = (40, 36, 32)
GOLD_TOP = (226, 184, 84)
GOLD_BOTTOM = (142, 98, 28)


def find_font():
    for path in FONTS:
        if Path(path).exists():
            return path
    sys.exit('no bold sans font found: ' + ', '.join(FONTS))


FONT = None


def font(size):
    return ImageFont.truetype(FONT, size)


def new_mask(size=None):
    return Image.new('L', size or (W, W), 0)


def shifted(mask, dx, dy):
    return ImageChops.offset(mask, dx, dy) if (dx or dy) else mask


def grow(mask, pixels):
    # one pixel at a time: Pillow's 3 x 3 rank filters are quick, its large ones are not
    step = ImageFilter.MaxFilter(3) if pixels > 0 else ImageFilter.MinFilter(3)
    for _ in range(abs(pixels)):
        mask = mask.filter(step)
    return mask


def blur(mask, radius):
    return mask.filter(ImageFilter.GaussianBlur(radius))


def scale_alpha(mask, factor):
    return mask.point(lambda v: int(v * factor))


def gradient(size, top, bottom, y0, y1):
    """A vertical gradient from top at y0 to bottom at y1."""
    width, height = size
    column = Image.new('RGB', (1, height))
    for y in range(height):
        t = min(1.0, max(0.0, (y - y0) / float(max(1, y1 - y0))))
        column.putpixel((0, y), tuple(int(round(a + (b - a) * t)) for a, b in zip(top, bottom)))
    return column.resize(size, Image.NEAREST)


def paint(canvas, mask, colour):
    """Lays colour (an RGB tuple or an RGB image) on the RGBA canvas through the mask."""
    layer = colour if isinstance(colour, Image.Image) else Image.new('RGB', canvas.size, colour)
    layer = layer.convert('RGBA')
    layer.putalpha(mask)
    canvas.alpha_composite(layer)


def raised(canvas, mask, top, bottom, k=1.0):
    """A raised piece of the material over the canvas: lit from the upper left, darker towards its lower edge."""
    box = mask.getbbox()
    if box is None:
        return
    s = canvas.size[0] / float(W) * k
    px = lambda v: max(1, int(round(v * s)))
    paint(canvas, mask, gradient(canvas.size, top, bottom, box[1], box[3]))
    # the sheen: a soft light patch in the upper left
    sheen = new_mask(canvas.size)
    cx = box[0] + (box[2] - box[0]) * 0.36
    cy = box[1] + (box[3] - box[1]) * 0.27
    rx = (box[2] - box[0]) * 0.26
    ry = (box[3] - box[1]) * 0.17
    ImageDraw.Draw(sheen).ellipse((cx - rx, cy - ry, cx + rx, cy + ry), fill=255)
    sheen = ImageChops.multiply(blur(sheen, px(34)), mask)
    paint(canvas, scale_alpha(sheen, 0.30), (255, 244, 222))
    # the bevel: light along the upper edge, dark along the lower one, a dark line all round
    upper = ImageChops.subtract(mask, shifted(mask, 0, px(9)))
    paint(canvas, scale_alpha(ImageChops.multiply(blur(upper, px(3)), mask), 0.42), (255, 240, 214))
    lower = ImageChops.subtract(mask, shifted(mask, 0, -px(14)))
    paint(canvas, scale_alpha(ImageChops.multiply(blur(lower, px(5)), mask), 0.80), (8, 7, 6))
    rim = ImageChops.subtract(mask, grow(mask, -px(3)))
    paint(canvas, scale_alpha(blur(rim, px(1)), 0.55), INK)


def halo(canvas, mask):
    """The cream rim and the soft shadow every glyph of the other families stands on."""
    s = canvas.size[0] / float(W)
    px = lambda v: max(1, int(round(v * s)))
    shadow = blur(shifted(grow(mask, px(4)), px(3), px(12)), px(9))
    paint(canvas, scale_alpha(shadow, 0.55), (10, 8, 6))
    glow = blur(grow(mask, px(9)), px(6))
    paint(canvas, scale_alpha(glow, 0.80), HALO)


def legend(canvas, mask):
    """A cream legend with the letters' dark edge and shadow to the lower right."""
    s = canvas.size[0] / float(W)
    px = lambda v: max(1, int(round(v * s)))
    paint(canvas, scale_alpha(blur(shifted(grow(mask, px(4)), px(4), px(6)), px(3)), 0.85), INK)
    paint(canvas, scale_alpha(blur(grow(mask, px(4)), px(1)), 0.90), (34, 29, 24))
    box = mask.getbbox()
    paint(canvas, mask, gradient(canvas.size, CREAM, CREAM_LOW, box[1], box[3]))


def text_mask(text, size, centre, canvas_size=None, tracking=0):
    """The text's mask, its ink centred on centre."""
    mask = new_mask(canvas_size)
    draw = ImageDraw.Draw(mask)
    face = font(size)
    if tracking == 0:
        box = draw.textbbox((0, 0), text, font=face)
        draw.text((centre[0] - (box[0] + box[2]) / 2.0, centre[1] - (box[1] + box[3]) / 2.0), text, font=face,
                  fill=255)
        return mask
    # letter by letter, tracking apart (negative: closer)
    widths = [draw.textlength(c, font=face) for c in text]
    total = sum(widths) + tracking * (len(text) - 1)
    box = draw.textbbox((0, 0), text, font=face)
    x = centre[0] - total / 2.0
    y = centre[1] - (box[1] + box[3]) / 2.0
    for c, width in zip(text, widths):
        draw.text((x, y), c, font=face, fill=255)
        x += width + tracking
    return mask


def finish(canvas):
    return canvas.resize((SIZE, SIZE), Image.LANCZOS)


def glyph(body, legends=None, gold=None, gold_legend=None, extra=None):
    """A glyph from its masks: the iron body, a gold piece over it, and the cream legends."""
    canvas = Image.new('RGBA', (W, W), (0, 0, 0, 0))
    whole = body if gold is None else ImageChops.lighter(body, gold)
    halo(canvas, whole)
    raised(canvas, body, IRON_TOP, IRON_BOTTOM)
    if extra is not None:
        extra(canvas)
    if gold is not None:
        raised(canvas, gold, GOLD_TOP, GOLD_BOTTOM)
    if legends is not None:
        legend(canvas, legends)
    if gold_legend is not None:
        legend(canvas, gold_legend)
    return finish(canvas)


def circle_mask(centre, radius):
    mask = new_mask()
    ImageDraw.Draw(mask).ellipse((centre[0] - radius, centre[1] - radius, centre[0] + radius, centre[1] + radius),
                                 fill=255)
    return mask


def face_button(letter):
    radius = (HI - LO) // 2
    return glyph(circle_mask((MID, MID), radius), text_mask(letter, 262, (MID, MID + 2)))


def view_button():
    """Two overlapping rectangles: the back one's outline broken where the front one covers it."""
    legends = new_mask()
    draw = ImageDraw.Draw(legends)
    line = 24
    draw.rectangle((140, 162, 300, 288), outline=255, width=line)
    # the front rectangle and a gap around it
    draw.rectangle((208 - 16, 226 - 16, 372 + 16, 356 + 16), fill=0)
    draw.rectangle((208, 226, 372, 356), outline=255, width=line)
    return glyph(circle_mask((MID, MID), (HI - LO) // 2), legends)


def menu_button():
    legends = new_mask()
    draw = ImageDraw.Draw(legends)
    for y in (186, 256, 326):
        draw.rounded_rectangle((150, y - 14, 362, y + 14), radius=6, fill=255)
    return glyph(circle_mask((MID, MID), (HI - LO) // 2), legends)


def mirrored(mask):
    return mask.transpose(Image.FLIP_LEFT_RIGHT)


def bumper_mask():
    """The left bumper from the front: a low bar, its outer (left) end rounded off, its top sloping to it."""
    big = new_mask((W * 2, W * 2))
    draw = ImageDraw.Draw(big)
    points = [(LO + 70, 128), (HI - 40, 140), (HI, 180), (HI, 346), (HI - 36, 384), (LO + 60, 384), (LO, 316),
              (LO, 212)]
    draw.polygon([(x * 2, y * 2) for x, y in points], fill=255)
    # rounds the polygon's corners
    big = blur(big, 44).point(lambda v: 255 if v >= 128 else 0)
    return blur(big, 2).resize((W, W), Image.LANCZOS)


def trigger_mask():
    """The left trigger from the front: taller, its top curving over to the outer (left) side."""
    big = new_mask((W * 2, W * 2))
    draw = ImageDraw.Draw(big)
    points = [(LO + 150, LO), (HI - 50, LO + 10), (HI - 20, LO + 60), (HI - 20, HI - 40), (HI - 60, HI),
              (LO + 70, HI), (LO + 20, HI - 50), (LO + 20, LO + 150), (LO + 60, LO + 50)]
    draw.polygon([(x * 2, y * 2) for x, y in points], fill=255)
    big = blur(big, 50).point(lambda v: 255 if v >= 128 else 0)
    return blur(big, 2).resize((W, W), Image.LANCZOS)


def grip_mask():
    """A back grip button: an upright lozenge."""
    mask = new_mask()
    ImageDraw.Draw(mask).rounded_rectangle((LO + 44, LO, HI - 44, HI), radius=92, fill=255)
    return mask


def shoulder(mask, text, right, size, centre):
    if right:
        mask = mirrored(mask)
        centre = (W - centre[0], centre[1])
    return glyph(mask, text_mask(text, size, centre, tracking=-4))


def stick(letter, click):
    """A thumbstick from above: the well's ring and the cap in it; pressed, smaller under a gold arrow."""
    centre = (MID, MID + 36) if click else (MID, MID)
    radius = 156 if click else (HI - LO) // 2
    ring = circle_mask(centre, radius)
    cap = circle_mask(centre, int(radius * 0.72))

    def draw_cap(canvas):
        # the well between the ring and the cap, then the cap standing in it
        well = ImageChops.subtract(circle_mask(centre, int(radius * 0.80)), cap)
        paint(canvas, scale_alpha(blur(well, 3), 0.85), (14, 12, 10))
        raised(canvas, cap, (126, 116, 102), (52, 47, 41))

    gold = None
    if click:
        gold = new_mask()
        ImageDraw.Draw(gold).polygon([(MID - 80, LO - 14), (MID + 80, LO - 14), (MID, LO + 70)], fill=255)
        gold = blur(blur(gold, 8).point(lambda v: 255 if v >= 128 else 0), 1)
    legends = text_mask(letter, int(radius * (1.08 if click else 0.96)), (centre[0], centre[1] + 2))
    return glyph(ring, legends, gold=gold, extra=draw_cap)


DPAD_ARM = 138
DPAD_DIRECTIONS = {'up': (0, -1), 'down': (0, 1), 'left': (-1, 0), 'right': (1, 0)}


def dpad(direction=None):
    half = DPAD_ARM // 2
    body = new_mask()
    draw = ImageDraw.Draw(body)
    draw.rounded_rectangle((MID - half, LO, MID + half, HI), radius=26, fill=255)
    draw.rounded_rectangle((LO, MID - half, HI, MID + half), radius=26, fill=255)
    gold = None
    arrow = None
    if direction is not None:
        dx, dy = DPAD_DIRECTIONS[direction]
        reach = (HI - LO) // 2
        # the arm from the hub's edge to its tip
        x0, x1 = sorted((MID + dx * (half + 6), MID + dx * reach))
        y0, y1 = sorted((MID + dy * (half + 6), MID + dy * reach))
        if dx == 0:
            x0, x1 = MID - half, MID + half
        else:
            y0, y1 = MID - half, MID + half
        gold = new_mask()
        ImageDraw.Draw(gold).rounded_rectangle((x0, y0, x1, y1), radius=24, fill=255)
        cx = (x0 + x1) / 2.0
        cy = (y0 + y1) / 2.0
        r = 36
        arrow = new_mask()
        # a triangle pointing along the arm
        tip = (cx + dx * r, cy + dy * r)
        base0 = (cx - dx * r * 0.8 - dy * r, cy - dy * r * 0.8 - dx * r)
        base1 = (cx - dx * r * 0.8 + dy * r, cy - dy * r * 0.8 + dx * r)
        ImageDraw.Draw(arrow).polygon([tip, base0, base1], fill=255)

    def hub(canvas):
        # the dish in the middle of the cross
        dish = circle_mask((MID, MID), 34)
        paint(canvas, scale_alpha(blur(dish, 8), 0.22), (10, 8, 6))

    return glyph(body, gold=gold, gold_legend=arrow, extra=hub)


def make_glyphs():
    glyphs = {}
    for letter in 'abxy':
        glyphs[letter] = face_button(letter.upper())
    glyphs['view'] = view_button()
    glyphs['menu'] = menu_button()
    bumper = bumper_mask()
    trigger = trigger_mask()
    grip = grip_mask()
    glyphs['l1'] = shoulder(bumper, 'L1', False, 200, (MID + 6, 260))
    glyphs['r1'] = shoulder(bumper, 'R1', True, 200, (MID + 6, 260))
    glyphs['l2'] = shoulder(trigger, 'L2', False, 204, (MID + 14, MID + 22))
    glyphs['r2'] = shoulder(trigger, 'R2', True, 204, (MID + 14, MID + 22))
    for name in ('l4', 'l5', 'r4', 'r5'):
        glyphs[name] = glyph(grip, text_mask(name.upper(), 168, (MID, MID), tracking=-6))
    glyphs['ls'] = stick('L', False)
    glyphs['rs'] = stick('R', False)
    glyphs['l3'] = stick('L', True)
    glyphs['r3'] = stick('R', True)
    glyphs['dpad'] = dpad()
    for direction in DPAD_DIRECTIONS:
        glyphs['dpad_' + direction] = dpad(direction)
    return glyphs


# --- the controller ------------------------------------------------------------------------------------------------

PICTURE = (2048, 1024)
PSS = 2  # the picture is drawn at twice its size
# The Deck's body, drawn 1448 px wide (the page's label columns start under the picture's outer sevenths:
# ui/ControlsPage.cpp). A diagram, not to scale: the screen is drawn narrower than it is and the controls larger, so
# the callouts' lines have room between them.
BODY_X0 = 300
BODY_X1 = 1748
BODY_Y0 = 150
BODY_Y1 = 718
LINE = (232, 224, 200)
LINE_DIM = (150, 142, 124)


class Picture:
    def __init__(self):
        self.size = (PICTURE[0] * PSS, PICTURE[1] * PSS)
        self.canvas = Image.new('RGBA', self.size, (0, 0, 0, 0))
        self.anchors = {}

    def p(self, v):
        return int(round(v * PSS))

    def box(self, x0, y0, x1, y1):
        return (self.p(x0), self.p(y0), self.p(x1), self.p(y1))

    def mask(self):
        return new_mask(self.size)

    def rounded(self, x0, y0, x1, y1, radius):
        mask = self.mask()
        ImageDraw.Draw(mask).rounded_rectangle(self.box(x0, y0, x1, y1), radius=self.p(radius), fill=255)
        return mask

    def disc(self, x, y, radius):
        mask = self.mask()
        ImageDraw.Draw(mask).ellipse(self.box(x - radius, y - radius, x + radius, y + radius), fill=255)
        return mask

    def outline(self, mask, width, colour=LINE, alpha=1.0):
        """The mask's edge as a line inside it."""
        box = mask.getbbox()
        # with room around it: the filter does not wear a shape away from the image's edge
        box = (box[0] - 2, box[1] - 2, box[2] + 2, box[3] + 2)
        part = mask.crop(box)
        edge = self.mask()
        edge.paste(ImageChops.subtract(part, grow(part, -self.p(width))), box)
        paint(self.canvas, scale_alpha(edge, alpha), colour)

    def fill(self, mask, colour, alpha=1.0):
        paint(self.canvas, scale_alpha(mask, alpha) if alpha != 1.0 else mask, colour)

    def text(self, text, size, x, y, colour=LINE, alpha=1.0):
        mask = text_mask(text, self.p(size), (self.p(x), self.p(y)), self.size)
        self.fill(mask, colour, alpha)

    def dashed(self, x0, y0, x1, y1, radius, width, colour, dash=18):
        """A dashed outline: what is on the back."""
        box = self.box(x0 - 2, y0 - 2, x1 + 2, y1 + 2)
        part = self.rounded(x0, y0, x1, y1, radius).crop(box)
        edge = ImageChops.subtract(part, grow(part, -self.p(width)))
        # diagonal stripes cut the upright and the level sides alike
        stripes = new_mask(part.size)
        draw = ImageDraw.Draw(stripes)
        step = self.p(dash)
        reach = part.size[0] + part.size[1]
        for d in range(0, reach * 2, step * 2):
            draw.line((d, 0, d - reach, reach), fill=255, width=step)
        dashes = self.mask()
        dashes.paste(ImageChops.multiply(edge, stripes), box)
        paint(self.canvas, dashes, colour)


def make_controller():
    pic = Picture()
    centre_x = PICTURE[0] / 2.0

    def both(x):
        """x on the left half and its mirror on the right."""
        return (x, PICTURE[0] - x)

    # the triggers and bumpers, behind the body's top corners
    for side, x in enumerate(both(BODY_X0 + 150)):
        sign = 1 if side == 0 else -1
        trigger = pic.rounded(x - 92, BODY_Y0 - 44, x + 92, BODY_Y0 + 60, 34)
        pic.fill(trigger, (30, 28, 26))
        pic.outline(trigger, 6, LINE_DIM)
        bumper = pic.rounded(x - 128 + sign * 22, BODY_Y0 - 20, x + 128 + sign * 22, BODY_Y0 + 60, 26)
        pic.fill(bumper, (44, 41, 38))
        pic.outline(bumper, 6)
        pic.anchors['l2' if side == 0 else 'r2'] = [int(x - sign * 30), BODY_Y0 - 40]
        pic.anchors['l1' if side == 0 else 'r1'] = [int(x + sign * 60), BODY_Y0 - 14]

    # the body: the slab the screen is in, and a grip either side reaching lower
    body = pic.rounded(BODY_X0 + 120, BODY_Y0, BODY_X1 - 120, BODY_Y1 - 46, 60)
    for x0, x1 in ((BODY_X0, BODY_X0 + 372), (BODY_X1 - 372, BODY_X1)):
        body = ImageChops.lighter(body, pic.rounded(x0, BODY_Y0, x1, BODY_Y1, 124))
    # the inner corners between grip and slab, eased
    body = blur(body, pic.p(14)).point(lambda v: 255 if v >= 128 else 0)
    body = blur(body, 1)
    shadow = blur(shifted(body, pic.p(6), pic.p(22)), pic.p(18))
    paint(pic.canvas, scale_alpha(shadow, 0.55), (10, 8, 6))
    raised(pic.canvas, body, (66, 62, 58), (34, 32, 30), k=0.9)
    pic.outline(body, 6, LINE, 0.9)

    # the glass and the screen in it
    glass = pic.rounded(centre_x - 326, BODY_Y0 + 22, centre_x + 326, BODY_Y1 - 68, 22)
    pic.fill(glass, (14, 13, 13))
    pic.outline(glass, 5, LINE_DIM)
    screen = pic.rounded(centre_x - 300, BODY_Y0 + 46, centre_x + 300, BODY_Y1 - 92, 8)
    paint(pic.canvas, screen, gradient(pic.size, (38, 46, 56), (22, 26, 32), pic.p(BODY_Y0), pic.p(BODY_Y1)))
    pic.outline(screen, 3, LINE_DIM, 0.8)

    # the d-pad
    dpad_x = BODY_X0 + 122
    dpad_y = BODY_Y0 + 180
    arm = 76
    half = 27
    cross = ImageChops.lighter(pic.rounded(dpad_x - half, dpad_y - arm, dpad_x + half, dpad_y + arm, 8),
                               pic.rounded(dpad_x - arm, dpad_y - half, dpad_x + arm, dpad_y + half, 8))
    pic.fill(cross, (24, 22, 21))
    pic.outline(cross, 6)
    pic.anchors['dpad'] = [dpad_x, dpad_y]
    reach = arm - 24
    pic.anchors['dpad_up'] = [dpad_x, dpad_y - reach]
    pic.anchors['dpad_down'] = [dpad_x, dpad_y + reach]
    pic.anchors['dpad_left'] = [dpad_x - reach, dpad_y]
    pic.anchors['dpad_right'] = [dpad_x + reach, dpad_y]

    # the face buttons, mirrored from the d-pad
    face_x = PICTURE[0] - dpad_x
    face_y = dpad_y
    spread = 62
    for name, dx, dy in (('a', 0, 1), ('b', 1, 0), ('x', -1, 0), ('y', 0, -1)):
        x = face_x + dx * spread
        y = face_y + dy * spread
        button = pic.disc(x, y, 35)
        pic.fill(button, (24, 22, 21))
        pic.outline(button, 5)
        pic.text(name.upper(), 44, x, y + 1)
        pic.anchors[name] = [x, y]

    # the sticks, inboard of them and a little higher
    stick_xs = both(BODY_X0 + 306)
    stick_y = BODY_Y0 + 150
    for name, x in zip(('l', 'r'), stick_xs):
        well = pic.disc(x, stick_y, 68)
        pic.fill(well, (20, 19, 18))
        pic.outline(well, 6)
        cap = pic.disc(x, stick_y, 47)
        pic.fill(cap, (52, 49, 46))
        pic.outline(cap, 5)
        pic.outline(pic.disc(x, stick_y, 28), 3, LINE_DIM)
        pic.anchors[name + 's'] = [x, stick_y]
        pic.anchors[name + '3'] = [x, stick_y]

    # View and Menu, above and between
    small_xs = both(BODY_X0 + 214)
    small_y = BODY_Y0 + 52
    for name, x in zip(('view', 'menu'), small_xs):
        button = pic.rounded(x - 30, small_y - 19, x + 30, small_y + 19, 19)
        pic.fill(button, (24, 22, 21))
        pic.outline(button, 5)
        icon = pic.mask()
        draw = ImageDraw.Draw(icon)
        if name == 'view':
            draw.rectangle(pic.box(x - 15, small_y - 10, x + 5, small_y + 4), outline=255, width=pic.p(3))
            draw.rectangle(pic.box(x - 7, small_y - 5, x + 15, small_y + 10), fill=0)
            draw.rectangle(pic.box(x - 5, small_y - 3, x + 15, small_y + 10), outline=255, width=pic.p(3))
        else:
            for dy in (-8, 0, 8):
                draw.rectangle(pic.box(x - 14, small_y + dy - 1.5, x + 14, small_y + dy + 1.5), fill=255)
        pic.fill(icon, LINE)
        pic.anchors[name] = [x, small_y]

    # the trackpads under the sticks
    for name, x in zip(('ltrackpad', 'rtrackpad'), both(BODY_X0 + 300)):
        pad = pic.rounded(x - 74, BODY_Y0 + 246, x + 74, BODY_Y0 + 394, 18)
        pic.fill(pad, (44, 42, 39))
        pic.outline(pad, 5)
        pic.anchors[name] = [x, BODY_Y0 + 320]

    # Steam and the quick access button, beside the glass's lower corners
    low_xs = both(BODY_X0 + 330)
    low_y = BODY_Y0 + 446
    for name, x in zip(('steam', 'qam'), low_xs):
        button = pic.rounded(x - 34, low_y - 17, x + 34, low_y + 17, 9)
        pic.fill(button, (24, 22, 21))
        pic.outline(button, 4)
        if name == 'steam':
            pic.text('STEAM', 17, x, low_y)
        else:
            for dx in (-14, 0, 14):
                pic.fill(pic.disc(x + dx, low_y, 4), LINE)
        pic.anchors[name] = [x, low_y]

    # the back grips' buttons, dashed: they are behind
    for side, x in enumerate(both(BODY_X0 + 86)):
        prefix = 'l' if side == 0 else 'r'
        for row, y in enumerate((BODY_Y0 + 330, BODY_Y0 + 446)):
            pic.dashed(x - 34, y - 50, x + 34, y + 50, 22, 4, LINE_DIM, dash=8)
            name = '%s%d' % (prefix, 4 + row)
            pic.text(name.upper(), 26, x, y, LINE_DIM)
            pic.anchors[name] = [x, y]

    picture = pic.canvas.resize(PICTURE, Image.LANCZOS)
    return picture, pic.anchors


def save(image, out, name):
    out.mkdir(parents=True, exist_ok=True)
    image.save(out / (name + '.png'))
    image.save(out / (name + '.tga'), compression=None)


def contact_sheet(glyphs, path):
    names = list(glyphs)
    columns = 12
    rows = (len(names) + columns - 1) // columns
    sheet = Image.new('RGBA', (columns * SIZE, rows * SIZE * 2), (0, 0, 0, 255))
    for band, colour in enumerate(((226, 214, 184, 255), (52, 84, 112, 255))):
        sheet.paste(colour, (0, band * rows * SIZE, columns * SIZE, (band + 1) * rows * SIZE))
        for i, name in enumerate(names):
            sheet.alpha_composite(glyphs[name], ((i % columns) * SIZE, (band * rows + i // columns) * SIZE))
    sheet.save(path)


def main():
    global FONT
    ap = argparse.ArgumentParser()
    ap.add_argument('--out', type=Path, default=PAD)
    ap.add_argument('--sheet', type=Path)
    args = ap.parse_args()
    FONT = find_font()
    glyphs = make_glyphs()
    for name, image in glyphs.items():
        save(image, args.out, 'deck_' + name)
    picture, anchors = make_controller()
    save(picture, args.out, 'deck_controller')
    (args.out / 'deck_controller_anchors.json').write_text(json.dumps(anchors, indent=1) + '\n')
    if args.sheet:
        contact_sheet(glyphs, args.sheet)
    print('wrote %d glyphs, the controller and its anchors to %s' % (len(glyphs), args.out))
    return 0


if __name__ == '__main__':
    sys.exit(main())
