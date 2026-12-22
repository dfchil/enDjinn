#!/usr/bin/env python3
"""Turns enDjinn's mascot, docs/img/enDjinn.svg, into the splash's geometry:

  svg2splash.py enDjinn.svg out.h [--tolerance UNITS]

Each filled shape becomes a piece: its points, triangle strips over its fill
and its outlines as rings for the one-pixel feather. A piece also has a role
the splash animates it by (body, eyelid, pupil, mouth, letter, particle) and
an item, which letter or which particle. Two eyelids are added: the outline's
eye holes filled with the face's colour, which the splash squashes up to open
the eyes.

The output is C for code/enj_splash_frame.c. Coordinates stay in the SVG's
units. Colours of opaque pieces are moved to the nearest colour RGB565 holds
exactly, so that they stay flat in 16-bit modes."""

import argparse
import math
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import earcut  # noqa: E402
import svgfill  # noqa: E402

# The centre of the tail's spiral, which the body comes out of, in SVG units.
SPIRAL = (4550.0, 9450.0)

ROLE_BODY, ROLE_LID, ROLE_PUPIL, ROLE_MOUTH, ROLE_LETTER, ROLE_PARTICLE = range(6)
ROLE_NAMES = ["BODY", "LID", "PUPIL", "MOUTH", "LETTER", "PARTICLE"]


def signed_area(c):
    return 0.5 * sum(c[i][0] * c[(i + 1) % len(c)][1] - c[(i + 1) % len(c)][0] * c[i][1]
                     for i in range(len(c)))


def bbox(points):
    xs = [p[0] for p in points]
    ys = [p[1] for p in points]
    return (min(xs), min(ys), max(xs), max(ys))


def clean(contour, eps=0.05):
    """Drops points that repeat the one before, and a last one that closes the
    ring onto the first."""
    out = []
    for p in contour:
        if not out or math.hypot(p[0] - out[-1][0], p[1] - out[-1][1]) > eps:
            out.append(p)
    while len(out) > 2 and math.hypot(out[0][0] - out[-1][0], out[0][1] - out[-1][1]) <= eps:
        out.pop()
    return out


def winding(contours, x, y):
    """The nonzero winding number of the point."""
    w = 0
    for c in contours:
        n = len(c)
        for i in range(n):
            (x0, y0), (x1, y1) = c[i], c[(i + 1) % n]
            if y0 <= y < y1 and (x1 - x0) * (y - y0) - (x - x0) * (y1 - y0) > 0:
                w += 1
            elif y1 <= y < y0 and (x1 - x0) * (y - y0) - (x - x0) * (y1 - y0) < 0:
                w -= 1
    return w


def filled(shape_contours, rule, x, y):
    w = winding(shape_contours, x, y)
    return (w & 1) == 1 if rule == "evenodd" else w != 0


def inside(contour, x, y):
    return winding([contour], x, y) != 0


def feather_side(contours, rule, c):
    """Which side of ring c is empty: +1 for the side of the normal (dy, -dx)
    of its travel, -1 for the other, 0 when both sides are the same and it
    needs no feather. Asked at the middle of its longest edge."""
    n = len(c)
    i = max(range(n), key=lambda k: math.hypot(c[(k + 1) % n][0] - c[k][0], c[(k + 1) % n][1] - c[k][1]))
    (x0, y0), (x1, y1) = c[i], c[(i + 1) % n]
    length = math.hypot(x1 - x0, y1 - y0)
    nx, ny = (y1 - y0) / length, -(x1 - x0) / length
    mx, my = (x0 + x1) / 2, (y0 + y1) / 2
    eps = min(1.0, length * 0.01)
    plus = filled(contours, rule, mx + nx * eps, my + ny * eps)
    minus = filled(contours, rule, mx - nx * eps, my - ny * eps)
    if plus == minus:
        return 0
    return 1 if minus else -1


def regions(contours, rule):
    """The filled regions as (outer, holes): each contour whose inside is
    filled, with the contours directly inside it whose inside is empty."""
    parents = []
    for i, c in enumerate(contours):
        best = None
        for j, d in enumerate(contours):
            if i != j and inside(d, *c[0]) and (best is None or abs(signed_area(d)) < abs(signed_area(contours[best]))):
                best = j
        parents.append(best)

    def inner_point(i):
        """A point inside contour i but outside its children."""
        c = contours[i]
        children = [contours[k] for k, p in enumerate(parents) if p == i]
        cx, cy = sum(p[0] for p in c) / len(c), sum(p[1] for p in c) / len(c)
        n = len(c)
        for k in range(n):
            (x0, y0), (x1, y1) = c[k], c[(k + 1) % n]
            length = math.hypot(x1 - x0, y1 - y0)
            if length == 0:
                continue
            for s in (1, -1):
                x = (x0 + x1) / 2 + s * (y1 - y0) / length
                y = (y0 + y1) / 2 - s * (x1 - x0) / length
                if inside(c, x, y) and not any(inside(h, x, y) for h in children):
                    return x, y
        return cx, cy

    fills = [filled(contours, rule, *inner_point(i)) for i in range(len(contours))]
    out = []
    for i, c in enumerate(contours):
        if not fills[i]:
            continue
        if parents[i] is not None and fills[parents[i]]:
            raise SystemExit("svg2splash: a filled contour inside a filled one is not supported")
        holes = [contours[k] for k, p in enumerate(parents) if p == i and not fills[k]]
        out.append((c, holes))
    return out


def split_edges(contour, spacing):
    """The contour with points added along each edge longer than spacing, so
    that the warp bends it."""
    out = []
    n = len(contour)
    for i in range(n):
        (x0, y0), (x1, y1) = contour[i], contour[(i + 1) % n]
        pieces = max(1, math.ceil(math.hypot(x1 - x0, y1 - y0) / spacing))
        out.extend((x0 + (x1 - x0) * k / pieces, y0 + (y1 - y0) * k / pieces) for k in range(pieces))
    return out


def grid_points(outer, holes, spacing):
    """Points on a square grid inside the region, none nearer its outline
    than a third of the spacing, so that the mesh has no long triangles for
    the splash's warp to bend."""
    x0, y0, x1, y1 = bbox(outer)
    rings = [outer] + holes
    out = []
    margin2 = (spacing / 3) ** 2
    y = y0 + spacing / 2
    while y < y1:
        x = x0 + spacing / 2
        while x < x1:
            if winding([outer], x, y) and not any(winding([h], x, y) for h in holes):
                near = False
                for c in rings:
                    n = len(c)
                    for i in range(n):
                        (ax, ay), (bx, by) = c[i], c[(i + 1) % n]
                        dx, dy = bx - ax, by - ay
                        t = max(0.0, min(1.0, ((x - ax) * dx + (y - ay) * dy) / (dx * dx + dy * dy or 1)))
                        if (ax + t * dx - x) ** 2 + (ay + t * dy - y) ** 2 < margin2:
                            near = True
                            break
                    if near:
                        break
                if not near:
                    out.append((x, y))
            x += spacing
        y += spacing
    return out


def in_circle(a, b, c, d):
    """True if d lies inside the circle through a, b and c."""
    adx, ady = a[0] - d[0], a[1] - d[1]
    bdx, bdy = b[0] - d[0], b[1] - d[1]
    cdx, cdy = c[0] - d[0], c[1] - d[1]
    det = ((adx * adx + ady * ady) * (bdx * cdy - cdx * bdy) - (bdx * bdx + bdy * bdy) * (adx * cdy - cdx * ady)
           + (cdx * cdx + cdy * cdy) * (adx * bdy - bdx * ady))
    orient = (b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0])
    return det * orient > 0


def delaunay_flips(tris, pts, fixed):
    """Flips interior edges, never those in fixed, until each pair of
    triangles meets the Delaunay condition: ear clipping's slivers become
    triangles as round as the points allow."""
    tris = [list(t) for t in tris]
    for _ in range(50):
        edges = {}
        for k, t in enumerate(tris):
            for e in ((t[0], t[1]), (t[1], t[2]), (t[2], t[0])):
                edges.setdefault(frozenset(e), []).append(k)
        flipped = False
        done = set()
        for e, owners in edges.items():
            if len(owners) != 2 or e in fixed or owners[0] in done or owners[1] in done:
                continue
            a, b = tuple(e)
            t1, t2 = tris[owners[0]], tris[owners[1]]
            (c,) = set(t1) - e
            (d,) = set(t2) - e
            if not in_circle(pts[a], pts[b], pts[c], pts[d]):
                continue
            # Only a convex quadrilateral can flip: c and d on either side of
            # a-b, and a and b on either side of c-d.
            def side(p, q, r):
                return (pts[q][0] - pts[p][0]) * (pts[r][1] - pts[p][1]) - (pts[q][1] - pts[p][1]) * (pts[r][0] - pts[p][0])
            if side(c, d, a) * side(c, d, b) >= 0 or side(a, b, c) * side(a, b, d) >= 0:
                continue
            tris[owners[0]] = [c, d, a]
            tris[owners[1]] = [d, c, b]
            done.update(owners)
            flipped = True
        if not flipped:
            break
    return [tuple(t) for t in tris]


def stripify(triangles):
    """Greedy triangle strips. Culling is off, so a strip's winding does not
    matter: each next triangle need only share the last two points."""
    edges = {}
    for t, (a, b, c) in enumerate(triangles):
        for e in ((a, b), (b, c), (c, a)):
            edges.setdefault(frozenset(e), []).append(t)
    used = [False] * len(triangles)

    def neighbours(t):
        a, b, c = triangles[t]
        return sum(1 for e in ((a, b), (b, c), (c, a)) for u in edges[frozenset(e)] if u != t and not used[u])

    strips = []
    while True:
        free = [t for t in range(len(triangles)) if not used[t]]
        if not free:
            break
        start = min(free, key=neighbours)
        used[start] = True
        a, b, c = triangles[start]
        best = None
        # Start the strip so that its open end has an unused neighbour.
        for order in ((a, b, c), (b, c, a), (c, a, b)):
            if any(not used[u] for u in edges[frozenset(order[1:])]):
                best = order
                break
        strip = list(best or (a, b, c))
        while True:
            e = frozenset(strip[-2:])
            nxt = [u for u in edges[e] if not used[u]]
            if not nxt:
                break
            u = nxt[0]
            used[u] = True
            (third,) = set(triangles[u]) - e
            strip.append(third)
        strips.append(strip)
    return strips


def rgb565_exact(rgb):
    r, g, b = rgb >> 16, (rgb >> 8) & 0xff, rgb & 0xff
    r = min(248, (r + 4) // 8 * 8)
    g = min(252, (g + 2) // 4 * 4)
    b = min(248, (b + 4) // 8 * 8)
    return r << 16 | g << 8 | b


class Piece:
    def __init__(self, contours, rule, rgb, opacity, role, item, name):
        self.contours = [clean(c) for c in contours]
        self.contours = [c for c in self.contours if len(c) >= 3]
        self.rule = rule
        self.rgb = rgb565_exact(rgb) if opacity >= 1.0 else rgb
        self.opacity = opacity
        self.role = role
        self.item = item
        self.name = name


def build(svg, tolerance):
    shapes, view = svgfill.read(svg, tolerance)
    pieces = []
    letters = []
    particles = []
    eye_rects = []
    for s in shapes:
        labels = s.labels
        if "mouth" in labels:
            role = ROLE_MOUTH
        elif "letters" in labels:
            role = ROLE_LETTER
            letters.append(s)
        elif "particles" in labels:
            role = ROLE_PARTICLE
            particles.append(s)
        elif "pupils" in labels:
            role = ROLE_PUPIL
        else:
            role = ROLE_BODY
        if "eyes" in labels:
            eye_rects.append(bbox(s.contours[0]))
        pieces.append(Piece(s.contours, s.rule, s.rgb, s.opacity, role, 0, s.id))
        if "outline" in labels:
            outline = pieces[-1]

    # Letters: the shapes whose spans across overlap are one letter, the i's
    # and the j's dots with their stems. Numbered left to right.
    spans = []
    for s in letters:
        x0, _, x1, _ = bbox([p for c in s.contours for p in c])
        spans.append([x0, x1, [s.id]])
    spans.sort()
    merged = []
    for x0, x1, ids in spans:
        if merged and min(x1, merged[-1][1]) - max(x0, merged[-1][0]) > 0.5 * min(x1 - x0, merged[-1][1] - merged[-1][0]):
            merged[-1][1] = max(merged[-1][1], x1)
            merged[-1][2] += ids
        else:
            merged.append([x0, x1, ids])
    letter_of = {i: k for k, (_, _, ids) in enumerate(merged) for i in ids}
    # Particles: numbered by their distance from the spiral, nearest first,
    # the order they land in.
    order = sorted(particles, key=lambda s: math.hypot(*(a - b for a, b in zip(
        ((bbox(s.contours[0])[0] + bbox(s.contours[0])[2]) / 2, (bbox(s.contours[0])[1] + bbox(s.contours[0])[3]) / 2),
        SPIRAL))))
    particle_of = {s.id: k for k, s in enumerate(order)}
    for p in pieces:
        if p.role == ROLE_LETTER:
            p.item = letter_of[p.name]
        elif p.role == ROLE_PARTICLE:
            p.item = particle_of[p.name]

    # Eyelids: the outline's holes over the eyes' whites, filled with the
    # outline's colour, painted over the pupils. Left eye first.
    holes = [c for c in outline.contours if signed_area(c) < 0]
    lids = []
    for r in eye_rects:
        for c in holes:
            x0, y0, x1, y1 = bbox(c)
            if x0 >= r[0] - 50 and x1 <= r[2] + 50 and y0 >= r[1] - 50 and y1 <= r[3] + 50:
                lids.append(c)
    lids.sort(key=lambda c: bbox(c)[0])
    if len(lids) != 2:
        raise SystemExit(f"svg2splash: found {len(lids)} eye holes, not 2")
    last_pupil = max(i for i, p in enumerate(pieces) if p.role == ROLE_PUPIL)
    for k, c in enumerate(lids):
        pieces.insert(last_pupil + 1 + k, Piece([list(reversed(c))], "nonzero", outline.rgb, 1.0, ROLE_LID, k,
                                                f"lid{k}"))
    return pieces, len(merged), len(particles)


def emit(pieces, letters, particles, out, source, spacing):
    xy = []
    strip_index = []
    strips = []
    rings = []
    rows = []
    items = {}
    for p in pieces:
        warped = p.role not in (ROLE_LETTER, ROLE_PARTICLE)
        if warped:
            p.contours = [split_edges(c, spacing) for c in p.contours]
        first_vertex = len(xy)
        first_strip = len(strips)
        first_ring = len(rings)
        for c in p.contours:
            side = feather_side(p.contours, p.rule, c)
            if side:
                rings.append((len(xy), len(c), side))
            xy.extend(c)
        tris = []
        base = {}
        offset = first_vertex
        fixed = set()
        for c in p.contours:
            base[id(c)] = offset
            fixed.update(frozenset((offset + k, offset + (k + 1) % len(c))) for k in range(len(c)))
            offset += len(c)
        for outer, holes in regions(p.contours, p.rule):
            pts = list(outer)
            index = [base[id(outer)] + k for k in range(len(outer))]
            hole_at = []
            for h in holes:
                hole_at.append(len(pts))
                pts.extend(h)
                index.extend(base[id(h)] + k for k in range(len(h)))
            # The warped pieces get points inside as well, single-point holes
            # to earcut, so that their triangles are small enough to bend.
            for s in grid_points(outer, holes, spacing) if warped else []:
                hole_at.append(len(pts))
                pts.append(s)
                index.append(len(xy))
                xy.append(s)
            local = earcut.earcut(pts, hole_at)
            if warped:
                where = {v: pts[k] for k, v in enumerate(index)}
                local = [tuple(index[v] for v in t) for t in local]
                tris.extend(delaunay_flips(local, where, fixed))
            else:
                tris.extend(tuple(index[v] for v in t) for t in local)
        for s in stripify(tris):
            strips.append((len(strip_index), len(s)))
            strip_index.extend(s)
        alpha = round(p.opacity * 255)
        rows.append((first_vertex, len(xy) - first_vertex, first_strip, len(strips) - first_strip, first_ring,
                     len(rings) - first_ring, alpha << 24 | p.rgb, p.role, p.item, p.name))
        if p.role in (ROLE_LID, ROLE_MOUTH, ROLE_LETTER, ROLE_PARTICLE):
            b = bbox([q for c in p.contours for q in c])
            key = (p.role, p.item)
            if key in items:
                o = items[key]
                b = (min(o[0], b[0]), min(o[1], b[1]), max(o[2], b[2]), max(o[3], b[3]))
            items[key] = b
    if len(xy) > 65535:
        raise SystemExit("svg2splash: too many points for 16-bit indices")
    whole = bbox(xy)

    def f(v):
        return f"{v:.1f}f"

    lines = [
        f"/* Generated by tools/splash/svg2splash.py from {source}: do not edit. */",
        "#ifndef ENJ_SPLASH_ART_H",
        "#define ENJ_SPLASH_ART_H",
        "",
        '#include "enj_splash_frame.h"',
        "",
        "/* The mascot's bounds and the centre of its tail's spiral, in SVG units. */",
        f"#define ENJ_SPLASH_ART_X0 {f(whole[0])}",
        f"#define ENJ_SPLASH_ART_Y0 {f(whole[1])}",
        f"#define ENJ_SPLASH_ART_X1 {f(whole[2])}",
        f"#define ENJ_SPLASH_ART_Y1 {f(whole[3])}",
        f"#define ENJ_SPLASH_ART_SPIRAL_X {f(SPIRAL[0])}",
        f"#define ENJ_SPLASH_ART_SPIRAL_Y {f(SPIRAL[1])}",
        f"#define ENJ_SPLASH_ART_POINTS {len(xy)}",
        f"#define ENJ_SPLASH_ART_LETTERS {letters}",
        f"#define ENJ_SPLASH_ART_PARTICLES {particles}",
        "",
        f"static const float enj_splash_art_xy[{len(xy)}][2] = {{",
    ]
    for k in range(0, len(xy), 4):
        lines.append("    " + " ".join(f"{{{f(x)}, {f(y)}}}," for x, y in xy[k:k + 4]))
    lines.append("};")
    lines.append("")
    lines.append(f"static const uint16_t enj_splash_art_strip_index[{len(strip_index)}] = {{")
    for k in range(0, len(strip_index), 16):
        lines.append("    " + " ".join(f"{v}," for v in strip_index[k:k + 16]))
    lines.append("};")
    lines.append("")
    lines.append(f"static const enj_splash_span_t enj_splash_art_strips[{len(strips)}] = {{")
    for k in range(0, len(strips), 6):
        lines.append("    " + " ".join(f"{{{a}, {b}}}," for a, b in strips[k:k + 6]))
    lines.append("};")
    lines.append("")
    lines.append(f"static const enj_splash_ring_t enj_splash_art_rings[{len(rings)}] = {{")
    for k in range(0, len(rings), 4):
        lines.append("    " + " ".join(f"{{{a}, {b}, {c}}}," for a, b, c in rings[k:k + 4]))
    lines.append("};")
    lines.append("")
    lines.append("/* In paint order. */")
    lines.append(f"static const enj_splash_piece_t enj_splash_art_pieces[{len(rows)}] = {{")
    for r in rows:
        lines.append(f"    {{{r[0]}, {r[1]}, {r[2]}, {r[3]}, {r[4]}, {r[5]}, 0x{r[6]:08x}u, "
                     f"ENJ_SPLASH_ROLE_{ROLE_NAMES[r[7]]}, {r[8]}}}, /* {r[9]} */")
    lines.append("};")
    lines.append("")
    lines.append("/* The animated items' bounds: x0, y0, x1, y1. */")
    for role, count in ((ROLE_LID, 2), (ROLE_MOUTH, 1), (ROLE_LETTER, letters), (ROLE_PARTICLE, particles)):
        name = ROLE_NAMES[role].lower()
        lines.append(f"static const float enj_splash_art_{name}_box[{count}][4] = {{")
        for k in range(count):
            b = items[(role, k)]
            lines.append(f"    {{{f(b[0])}, {f(b[1])}, {f(b[2])}, {f(b[3])}}},")
        lines.append("};")
    lines.append("")
    lines.append("#endif")
    with open(out, "w") as fh:
        fh.write("\n".join(lines) + "\n")
    tri_count = sum(b - 2 for _, b in strips)
    print(f"svg2splash: {len(rows)} pieces, {len(xy)} points, {tri_count} triangles in {len(strips)} strips "
          f"({len(strip_index)} strip points), {len(rings)} rings")


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("svg")
    ap.add_argument("out")
    ap.add_argument("--tolerance", type=float, default=8.0,
                    help="how far a flattened curve may stray, in SVG units (default 8, a quarter "
                         "pixel at the splash's size)")
    ap.add_argument("--spacing", type=float, default=300.0,
                    help="the grid of points inside the warped pieces, in SVG units (default 300, "
                         "about nine pixels)")
    ap.add_argument("--source", default="docs/img/enDjinn.svg", help="the SVG's name in the comment")
    args = ap.parse_args()
    pieces, letters, particles = build(args.svg, args.tolerance)
    emit(pieces, letters, particles, args.out, args.source, args.spacing)


if __name__ == "__main__":
    main()
