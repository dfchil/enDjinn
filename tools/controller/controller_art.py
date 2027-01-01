#!/usr/bin/env python3
"""Draws enDjinn's picture of the Dreamcast controller.

The shapes come from controller.svg beside this file, by id. Writes assets/texture/pal8/controller256.png, a 256x256 sheet with the
controller and, beside it, the pieces that are drawn over it (each button lit,
the analog stick's hole and its cap), and include/enDjinn/enj_controller_art.h,
which says where each piece is. --size makes another size, with --png and
--header for a project's own copy; the sheet grows to the power of two that
holds it, and the header says how large it became. Needs Pillow. Run it again after a change here
and commit both files; builds only use the results.
"""
import argparse
import os
import sys
from xml.etree import ElementTree

from PIL import Image, ImageDraw

HERE = os.path.dirname(os.path.abspath(__file__))
OVER = 8  # drawn this many times larger, then averaged


def read_svg(path):
    """The parts of controller.svg by id: lists of points, and (x, y) for circles."""
    parts = {}
    for e in ElementTree.parse(path).getroot():
        if "points" in e.attrib:
            parts[e.get("id")] = [tuple(map(float, p.split(","))) for p in e.get("points").split()]
        elif "cx" in e.attrib:
            parts[e.get("id")] = float(e.get("cx")), float(e.get("cy"))
    return parts


def box_of(points):
    xs, ys = zip(*points)
    return min(xs), min(ys), max(xs), max(ys)


SVG = read_svg(os.path.join(HERE, "controller.svg"))
OUTLINE = SVG["outline"]
LEFT, TOP, RIGHT, BOTTOM = box_of(OUTLINE)
MIDDLE = (LEFT + RIGHT) / 2

DARK, LINE = (38, 40, 48), (150, 151, 154)
LIT, WHITE = (255, 110, 10), (255, 255, 255)
BUTTONS = {
    "Y": (*SVG["button-y"], (90, 205, 152)),
    "X": (*SVG["button-x"], (252, 212, 10)),
    "B": (*SVG["button-b"], (48, 132, 210)),
    "A": (*SVG["button-a"], (240, 72, 72)),
}
STICK = SVG["stick"]
_x0, _y0, _x1, _y1 = box_of(SVG["cross"])
CROSS, ARM, HALF = ((_x0 + _x1) / 2, (_y0 + _y1) / 2), (_x1 - _x0) / 2, 9.2  # an arm's length, half its width
_x0, _y0, _x1, _y1 = box_of(SVG["start"])
START = (_x0 + _x1) / 2, _y0 + (_y1 - _y0) * 0.62
LETTERS = {  # strokes in a box from -1 to 1
    "X": [[(-1, -1), (1, 1)], [(1, -1), (-1, 1)]],
    "Y": [[(-1, -1), (0, 0), (1, -1)], [(0, 0), (0, 1)]],
    "A": [[(-1, 1), (0, -1), (1, 1)], [(-0.55, 0.35), (0.55, 0.35)]],
    "B": [
        [(-1, -1), (0.3, -1), (0.75, -0.75), (0.75, -0.25), (0.3, 0), (-1, 0)],
        [(0.3, 0), (0.95, 0.25), (0.95, 0.75), (0.3, 1), (-1, 1), (-1, -1)],
    ],
}


class Canvas:
    """An empty picture of the controller's size, drawn on in its units."""

    def __init__(self, size):
        self.size = size
        self.scale = (size - 4) / (BOTTOM - TOP)  # texels to a unit
        self.image = Image.new("RGBA", (size * OVER,) * 2, DARK + (0,))
        self.draw = ImageDraw.Draw(self.image)

    def at(self, p):
        return ((p[0] - MIDDLE) * self.scale + self.size / 2) * OVER, ((p[1] - TOP) * self.scale + 2) * OVER

    def area(self, points, colour):
        self.draw.polygon([self.at(p) for p in points], fill=colour + (255,))

    def line(self, points, colour, width, closed=False):
        """width is in texels at the standard size, 172; it follows the size but stays visible"""
        width = max(width * self.size / 172, 0.7)
        q = [self.at(p) for p in points]
        if closed:
            q += q[:2]
        self.draw.line(q, fill=colour + (255,), width=round(width * OVER), joint="curve")
        r = width * OVER / 2
        for x, y in (q[0], q[-1]):
            self.draw.ellipse((x - r, y - r, x + r, y + r), fill=colour + (255,))

    def disc(self, centre, radius, colour):
        x, y = self.at(centre)
        r = radius * self.scale * OVER
        self.draw.ellipse((x - r, y - r, x + r, y + r), fill=colour + (255,))

    def box(self, x0, y0, x1, y1, radius, colour):
        self.draw.rounded_rectangle(
            self.at((x0, y0)) + self.at((x1, y1)), radius=radius * self.scale * OVER, fill=colour + (255,)
        )

    def clear(self, points):
        self.draw.polygon([self.at(p) for p in points], fill=DARK + (0,))

    def done(self):
        return self.image.resize((self.size,) * 2, Image.BOX)


def button(c, name, lit):
    x, y, colour = BUTTONS[name]
    radius, half, stroke = (25, 13, 2.3) if lit else (16, 8.5, 1.5)
    c.disc((x, y), radius + 3, WHITE if lit else DARK)
    c.disc((x, y), radius, colour)
    for stroke_points in LETTERS[name]:
        c.line(
            [(x + u * half * 0.72, y + v * half) for u, v in stroke_points],
            DARK if name in "XY" else WHITE,
            stroke,
        )


def start(c, lit):
    k = 1.5 if lit else 1
    points = [(START[0] + (x - START[0]) * k, START[1] + (y - START[1]) * k) for x, y in SVG["start"]]
    c.line(points, WHITE if lit else DARK, 3, True)
    c.area(points, LIT if lit else (196, 196, 196))


def stick_hole(c):
    c.disc(STICK, 38.5, LINE)
    c.disc(STICK, 36, (238, 238, 238))
    c.disc(STICK, 28, (70, 71, 76))


def stick_cap(c, lit):
    c.disc(STICK, 25.5, (110, 111, 114))
    c.disc(STICK, 23.5, LIT if lit else (212, 212, 212))
    c.disc(STICK, 15, (255, 160, 70) if lit else (200, 200, 200))


def arm(c, dx, dy):
    x, y = CROSS
    a = [(x + dx * d + dy * s, y + dy * d + dx * s) for d in (HALF, ARM) for s in (1 - HALF, HALF - 1)]
    c.box(min(p[0] for p in a), min(p[1] for p in a), max(p[0] for p in a), max(p[1] for p in a), 2, LIT)


def trigger(c, right):
    points = [(100, 130), (103, 111), (109, 106), (134, 100), (140, 104), (143, 120)]
    if right:
        points = [(2 * MIDDLE - x, y) for x, y in points]
    c.line(points, DARK, 3, True)
    c.area(points, BUTTONS["A" if right else "X"][2])
    c.clear(OUTLINE)  # it sits behind the shoulder


def body(c):
    c.line(OUTLINE, DARK, 3.2, True)
    c.area(OUTLINE, (221, 221, 221))
    c.disc((MIDDLE, 186.9), 125.2, (245, 245, 245))
    for part in ("disc-top", "disc-left", "disc-right", "disc-bottom-right"):
        c.line(SVG[part], LINE, 1)
    c.line(SVG["disc-bottom-left"], LINE, 1, True)
    for part in ("grip-left", "grip-right"):  # only its inner edge; the rest lies under the outline
        c.line([p for p in SVG[part] if 293 < p[1] < 358 and abs(p[0] - MIDDLE) < 100], LINE, 1)
    c.line(OUTLINE, DARK, 1.6, True)
    c.area(SVG["panel"], (195, 195, 195))
    c.line(SVG["panel"], (90, 91, 95), 1.2)
    c.area(SVG["frame"], (221, 221, 221))
    c.line(SVG["frame"], (140, 140, 140), 1, True)
    c.area(SVG["screen"], (34, 124, 108))
    c.line(SVG["screen"], (20, 70, 64), 1.2, True)
    stick_hole(c)
    stick_cap(c, False)
    for grow, colour in ((1.5, DARK), (-1.5, (187, 187, 187))):
        for w, h in ((ARM, HALF), (HALF, ARM)):
            x, y = CROSS
            c.box(x - w - grow, y - h - grow, x + w + grow, y + h + grow, 3, colour)
    for name in BUTTONS:
        button(c, name, False)
    start(c, False)


PIECES = [  # in the order of the header's enum
    ("BODY", "the whole controller, nothing pressed", body),
    ("A", "A, pressed", lambda c: button(c, "A", True)),
    ("B", "B, pressed", lambda c: button(c, "B", True)),
    ("X", "X, pressed", lambda c: button(c, "X", True)),
    ("Y", "Y, pressed", lambda c: button(c, "Y", True)),
    ("START", "START, pressed", lambda c: start(c, True)),
    ("UP", "the directional pad's arms, pressed", lambda c: arm(c, 0, -1)),
    ("DOWN", "", lambda c: arm(c, 0, 1)),
    ("LEFT", "", lambda c: arm(c, -1, 0)),
    ("RIGHT", "", lambda c: arm(c, 1, 0)),
    ("LTRIGGER", "the triggers, pressed; BODY does not show them", lambda c: trigger(c, False)),
    ("RTRIGGER", "", lambda c: trigger(c, True)),
    ("STICK_HOLE", "the analog stick's hole without its cap", stick_hole),
    ("STICK_CAP", "the cap at rest; move it to show a direction", lambda c: stick_cap(c, False)),
    ("STICK_CAP_LIT", "", lambda c: stick_cap(c, True)),
]


def pack(pictures, sheet):
    """Places the body in the corner and the pieces in rows beside and below it; None when the sheet is too small."""
    size = pictures[0].width
    rects = []
    left, top, high = size + 1, 0, 0
    for i, picture in enumerate(pictures):
        x0, y0, x1, y1 = picture.getchannel("A").getbbox()
        w, h = x1 - x0, y1 - y0
        if i == 0:
            rects.append((x0, y0, 0, 0, w, h))
            continue
        if left + w > sheet or (left > size and top < size < top + h and top + h > sheet):
            top += high + 1
            left, high = size + 1 if top < size else 0, 0
            if left + w > sheet:
                left, top = 0, size + 1
        if left + w > sheet or top + h > sheet:
            return None
        rects.append((x0, y0, left, top, w, h))
        left, high = left + w + 1, max(high, h)
    return rects


def main():
    root = os.path.join(HERE, "..", "..")
    args = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    args.add_argument("--size", type=int, default=172, help="texels across and down for the controller, 40 to 480 (172)")
    args.add_argument("--png", default=os.path.join(root, "assets/texture/pal8/controller256.png"))
    args.add_argument("--header", default=os.path.join(root, "include/enDjinn/enj_controller_art.h"))
    args = args.parse_args()
    if not 40 <= args.size <= 480:
        sys.exit("controller_art.py: --size must be from 40 to 480")
    pictures = []
    for _, _, paint in PIECES:
        canvas = Canvas(args.size)
        paint(canvas)
        pictures.append(canvas.done())
    for side in (64, 128, 256, 512, 1024):
        rects = pack(pictures, side) if side > args.size else None
        if rects:
            break
    sheet = Image.new("RGBA", (side, side), DARK + (0,))
    for picture, (x, y, u, v, w, h) in zip(pictures, rects):
        sheet.paste(picture.crop((x, y, x + w, y + h)), (u, v))
    sheet.save(args.png, optimize=True)
    number = "uint8_t" if side <= 256 else "uint16_t"
    reach = round(8 * canvas.scale)
    with open(args.header, "w") as f:
        f.write(
            "/* Made by tools/controller/controller_art.py; change that, not this. */\n"
            "#ifndef ENJ_CONTROLLER_ART_H\n#define ENJ_CONTROLLER_ART_H\n\n"
            "#include <stdint.h>\n\n"
            "/** Width and height of the controller's picture in texels */\n"
            f"#define ENJ_CONTROLLER_SIZE {args.size}\n"
            "/** Width and height of the texture */\n"
            f"#define ENJ_CONTROLLER_SHEET {side}\n"
            "/** How far the stick's cap can move from rest, in texels */\n"
            f"#define ENJ_CONTROLLER_STICK_REACH {reach}\n\n"
            "/** Pieces of the picture, drawn in this order */\ntypedef enum {\n"
        )
        for name, text, _ in PIECES:
            f.write(f"  ENJ_CONTROLLER_{name},{' /**< ' + text + ' */' if text else ''}\n")
        f.write(
            "  ENJ_CONTROLLER_PIECES\n} enj_controller_piece_e;\n\n"
            "/** Where each piece goes on the picture (x, y) and lies in the texture (u, v) */\n"
            f"static const struct {{\n  {number} x, y, u, v, w, h;\n}} enj_controller_art[ENJ_CONTROLLER_PIECES] = {{\n"
        )
        for (name, _, _), rect in zip(PIECES, rects):
            f.write("  /* %-13s */ {%s},\n" % (name, ", ".join(map(str, rect))))
        f.write("};\n\n#endif /* ENJ_CONTROLLER_ART_H */\n")


if __name__ == "__main__":
    main()
