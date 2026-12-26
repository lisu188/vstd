# AGENTS.md

Work autonomously within the requested scope. Parallelize independent investigations and verify assumptions against primary sources. Trace behavior from the real entry point to the code that owns it. Use the project’s vocabulary and keep changes local, preferably in one file. For bugs, replay the same save, seed, request, or input sequence in a regression test that fails before the fix and passes afterward. Profile before optimizing, compare identical workloads, and verify equivalent outputs. Keep documentation current and review the diff. Commit, push, and merge each small working increment into `origin/main` immediately without waiting for another prompt. Respect required checks, reviews, and branch protections. Report advisory or confirmed unrelated CI failures without delaying the merge. Resume from the merged commit and report exact commands, measured results, and remaining gaps.

## Formatting policy (repository-wide)

- All C++ source/header files (`*.cpp`, `*.cc`, `*.cxx`, `*.h`, `*.hpp`) must be formatted with `clang-format`.
- The canonical style is defined in the repository `.clang-format` file.
- Formatting is mandatory before committing C++ changes; do not rely on reviewers or CI to fix formatting drift.
- Before committing, run:
  - `cmake -S . -B build`
  - `cmake --build build --target format`
  - `cmake --build build --target format-check`
- If formatting drift is reported, fix it with:
  - `cmake --build build --target format`

## Command safety

- Keep command output concise and focused on the task.
- Do not use slow recursive shell patterns; prefer targeted `rg` queries.

## Git branch naming

- The default branch name has changed from `master` to `main`.
