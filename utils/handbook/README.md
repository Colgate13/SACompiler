# utils/handbook/

An offline, self-contained study handbook (one HTML file, no network access) that explains everything
built on the `feature_codegen` prototype up to ticket LF2, and a step-by-step path (milestones M0–M13)
to re-implement the LLVM code generator, the runtime and the driver by hand.

- `index.html`: open it in any browser. Checklist progress is stored in the browser's localStorage.
- `src/`: the sources. `python3 src/gen_cfg.py && python3 src/build.py` regenerates `index.html`.
  - `frame/tpl/`: sections with `@@CFG:name@@` placeholders, expanded by `gen_cfg.py` into `frame/sections/`
  - `frame/sections/`: one HTML file per chapter, assembled in name order
  - `frame/style.css`, `frame/app.js`: layout, search, tabs, checklists, pipeline explorer, CFG tracer
  - `samples/`: real compiler output (tokens, AST, typed AST, IR at -O0/-O2, assembly, program output)
  - `try/`: small LLVM-C and IR programs quoted by the handbook

The handbook text is written in Portuguese: it is personal study material for the author and is not part
of the compiler documentation in `/docs`.
