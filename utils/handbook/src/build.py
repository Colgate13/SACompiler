#!/usr/bin/env python3
"""Assemble the offline handbook into one self-contained HTML file."""
import json, pathlib, sys

H = pathlib.Path(__file__).resolve().parent
S = H / "samples"
F = H / "frame"

SAMPLES = [
    ("01_hello", "1 · Variável global e aritmética", "A constante 7*3-1 vira 20 em -O2 (constant folding + mem2reg/globalopt). Em -O0 cada uso de 'a' é um load do global @g.a."),
    ("02_if", "2 · if / else", "Repare nos blocos if.then / if.else / if.end e nos 'br' que os ligam. Strings literais viram globais @.str."),
    ("03_loops", "3 · for, while, continue, && (LF1)", "O && vira um bloco logic.rhs + phi em logic.end (curto-circuito). continue salta para for.step."),
    ("04_fib", "4 · Função recursiva", "Parâmetro vira alloca + store (%n.addr); em -O2 o mem2reg remove a memória e o LLVM transforma parte da recursão."),
    ("05_strings", "5 · double, promoção int→double, strings e write (LF2)", "d = 3 é promovido (sitofp, constante 3.0). '+' com string chama sa_double_to_str + sa_str_concat do runtime."),
    ("06_panic", "6 · Divisão por zero → panic", "O codegen insere o teste de zero e o caso INT_MIN / -1 (select) antes do sdiv; sa_panic imprime arquivo:linha e sai com 101."),
]

def rd(p):
    return p.read_text(encoding="utf-8", errors="replace")

data = {}
for key, title, note in SAMPLES:
    data[key] = {
        "title": title, "note": note,
        "src": rd(S / f"{key}.code"),
        "tokens": rd(S / f"{key}.tokens"),
        "ast": rd(S / f"{key}.ast"),
        "typed": rd(S / f"{key}.typed"),
        "O0": rd(S / f"{key}.O0.ll"),
        "O2": rd(S / f"{key}.O2.ll"),
        "asm": rd(S / f"{key}.s"),
        "out": rd(S / f"{key}.out"),
    }

sections = sorted((F / "sections").glob("*.html"))
import html as _h, re as _re
def _raw(t):
    return _re.sub(r'(<pre[^>]*\bdata-raw\b[^>]*><code[^>]*>)(.*?)(</code></pre>)', lambda m: m.group(1)+_h.escape(_h.unescape(m.group(2)), quote=False)+m.group(3), t, flags=_re.S)
body = "\n".join(_raw(rd(p)) for p in sections)
html = f"""<!DOCTYPE html>
<html lang="pt-BR">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>SACompiler — Manual offline do Codegen (até LF2)</title>
<style>
{rd(F / 'style.css')}
</style>
</head>
<body>
<header id="top">
  <div class="brand">SA<span>Compiler</span> · Manual do Codegen</div>
  <input id="search" placeholder="Buscar no manual…  (atalho: /)">
  <div id="progress"><div></div></div><div id="progtxt"></div>
  <button id="theme" title="claro/escuro">◐ tema</button>
  <button id="reset" title="zerar progresso">↺</button>
</header>
<nav id="side"></nav>
<main>
{body}
<div class="footer">Gerado a partir da branch <code>feature_codegen</code> (protótipo até LF2). Arquivo único, funciona 100% offline. Progresso salvo no localStorage deste navegador.</div>
</main>
<script>window.SAMPLES = {json.dumps(data, ensure_ascii=False).replace('</', '<\\/')};</script>
<script>
{rd(F / 'app.js')}
</script>
</body>
</html>
"""
out = pathlib.Path(sys.argv[1]) if len(sys.argv) > 1 else H.parent / "index.html"
out.write_text(html, encoding="utf-8")
print(f"{out} {len(html)//1024} KiB, {len(sections)} sections")
