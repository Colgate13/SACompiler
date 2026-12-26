# Security policy

## Supported versions

Only the latest commit on `main` is supported.

## Reporting a vulnerability

Do not open a public issue for security problems. Use GitHub's
[private vulnerability reporting](https://github.com/Colgate13/SACompiler/security/advisories/new) instead.

Include the input file that triggers the problem, the command line, the observed behavior (crash, memory error,
hang) and, if available, the AddressSanitizer output (`make test-asan` builds an instrumented binary).

You should receive an answer within a week. Once a fix is available, the report is credited in the changelog unless you ask otherwise.

## Scope

SACompiler reads untrusted source files. Crashes, memory-safety errors or hangs on any input are in scope.
