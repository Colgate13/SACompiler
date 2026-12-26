#!/usr/bin/env python3
"""
SACompiler: gerador da documentação visual.

    python3 utils/docgen/build.py          # gera tudo
    python3 utils/docgen/build.py --check  # só valida a gramática

Entradas (fontes, em utils/docgen/; edite estas):
    grammar.ebnf        gramática  -> diagramas de sintaxe + docs/grammar.md
    diagrams/*.dot      diagramas desenhados à mão (pipeline, léxico, AST, semântico)

Saídas (em docs/ na raiz do repo; geradas, NÃO edite):
    docs/images/grammar/<regra>.svg   um diagrama de sintaxe por regra
    docs/images/grammar.png           folha com todas as regras
    docs/images/<nome>.svg|png        cada .dot de diagrams/
    docs/images/overview.png          pôster com tudo empilhado
    docs/grammar.md                   regras + descrições + imagens

docs/lexical.md, docs/semantic.md e docs/README.md são escritos à mão (não são gerados).

Dependências: Graphviz (`dot`) e ImageMagick (`magick` ou `convert`), este último só para as folhas PNG.
"""
from __future__ import annotations

import re
import shutil
import subprocess
import sys
from dataclasses import dataclass, field
from pathlib import Path

import tempfile

ROOT = Path(__file__).resolve().parent          # utils/docgen
REPO = ROOT.parent.parent
OUT = REPO / "docs"                              # documentação final
GRAMMAR = ROOT / "grammar.ebnf"
DIAGRAMS = ROOT / "diagrams"
GRAMMAR_MD = OUT / "grammar.md"
IMAGES = OUT / "images"
GRAMMAR_IMAGES = IMAGES / "grammar"
START_RULE = "program"
DPI = "110"

# Paleta compartilhada com os .dot manuais (mantenha em sincronia com utils/docgen/diagrams/*.dot)
C_TERMINAL = "#FFF4CC"   # literal: "if", "("
C_NONTERM = "#DCEBFF"    # regra
C_TOKEN = "#DFF5E1"      # classe de token do léxico
C_PLANNED = "#EEEEEE"
C_LINE = "#4A5568"
FONT = "DejaVu Sans"
MONO = "DejaVu Sans Mono"


# --------------------------------------------------------------------------- #
# Parser de EBNF                                                              #
# --------------------------------------------------------------------------- #
@dataclass
class Rule:
    name: str
    expr: tuple
    docs: list[str] = field(default_factory=list)
    ast: str | None = None
    planned: bool = False
    section: str | None = None


TOKEN_RE = re.compile(
    r"""\s*(?:
        (?P<str>"(?:[^"\\]|\\.)*"|'(?:[^'\\]|\\.)*')
      | (?P<id>[A-Za-z_][A-Za-z0-9_]*)
      | (?P<sym>[=|\[\]{}();])
    )""",
    re.VERBOSE,
)


def lex_ebnf(text: str):
    """Gera tokens (kind, value, line). Linhas '#'/'##' viram DOC/SECTION."""
    text = re.sub(r"\(\*.*?\*\)", lambda m: "\n" * m.group(0).count("\n"), text, flags=re.S)
    for lineno, line in enumerate(text.splitlines(), 1):
        stripped = line.strip()
        if stripped.startswith("##"):
            yield ("SECTION", stripped[2:].strip(), lineno)
            continue
        if stripped.startswith("#"):
            yield ("DOC", stripped[1:].strip(), lineno)
            continue
        pos = 0
        while pos < len(line):
            if not line[pos:].strip():
                break
            m = TOKEN_RE.match(line, pos)
            if not m:
                raise SyntaxError(f"grammar.ebnf:{lineno}: caractere inesperado {line[pos:].strip()[:10]!r}")
            pos = m.end()
            kind = m.lastgroup
            yield (kind.upper(), m.group(kind), lineno)
    yield ("EOF", None, -1)


class EbnfParser:
    def __init__(self, text: str):
        self.toks = list(lex_ebnf(text))
        self.i = 0

    def peek(self):
        return self.toks[self.i]

    def take(self, kind=None, value=None):
        tok = self.toks[self.i]
        if (kind and tok[0] != kind) or (value and tok[1] != value):
            raise SyntaxError(f"grammar.ebnf:{tok[2]}: esperado {value or kind}, achei {tok[1]!r}")
        self.i += 1
        return tok

    def parse(self) -> list[Rule]:
        rules, docs, section = [], [], None
        while self.peek()[0] != "EOF":
            kind, value, _ = self.peek()
            if kind == "SECTION":
                section = value
                docs = []
                self.i += 1
                continue
            if kind == "DOC":
                docs.append(value)
                self.i += 1
                continue
            name = self.take("ID")[1]
            self.take("SYM", "=")
            expr = self.alt()
            self.take("SYM", ";")
            rule = Rule(name, expr, section=section)
            for d in docs:
                if d.startswith("@planned"):
                    rule.planned = True
                elif d.startswith("@ast"):
                    rule.ast = d[4:].strip()
                else:
                    rule.docs.append(d)
            rules.append(rule)
            docs = []
        return rules

    def alt(self):
        opts = [self.seq()]
        while self.peek()[1] == "|" and self.peek()[0] == "SYM":
            self.i += 1
            opts.append(self.seq())
        return opts[0] if len(opts) == 1 else ("alt", opts)

    def seq(self):
        items = []
        while True:
            kind, value, line = self.peek()
            if kind == "STR":
                self.i += 1
                items.append(("t", value[1:-1]))
            elif kind == "ID":
                self.i += 1
                items.append(("tok", value) if value.isupper() else ("n", value))
            elif kind == "SYM" and value in "[{(":
                self.i += 1
                inner = self.alt()
                close = {"[": "]", "{": "}", "(": ")"}[value]
                self.take("SYM", close)
                items.append({"[": ("opt", inner), "{": ("rep", inner), "(": inner}[value])
            else:
                break
        if not items:
            raise SyntaxError(f"grammar.ebnf:{self.peek()[2]}: expressão vazia")
        return items[0] if len(items) == 1 else ("seq", items)


def pretty(expr, top=True) -> str:
    k = expr[0]
    if k == "t":
        return f'"{expr[1]}"'
    if k in ("n", "tok"):
        return expr[1]
    if k == "seq":
        return " ".join(pretty(e, False) for e in expr[1])
    if k == "alt":
        s = " | ".join(pretty(e, False) for e in expr[1])
        return s if top else f"( {s} )"
    if k == "opt":
        return f"[ {pretty(expr[1])} ]"
    if k == "rep":
        return f"{{ {pretty(expr[1])} }}"
    raise ValueError(k)


def pretty_rule(rule: Rule) -> str:
    pad = " " * (len(rule.name) + 1)
    if rule.expr[0] == "alt" and len(rule.expr[1]) > 3:
        body = f"\n{pad}| ".join(pretty(e, False) for e in rule.expr[1])
    else:
        body = pretty(rule.expr)
    return f"{rule.name} = {body} ;"


def refs(expr, out=None) -> set[str]:
    out = set() if out is None else out
    k = expr[0]
    if k == "n":
        out.add(expr[1])
    elif k in ("seq", "alt"):
        for e in expr[1]:
            refs(e, out)
    elif k in ("opt", "rep"):
        refs(expr[1], out)
    return out


def validate(rules: list[Rule]) -> list[str]:
    names = {r.name for r in rules}
    errors, warnings = [], []
    seen = set()
    for r in rules:
        if r.name in seen:
            errors.append(f"regra duplicada: {r.name}")
        seen.add(r.name)
        for ref in refs(r.expr) - names:
            errors.append(f"{r.name}: referencia regra inexistente '{ref}'")
    # alcançabilidade a partir de START_RULE
    by_name = {r.name: r for r in rules}
    reach, stack = set(), [START_RULE]
    while stack:
        n = stack.pop()
        if n in reach or n not in by_name:
            continue
        reach.add(n)
        stack.extend(refs(by_name[n].expr))
    for r in rules:
        if r.name not in reach and not r.planned:
            warnings.append(f"regra inalcançável a partir de '{START_RULE}': {r.name}")
    for w in warnings:
        print(f"  aviso: {w}")
    return errors


# --------------------------------------------------------------------------- #
# Diagrama de sintaxe (railroad) em Graphviz                                 #
# --------------------------------------------------------------------------- #
class Railroad:
    def __init__(self, rule: Rule):
        self.rule = rule
        self.nodes: dict[str, str] = {}
        self.edges: list[list] = []  # [src, dst, kind]  kind: 'n' normal | 'skip' | 'back'
        self.n = 0

    def node(self, attrs: str) -> str:
        self.n += 1
        nid = f"n{self.n}"
        self.nodes[nid] = attrs
        return nid

    def junction(self) -> str:
        return self.node('shape=point width=0.05 height=0.05 color="%s"' % C_LINE)

    def edge(self, a, b, kind="n"):
        self.edges.append([a, b, kind])

    def symbol(self, expr) -> str:
        k, v = expr
        dashed = ' style="rounded,filled,dashed"' if self.rule.planned else ""
        if k == "t":
            fill = C_PLANNED if self.rule.planned else C_TERMINAL
            label = v.replace("&", "&amp;").replace("<", "&lt;").replace(">", "&gt;").replace('"', "&quot;")
            return self.node(
                f'shape=box style="rounded,filled" fillcolor="{fill}" fontname="{MONO}" '
                f'label=<<b>{label}</b>>{dashed}'
            )
        if k == "tok":
            fill = C_PLANNED if self.rule.planned else C_TOKEN
            return self.node(
                f'shape=box style="filled" fillcolor="{fill}" fontname="{MONO}" fontsize=11 '
                f'label="{v}"{dashed.replace("rounded,", "")}'
            )
        fill = C_PLANNED if self.rule.planned else C_NONTERM
        return self.node(
            f'shape=box style="filled" fillcolor="{fill}" label="{v}" URL="{v}.svg" '
            f'tooltip="ir para {v}"{dashed.replace("rounded,", "")}'
        )

    def build(self, expr, src, dst):
        k = expr[0]
        if k in ("t", "n", "tok"):
            s = self.symbol(expr)
            self.edge(src, s)
            self.edge(s, dst)
        elif k == "seq":
            cur = src
            for i, item in enumerate(expr[1]):
                nxt = dst if i == len(expr[1]) - 1 else self.junction()
                self.build(item, cur, nxt)
                cur = nxt
        elif k == "alt":
            for opt in expr[1]:
                j1, j2 = self.junction(), self.junction()
                self.edge(src, j1)
                self.build(opt, j1, j2)
                self.edge(j2, dst)
        elif k == "opt":
            j1, j2 = self.junction(), self.junction()
            self.edge(src, j1)
            self.build(expr[1], j1, j2)
            self.edge(j1, j2, "skip")
            self.edge(j2, dst)
        elif k == "rep":
            j1, j2 = self.junction(), self.junction()
            self.edge(src, j1)
            self.build(expr[1], j1, j2)
            self.edge(j1, j2, "back")   # desenhado j1->j2 com seta invertida = volta
            self.edge(j1, j2, "skip")   # zero ocorrências
            self.edge(j2, dst)
        else:
            raise ValueError(k)

    def collapse(self):
        """Remove junções supérfluas (1 entrada normal, 1 saída normal)."""
        changed = True
        while changed:
            changed = False
            for j, attrs in list(self.nodes.items()):
                if not attrs.startswith("shape=point"):
                    continue
                ins = [e for e in self.edges if e[1] == j]
                outs = [e for e in self.edges if e[0] == j]
                if len(ins) == 1 and len(outs) == 1 and ins[0][2] == outs[0][2] == "n" and ins[0][0] != outs[0][1]:
                    ins[0][1] = outs[0][1]
                    self.edges.remove(outs[0])
                    del self.nodes[j]
                    changed = True

    def dot(self) -> str:
        start = self.node(f'shape=plaintext fontsize=14 label=<<b>{self.rule.name}</b>>')
        end = self.node(f'shape=circle width=0.12 height=0.12 style=filled fillcolor="{C_LINE}" label=""')
        entry = self.junction()
        self.edge(start, entry)
        self.build(self.rule.expr, entry, end)
        self.collapse()
        out = [
            "digraph G {",
            f'  rankdir=LR; bgcolor="white"; nodesep=0.18; ranksep=0.28; pad=0.25;',
            f'  node [fontname="{FONT}" fontsize=12 height=0.34 color="{C_LINE}" penwidth=1.1];',
            f'  edge [color="{C_LINE}" arrowsize=0.55 penwidth=1.1];',
        ]
        for nid, attrs in self.nodes.items():
            out.append(f"  {nid} [{attrs}];")
        for a, b, kind in self.edges:
            if kind == "back":
                out.append(f'  {a} -> {b} [dir=back arrowtail=normal style=solid color="#2B6CB0"];')
            elif kind == "skip":
                out.append(f'  {a} -> {b} [arrowhead=none style=dashed color="#A0AEC0"];')
            else:
                is_junction_target = self.nodes.get(b, "").startswith("shape=point")
                out.append(f"  {a} -> {b}" + (" [arrowhead=none]" if is_junction_target else "") + ";")
        if self.rule.planned:
            out.append('  label="(planejado: ainda não implementado)"; fontcolor="#718096"; fontsize=11; labeljust=l;')
        out.append("}")
        return "\n".join(out)


# --------------------------------------------------------------------------- #
# Renderização                                                                #
# --------------------------------------------------------------------------- #
def run_dot(source: str, out_base: Path, formats=("svg", "png")):
    for fmt, extra in (("svg", []), ("png", [f"-Gdpi={DPI}"])):
        if fmt not in formats:
            continue
        subprocess.run(["dot", f"-T{fmt}", *extra, "-o", str(out_base.with_suffix("." + fmt))],
                       input=source.encode(), check=True)


def magick_cmd() -> list[str] | None:
    if shutil.which("magick"):
        return ["magick"]
    if shutil.which("convert"):
        return ["convert"]
    return None


def stack_pngs(pngs: list[Path], out: Path, titles: list[str] | None = None, gap=30):
    im = magick_cmd()
    if not im:
        print("  aviso: ImageMagick não encontrado; pulando", out.name)
        return
    args = [*im, "-background", "white"]
    for i, p in enumerate(pngs):
        if titles:
            args += ["(", "-font", "DejaVu-Sans-Bold", "-pointsize", "34", "-fill", "#1A202C",
                     f"label:{titles[i]}", str(p), "-gravity", "center", "-append",
                     "-gravity", "south", "-splice", f"0x{gap}", ")"]
        else:
            args += ["(", str(p), "-gravity", "south", "-splice", f"0x{gap}", ")"]
    args += ["-gravity", "west" if not titles else "center", "-append",
             "-bordercolor", "white", "-border", "30", str(out)]
    subprocess.run(args, check=True)


def write_grammar_md(rules: list[Rule]):
    lines = [
        "<!-- ARQUIVO GERADO. NÃO EDITE. Fonte: utils/docgen/grammar.ebnf",
        "     Regenerar: python3 utils/docgen/build.py -->",
        "",
        "# Gramática do SACompiler",
        "",
        "Gramática **real** implementada em `src/Parser/Parser.c`.",
        "Folha completa: [`grammar.png`](images/grammar.png).",
        "",
        "Legenda dos diagramas: 🟨 terminal literal · 🟦 regra (clicável no SVG) · 🟩 token do léxico · "
        "⬜ tracejado = planejado · linha azul = repetição · linha tracejada = pode pular.",
        "",
        "## Índice",
        "",
    ]
    lines += [f"- [`{r.name}`](#{r.name}){' *(planejado)*' if r.planned else ''}" for r in rules]
    section = None
    for r in rules:
        if r.section != section:
            section = r.section
            lines += ["", f"## {section}"]
        lines += ["", f'<a id="{r.name}"></a>', f"### `{r.name}`" + (" *(planejado)*" if r.planned else ""), ""]
        if r.docs:
            lines += [" ".join(r.docs), ""]
        if r.ast:
            lines += [f"**AST:** `{r.ast}`", ""]
        lines += ["```ebnf", pretty_rule(r), "```", "", f"![{r.name}](images/grammar/{r.name}.svg)"]
    GRAMMAR_MD.write_text("\n".join(lines) + "\n", encoding="utf-8")


def main():
    check_only = "--check" in sys.argv
    print(f"• lendo {GRAMMAR.relative_to(REPO)}")
    rules = EbnfParser(GRAMMAR.read_text(encoding="utf-8")).parse()
    errors = validate(rules)
    if errors:
        for e in errors:
            print(f"  ERRO: {e}")
        sys.exit(1)
    print(f"  {len(rules)} regras OK")
    if check_only:
        return
    if not shutil.which("dot"):
        sys.exit("Graphviz (dot) não encontrado. Instale: sudo apt install graphviz")

    GRAMMAR_IMAGES.mkdir(parents=True, exist_ok=True)
    for old in GRAMMAR_IMAGES.glob("*"):
        old.unlink()

    print(f"• diagramas de sintaxe -> {GRAMMAR_IMAGES.relative_to(REPO)}")
    with tempfile.TemporaryDirectory() as tmp:   # PNGs por regra só servem para montar a folha
        tmp = Path(tmp)
        for r in rules:
            src = Railroad(r).dot()
            run_dot(src, GRAMMAR_IMAGES / r.name, formats=("svg",))
            run_dot(src, tmp / r.name, formats=("png",))
        stack_pngs([tmp / f"{r.name}.png" for r in rules], IMAGES / "grammar.png", gap=12)

    print(f"• diagramas manuais ({DIAGRAMS.relative_to(REPO)}/*.dot)")
    manual = sorted(DIAGRAMS.glob("*.dot"))
    for d in manual:
        run_dot(d.read_text(encoding="utf-8"), IMAGES / d.stem)
        print(f"  {d.name}")

    print("• grammar.md")
    write_grammar_md(rules)

    print("• overview.png")
    order = [("pipeline", "1. Pipeline do compilador"), ("lexer", "2. Análise léxica"),
             ("ast", "3. AST (saída do parser)"), ("semantic", "4. Análise semântica")]
    parts = [(IMAGES / f"{n}.png", t) for n, t in order if (IMAGES / f"{n}.png").exists()]
    parts.append((IMAGES / "grammar.png", f"{len(parts) + 1}. Gramática"))
    stack_pngs([p for p, _ in parts], IMAGES / "overview.png", titles=[t for _, t in parts], gap=60)
    print("pronto ✔")


if __name__ == "__main__":
    main()
