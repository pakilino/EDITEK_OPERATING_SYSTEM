# EDITEK OS recovery baseline

This branch is anchored to the source commit used by the last user-identified working build, GitHub Actions run #2618 (`e598fac5b4979ff5959c9b39d884ac3c4adb0573`).

## Recovery rules

- Preserve this commit as the known-good comparison point.
- Do not merge the divergent PR #117 branch into this line without a reviewed integration plan.
- Do not duplicate File Explorer copy, cut, or paste functionality already present in this baseline.
- Run automated build and regression checks before producing an ISO.
- ISO boot testing is performed manually by the project owner; automated CI success is not proof of real-hardware bootability.
- Investigate black-screen reports against this exact source and its build artifacts before making boot-path changes.
