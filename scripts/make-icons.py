#!/usr/bin/env python3
"""Pack line icons from a lucide package into resources/icons.txt.

Usage: scripts/make-icons.py <folder of the npm package "lucide-react" or "lucide">

Every output line is "name|path", where the path only uses the absolute
commands M, L, C and Z on lucide's 24x24 grid. That keeps the reader in
src/icons.cpp tiny and the program free of an SVG library.
To add an icon, put its lucide name into NAMES and run the script again.
"""
import math
import pathlib
import re
import sys

NAMES = """
arrow-down arrow-left-right arrow-right arrow-up binary book-open bookmark-plus box
calculator camera chart-line chart-spline check chevron-down chevron-left chevron-right
chevron-up chevrons-left chevrons-right circle circle-alert circle-check circle-question-mark clock copy cpu database
diff download equal eye-off file file-output file-plus file-text folder folder-open
git-compare grid-3x3 hash history house import info layers layout-dashboard
library link-2 list map minus palette panel-left pencil percent plus redo-2
rotate-ccw rows-3 save save-all scaling search settings shield-check sliders-horizontal
monitor sparkles square star tag trash-2 triangle-alert undo-2 unfold-vertical upload users wrench x zap
""".split()

NUM = re.compile(r"[-+]?(?:\d+\.?\d*|\.\d+)(?:[eE][-+]?\d+)?")


def tokens(d):
    """Yield (command, arguments) with the arc flags split correctly."""
    count = dict(m=2, l=2, h=1, v=1, c=6, s=4, q=4, t=2, a=7, z=0)
    for cmd, body in re.findall(r"([MmLlHhVvCcSsQqTtAaZz])([^MmLlHhVvCcSsQqTtAaZz]*)", d):
        n = count[cmd.lower()]
        if n == 0:
            yield cmd, []
            continue
        pos, args = 0, []
        while True:
            while pos < len(body) and body[pos] in " ,\n\t":
                pos += 1
            if pos >= len(body):
                break
            if cmd in "Aa" and len(args) % 7 in (3, 4):
                args.append(float(body[pos]))
                pos += 1
                continue
            m = NUM.match(body, pos)
            args.append(float(m.group()))
            pos = m.end()
        for i in range(0, len(args), n):
            use = cmd
            if i and cmd in "Mm":
                use = "L" if cmd == "M" else "l"
            yield use, args[i:i + n]


def arc(x1, y1, rx, ry, phi, large, sweep, x2, y2):
    """SVG arc -> list of cubic segments (W3C implementation notes, B.2.4)."""
    if rx == 0 or ry == 0 or (x1, y1) == (x2, y2):
        return [("L", [x2, y2])]
    rx, ry, phi = abs(rx), abs(ry), math.radians(phi)
    c, s = math.cos(phi), math.sin(phi)
    dx, dy = (x1 - x2) / 2, (y1 - y2) / 2
    xp, yp = c * dx + s * dy, -s * dx + c * dy
    lam = (xp / rx) ** 2 + (yp / ry) ** 2
    if lam > 1:
        rx, ry = rx * math.sqrt(lam), ry * math.sqrt(lam)
    num = (rx * ry) ** 2 - (rx * yp) ** 2 - (ry * xp) ** 2
    k = math.sqrt(max(0, num / ((rx * yp) ** 2 + (ry * xp) ** 2)))
    if bool(large) == bool(sweep):
        k = -k
    cxp, cyp = k * rx * yp / ry, -k * ry * xp / rx
    cx, cy = c * cxp - s * cyp + (x1 + x2) / 2, s * cxp + c * cyp + (y1 + y2) / 2
    a1 = math.atan2((yp - cyp) / ry, (xp - cxp) / rx)
    da = math.atan2((-yp - cyp) / ry, (-xp - cxp) / rx) - a1
    if sweep and da < 0:
        da += 2 * math.pi
    if not sweep and da > 0:
        da -= 2 * math.pi
    n = max(1, math.ceil(abs(da) / (math.pi / 2) - 1e-9))
    out, d = [], da / n
    t = 4 / 3 * math.tan(d / 4)
    at = lambda ux, uy: [cx + c * rx * ux - s * ry * uy, cy + s * rx * ux + c * ry * uy]
    for i in range(n):
        a, b = a1 + i * d, a1 + (i + 1) * d
        out.append(("C", at(math.cos(a) - t * math.sin(a), math.sin(a) + t * math.cos(a))
                    + at(math.cos(b) + t * math.sin(b), math.sin(b) - t * math.cos(b))
                    + at(math.cos(b), math.sin(b))))
    return out


def flatten(d):
    out, x, y, sx, sy, ctrl = [], 0.0, 0.0, 0.0, 0.0, None
    for cmd, a in tokens(d):
        rel, k = cmd.islower(), cmd.upper()
        if rel and k in "MLCSQT":
            a = [v + (y if i % 2 else x) for i, v in enumerate(a)]
        if k == "H":
            k, a = "L", [a[0] + (x if rel else 0), y]
        elif k == "V":
            k, a = "L", [x, a[0] + (y if rel else 0)]
        elif k == "A" and rel:
            a = a[:5] + [a[5] + x, a[6] + y]
        if k == "Z":
            out.append(("Z", []))
            x, y, ctrl = sx, sy, None
            continue
        if k == "S":
            first = [2 * x - ctrl[0], 2 * y - ctrl[1]] if ctrl else [x, y]
            k, a = "C", first + a
        if k in "QT":
            raise SystemExit("quadratic curves are not handled")
        out += arc(x, y, *a) if k == "A" else [(k, a)]
        ctrl = a[2:4] if k == "C" else None
        x, y = a[-2:]
        if k == "M":
            sx, sy = x, y
    return out


def shape_path(tag, p):
    f = lambda key, default=0.0: float(p.get(key, default))
    if tag == "path":
        return p["d"]
    if tag == "line":
        return f"M{f('x1')} {f('y1')}L{f('x2')} {f('y2')}"
    if tag in ("polyline", "polygon"):
        pts = NUM.findall(p["points"])
        pairs = [f"{pts[i]} {pts[i + 1]}" for i in range(0, len(pts), 2)]
        return "M" + "L".join(pairs) + ("Z" if tag == "polygon" else "")
    if tag in ("circle", "ellipse"):
        rx, ry = (f("r"), f("r")) if tag == "circle" else (f("rx"), f("ry"))
        cx, cy = f("cx"), f("cy")
        return f"M{cx - rx} {cy}A{rx} {ry} 0 1 1 {cx + rx} {cy}A{rx} {ry} 0 1 1 {cx - rx} {cy}Z"
    if tag == "rect":
        x, y, w, h = f("x"), f("y"), f("width"), f("height")
        r = f("rx", p.get("ry", 0))
        if not r:
            return f"M{x} {y}H{x + w}V{y + h}H{x}Z"
        a = f"A{r} {r} 0 0 1 "
        return (f"M{x + r} {y}H{x + w - r}{a}{x + w} {y + r}V{y + h - r}{a}{x + w - r} {y + h}"
                f"H{x + r}{a}{x} {y + h - r}V{y + r}{a}{x + r} {y}Z")
    raise SystemExit("unknown shape " + tag)


def main():
    folder = pathlib.Path(sys.argv[1]) / "dist/esm/icons"
    lines = []
    for name in sorted(set(NAMES)):
        file = next((folder / (name + e) for e in (".mjs", ".js") if (folder / (name + e)).exists()), None)
        if not file:
            raise SystemExit("lucide has no icon called " + name)
        alias = re.match(r"export \{ default \} from '\./([\w.-]+)'", file.read_text())
        if alias:                                   # renamed icon, old name kept
            file = folder / alias.group(1)
        shapes = re.findall(r'"(path|line|circle|ellipse|rect|polyline|polygon)",\s*\{([^}]*)\}',
                            file.read_text())
        if not shapes:
            raise SystemExit("no shapes in " + str(file))
        parts = []
        for tag, body in shapes:
            props = dict(re.findall(r'(\w+):\s*"([^"]*)"', body))
            for k, a in flatten(shape_path(tag, props)):
                parts.append(k + " ".join(f"{v:.3f}".rstrip("0").rstrip(".") or "0" for v in a))
        lines.append(name + "|" + "".join(parts))
    out = pathlib.Path(__file__).resolve().parent.parent / "resources/icons.txt"
    out.write_text("\n".join(lines) + "\n")
    print(len(lines), "icons,", out.stat().st_size, "bytes")


if __name__ == "__main__":
    main()
