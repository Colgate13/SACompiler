## Summary

<!-- What does this change and why? Link the issue: Closes #123 -->

## Checklist

- [ ] `make check` passes (warnings as errors, every suite with and without sanitizers, formatting, grammar)
- [ ] `make CFLAGS="-g -Wall -Wextra -Werror"` builds without warnings
- [ ] `make test` and `make test-asan` pass
- [ ] New or changed behavior has cases in `utils/tests/` (`run/` for generated code)
- [ ] `make format-check` passes
- [ ] Documentation sources in `utils/docgen/` / `docs/` are updated and regenerated (`make docs`), if the grammar, AST or rules changed
- [ ] `CHANGELOG.md` has an entry under `Unreleased`, if the change is user-visible
