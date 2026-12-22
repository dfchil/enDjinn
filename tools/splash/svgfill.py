"""Reads the filled shapes of an SVG: paths and rects, their groups'
transforms, fill colour, fill opacity and fill rule. Curves are flattened
into polylines. Strokes are ignored.

Only what enDjinn's mascot uses is supported: translate, scale and matrix
transforms; M, L, H, V, C, S, Q, T and Z path commands, absolute and
relative; style attributes and fill presentation attributes."""

import math
import re
import xml.etree.ElementTree as ET

SVG = "{http://www.w3.org/2000/svg}"
INKSCAPE_LABEL = "{http://www.inkscape.org/namespaces/inkscape}label"

IDENTITY = (1.0, 0.0, 0.0, 1.0, 0.0, 0.0)


def mat_mul(m, n):
    """m after n: (m * n)(p) = m(n(p)). Matrices as SVG's (a, b, c, d, e, f)."""
    a, b, c, d, e, f = m
    A, B, C, D, E, F = n
    return (a * A + c * B, b * A + d * B, a * C + c * D, b * C + d * D,
            a * E + c * F + e, b * E + d * F + f)


def apply(m, x, y):
    a, b, c, d, e, f = m
    return (a * x + c * y + e, b * x + d * y + f)


def parse_transform(text):
    m = IDENTITY
    for name, args in re.findall(r"(\w+)\s*\(([^)]*)\)", text or ""):
        v = [float(t) for t in re.findall(r"[-+]?(?:\d+\.?\d*|\.\d+)(?:[eE][-+]?\d+)?", args)]
        if name == "translate":
            t = (1.0, 0.0, 0.0, 1.0, v[0], v[1] if len(v) > 1 else 0.0)
        elif name == "scale":
            t = (v[0], 0.0, 0.0, v[1] if len(v) > 1 else v[0], 0.0, 0.0)
        elif name == "matrix":
            t = tuple(v)
        else:
            raise ValueError(f"unsupported transform {name}")
        m = mat_mul(m, t)
    return m


def style_of(element, inherited):
    style = dict(inherited)
    for key in ("fill", "fill-opacity", "fill-rule"):
        if element.get(key) is not None:
            style[key] = element.get(key)
    for item in (element.get("style") or "").split(";"):
        if ":" in item:
            key, value = item.split(":", 1)
            style[key.strip()] = value.strip()
    return style


TOKEN = re.compile(r"[MmLlHhVvCcSsQqTtZzAa]|[-+]?(?:\d+\.?\d*|\.\d+)(?:[eE][-+]?\d+)?")


def flatten_cubic(p0, p1, p2, p3, tolerance, out):
    """Appends points along the cubic after p0, up to and including p3, close
    enough that no chord strays more than tolerance from the curve."""
    # The control points' distance from the chord bounds the curve's.
    dd = max(math.hypot(p1[0] - (2 * p0[0] + p3[0]) / 3, p1[1] - (2 * p0[1] + p3[1]) / 3),
             math.hypot(p2[0] - (p0[0] + 2 * p3[0]) / 3, p2[1] - (p0[1] + 2 * p3[1]) / 3))
    n = max(1, math.ceil(math.sqrt(dd / tolerance * 0.75)))
    for i in range(1, n + 1):
        t = i / n
        u = 1 - t
        out.append((u * u * u * p0[0] + 3 * u * u * t * p1[0] + 3 * u * t * t * p2[0] + t * t * t * p3[0],
                    u * u * u * p0[1] + 3 * u * u * t * p1[1] + 3 * u * t * t * p2[1] + t * t * t * p3[1]))


def path_contours(d, tolerance):
    """The path's subpaths as closed polylines, in the path's own units."""
    tokens = TOKEN.findall(d)
    i = 0
    contours = []
    current = []
    x = y = 0.0
    start = (0.0, 0.0)
    last_ctrl = None
    cmd = None

    def num():
        nonlocal i
        v = float(tokens[i])
        i += 1
        return v

    def finish():
        nonlocal current
        if len(current) >= 3:
            contours.append(current)
        current = []

    while i < len(tokens):
        if tokens[i].isalpha():
            cmd = tokens[i]
            i += 1
            if cmd in "Zz":
                finish()
                x, y = start
                last_ctrl = None
                continue
        rel = cmd.islower()
        c = cmd.upper()
        ox, oy = (x, y) if rel else (0.0, 0.0)
        if c == "M":
            finish()
            x, y = ox + num(), oy + num()
            start = (x, y)
            current = [(x, y)]
            cmd = "l" if rel else "L"  # further pairs are lines
            last_ctrl = None
        elif c == "L":
            x, y = ox + num(), oy + num()
            current.append((x, y))
            last_ctrl = None
        elif c == "H":
            x = ox + num()
            current.append((x, y))
            last_ctrl = None
        elif c == "V":
            y = oy + num()
            current.append((x, y))
            last_ctrl = None
        elif c in "CS":
            if c == "C":
                c1 = (ox + num(), oy + num())
            else:
                c1 = (2 * x - last_ctrl[0], 2 * y - last_ctrl[1]) if last_ctrl else (x, y)
            c2 = (ox + num(), oy + num())
            end = (ox + num(), oy + num())
            flatten_cubic((x, y), c1, c2, end, tolerance, current)
            last_ctrl = c2
            x, y = end
        elif c in "QT":
            if c == "Q":
                q = (ox + num(), oy + num())
            else:
                q = (2 * x - last_ctrl[0], 2 * y - last_ctrl[1]) if last_ctrl else (x, y)
            end = (ox + num(), oy + num())
            c1 = (x + 2 / 3 * (q[0] - x), y + 2 / 3 * (q[1] - y))
            c2 = (end[0] + 2 / 3 * (q[0] - end[0]), end[1] + 2 / 3 * (q[1] - end[1]))
            flatten_cubic((x, y), c1, c2, end, tolerance, current)
            last_ctrl = q
            x, y = end
        else:
            raise ValueError(f"unsupported path command {cmd}")
    finish()
    return contours


def parse_colour(text):
    text = text.strip()
    if not text.startswith("#"):
        raise ValueError(f"unsupported colour {text}")
    if len(text) == 4:
        text = "#" + "".join(ch * 2 for ch in text[1:])
    return int(text[1:7], 16)


class Shape:
    """One filled element: contours in document units, colour 0xRRGGBB,
    opacity 0..1, fill rule, and the labels of it and its groups."""

    def __init__(self, contours, rgb, opacity, rule, labels, ident):
        self.contours = contours
        self.rgb = rgb
        self.opacity = opacity
        self.rule = rule
        self.labels = labels
        self.id = ident


def read(path, tolerance):
    """The SVG's filled shapes in paint order. tolerance is in document units,
    the viewBox's, and applies after the groups' transforms."""
    root = ET.parse(path).getroot()
    shapes = []

    def walk(element, m, style, labels):
        for child in element:
            tag = child.tag.replace(SVG, "")
            if tag not in ("g", "path", "rect"):
                continue
            cm = mat_mul(m, parse_transform(child.get("transform")))
            cs = style_of(child, style)
            label = child.get(INKSCAPE_LABEL)
            cl = labels + ([label] if label else [])
            if tag == "g":
                walk(child, cm, cs, cl)
                continue
            fill = cs.get("fill", "#000000")
            if fill == "none":
                continue
            # The transform's scale, to flatten in document units.
            scale = math.sqrt(abs(cm[0] * cm[3] - cm[1] * cm[2])) or 1.0
            if tag == "rect":
                x, y = float(child.get("x", 0)), float(child.get("y", 0))
                w, h = float(child.get("width")), float(child.get("height"))
                local = [[(x, y), (x + w, y), (x + w, y + h), (x, y + h)]]
            else:
                local = path_contours(child.get("d"), tolerance / scale)
            contours = [[apply(cm, px, py) for px, py in c] for c in local]
            shapes.append(Shape(contours, parse_colour(fill), float(cs.get("fill-opacity", 1)),
                                cs.get("fill-rule", "nonzero"), cl, child.get("id")))

    walk(root, IDENTITY, {}, [])
    view = [float(v) for v in root.get("viewBox").replace(",", " ").split()]
    return shapes, view
