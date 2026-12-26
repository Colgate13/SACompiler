## Summary

<!-- What does this change and why? Link the issue: Closes #123 -->

## Checklist

- [ ] `make CFLAGS="-g -Wall -Wextra -Werror"` builds without warnings
- [ ] `make test` and `make test-asan` pass
- [ ] New or changed behavior has cases in `utils/tests/`
- [ ] `make format-check` passes
- [ ] Documentation sources in `utils/docgen/` / `docs/` are updated and regenerated (`make docs`), if the grammar, AST or rules changed
- [ ] `CHANGELOG.md` has an entry under `Unreleased`, if the change is user-visible
