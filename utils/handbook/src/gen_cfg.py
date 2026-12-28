#!/usr/bin/env python3
"""Expand @@CFG:name@@ placeholders in frame/tpl/*.html into SVG CFG diagrams.

Usage: python3 gen_cfg.py   (writes frame/sections/<same name>.html)
"""
import html
import pathlib
import re

COL = {"n": "#6aa8ff", "t": "#4fcf8a", "f": "#ff7b72", "p": "#b48cff", "d": "#6f7b8d", "w": "#ffb454"}

# node: (id, col, row, title, [lines], color)   edges: (src, dst, label, kind)  kind t/f/n/b(back)
CFGS = {
    "if": dict(w=980, nodes=[
        ("entry", 1, 0, "entry", ["%cmp = icmp slt i32 %a, 0", "br i1 %cmp, then, else"], "n"),
        ("then", 0, 1, "if.then", ["print(1)", "br if.end"], "t"),
        ("else", 1.9, 1, "if.else", ["%cmp2 = icmp eq i32 %a1, 0", "br i1 %cmp2, then3, else4"], "f"),
        ("then3", 1.35, 2, "if.then3", ["print(2)", "br if.end"], "t"),
        ("else4", 2.35, 2, "if.else4", ["print(3)", "br if.end"], "f"),
        ("end", 1, 3, "if.end  (merge)", ["; preds = then, then3, else4", "...código seguinte"], "p"),
    ], edges=[("entry", "then", "true", "t"), ("entry", "else", "false", "f"),
              ("else", "then3", "true", "t"), ("else", "else4", "false", "f"),
              ("then", "end", "", "n"), ("then3", "end", "", "n"), ("else4", "end", "", "n")]),
    "ifnoelse": dict(w=560, nodes=[
        ("c", 0.5, 0, "bloco atual", ["%cond = icmp ne i32 %a, 0", "br i1 %cond, then, end"], "n"),
        ("t", 0, 1, "if.then", ["print(4)", "br if.end"], "t"),
        ("e", 1, 2, "if.end", ["(falso vem direto)"], "p"),
    ], edges=[("c", "t", "true", "t"), ("c", "e", "false", "f"), ("t", "e", "", "n")]),
    "while": dict(w=760, nodes=[
        ("pre", 0.5, 0, "bloco anterior", ["store 0 → @g.i", "br while.cond"], "n"),
        ("cond", 0.5, 1, "while.cond", ["%cmp = icmp slt i32 %i, 10", "br i1 %cmp, body, end"], "w"),
        ("body", 0.5, 2, "while.body", ["i = i + 1 ; continue → cond", "break → end ; br while.cond"], "t"),
        ("end", 1.6, 2, "while.end", ["; preds = cond, (break)", "código seguinte"], "p"),
    ], edges=[("pre", "cond", "", "n"), ("cond", "body", "true", "t"), ("cond", "end", "false", "f"),
              ("body", "cond", "back edge / continue", "b"), ("body", "end", "break", "d")]),
    "for": dict(w=780, nodes=[
        ("init", 0.5, 0, "bloco atual", ["init: i = 0", "br for.cond"], "n"),
        ("cond", 0.5, 1, "for.cond", ["icmp slt i, 5", "br i1, body, end"], "w"),
        ("body", 0.5, 2, "for.body", ["sum = sum + i", "br for.step   (continue → step!)"], "t"),
        ("step", 0.5, 3, "for.step", ["i = i + 1", "br for.cond"], "n"),
        ("end", 1.6, 2, "for.end", ["; preds = cond, (break)"], "p"),
    ], edges=[("init", "cond", "", "n"), ("cond", "body", "true", "t"), ("cond", "end", "false", "f"),
              ("body", "step", "", "n"), ("step", "cond", "back edge", "b"), ("body", "end", "break", "d")]),
    "and": dict(w=760, nodes=[
        ("l", 0.5, 0, "leftEnd (fim da esquerda)", ["%cmp = icmp sgt i32 %a, 0", "br i1 %cmp, rhs, end"], "n"),
        ("r", 0, 1, "logic.rhs", ["%cmp1 = icmp ne i32 %b, 0", "br logic.end"], "t"),
        ("e", 1, 2, "logic.end", ["%logic = phi i1 [false, %leftEnd],", "               [%cmp1, %rightEnd]"], "p"),
    ], edges=[("l", "r", "true", "t"), ("l", "e", "false → resultado false", "f"), ("r", "e", "", "n")]),
    "div": dict(w=760, nodes=[
        ("c", 0.5, 0, "bloco atual", ["%div.iszero = icmp eq i32 %b, 0", "br i1 %div.iszero, zero, ok"], "n"),
        ("z", 0, 1, "div.zero", ["call @sa_panic(msg, file, i64 LINHA)", "unreachable"], "f"),
        ("o", 1, 1, "div.ok (continua AQUI)", ["%m1 = icmp eq %b, -1", "%safe = select %m1, 1, %b ; sdiv/select"], "t"),
    ], edges=[("c", "z", "true", "f"), ("c", "o", "false", "t")]),
    "dead": dict(w=620, nodes=[
        ("a", 0.5, 0, "if.then", ["ret i32 -1      ← terminador"], "t"),
        ("b", 0.5, 1, "after.return   ; No predecessors!", ["print(99)  ← código morto, mas IR válido", "..."], "d"),
    ], edges=[]),
}

BW, BH, GX, GY = 260, 64, 40, 46


def svg(name, spec):
    nodes = {n[0]: n for n in spec["nodes"]}
    rows = max(n[2] for n in spec["nodes"]) + 1
    W = spec["w"]
    cols = max(n[1] for n in spec["nodes"]) + 1
    span = (W - BW) / max(cols - 1, 1)

    def pos(n):
        x = 20 + n[1] * span if cols > 1 else (W - BW) / 2
        x = min(max(x, 10), W - BW - 10)
        y = 18 + n[2] * (BH + GY)
        return x, y

    mid = f"m{name}"
    out = [f'<figure class="svgwrap cfg"><svg viewBox="0 0 {W} {int(18 + rows * (BH + GY))}" width="100%" '
           f'font-family="var(--mono)">',
           '<defs>' + ''.join(
               f'<marker id="{mid}{k}" viewBox="0 0 10 10" refX="9" refY="5" markerWidth="7" markerHeight="7" '
               f'orient="auto-start-reverse"><path d="M0,0L10,5L0,10z" fill="{c}"/></marker>'
               for k, c in COL.items()) + '</defs>']
    for s, d, lab, kind in spec["edges"]:
        sx, sy = pos(nodes[s])
        dx, dy = pos(nodes[d])
        color = COL["n" if kind == "n" else ("n" if kind == "b" else kind)]
        if kind == "b":
            color = COL["w"]
        dash = ' stroke-dasharray="5 4"' if kind in ("b", "d") else ""
        mk = "w" if kind == "b" else ("n" if kind == "n" else kind)
        if kind == "b":  # back edge: out the left side, up, into the left side
            x1, y1 = sx, sy + BH / 2
            x2, y2 = dx, dy + BH / 2
            lx = min(x1, x2) - 30
            path = f"M{x1},{y1} L{lx},{y1} L{lx},{y2} L{x2 - 2},{y2}"
            tx, ty = lx - 4, (y1 + y2) / 2
            anchor = "end"
            if lx < 60:
                x1, x2 = sx + BW, dx + BW
                lx = max(x1, x2) + 30
                path = f"M{x1},{y1} L{lx},{y1} L{lx},{y2} L{x2 + 2},{y2}"
                tx, anchor = lx + 4, "start"
        else:
            x1, y1 = sx + BW / 2, sy + BH
            x2, y2 = dx + BW / 2, dy
            same = dy <= sy
            if same:  # same row: side to side
                x1, y1 = sx + BW, sy + BH / 2
                x2, y2 = dx, dy + BH / 2
            elif dx > sx + BW / 2 and nodes[d][2] - nodes[s][2] >= 1 and kind in ("d",) :
                x1, y1 = sx + BW, sy + BH * 0.75
                x2, y2 = dx + BW / 2, dy
            path = f"M{x1},{y1} C{x1},{(y1 + y2) / 2} {x2},{(y1 + y2) / 2} {x2},{y2 - 2}"
            if same:
                path = f"M{x1},{y1} L{x2 - 2},{y2}"
            tx, ty, anchor = (x1 + x2) / 2 + 6, (y1 + y2) / 2 - 4, "start"
            if same:
                tx, ty, anchor = (x1 + x2) / 2, y1 - 6, "middle"
        out.append(f'<path d="{path}" fill="none" stroke="{color}" stroke-width="1.8"{dash} '
                   f'marker-end="url(#{mid}{mk})"/>')
        if lab:
            out.append(f'<text x="{tx}" y="{ty}" fill="{color}" font-size="11" text-anchor="{anchor}">'
                       f'{html.escape(lab)}</text>')
    for n in spec["nodes"]:
        x, y = pos(n)
        c = COL[n[5]]
        out.append(f'<rect x="{x}" y="{y}" width="{BW}" height="{BH}" rx="8" fill="var(--bg2)" stroke="{c}" '
                   f'stroke-width="1.6"/>')
        out.append(f'<text x="{x + 10}" y="{y + 18}" fill="{c}" font-size="12" font-weight="700">'
                   f'{html.escape(n[3])}</text>')
        for i, line in enumerate(n[4]):
            out.append(f'<text x="{x + 10}" y="{y + 36 + i * 15}" fill="var(--fg2)" font-size="10.5">'
                       f'{html.escape(line)}</text>')
    out.append('</svg></figure>')
    return "".join(out)


def main():
    root = pathlib.Path(__file__).parent / "frame"
    for tpl in (root / "tpl").glob("*.html"):
        text = tpl.read_text()
        text = re.sub(r"@@CFG:(\w+)@@", lambda m: svg(m.group(1), CFGS[m.group(1)]), text)
        (root / "sections" / tpl.name).write_text(text)
        print("wrote", tpl.name)


if __name__ == "__main__":
    main()
