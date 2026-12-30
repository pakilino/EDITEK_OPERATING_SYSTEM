# EDITEK OS boot regression recovery

## Confirmed reference

- Last owner-confirmed working desktop ISO: workflow #2163.
- Reference branch: `feat/p0-baseline-reconciliation`.
- Reference commit: `241851da5865150f5c00e94062883b311ea476c8`.
- Later builds on `feat/ahci-controller-discovery` are reported by the owner to reach boot but show a black screen.
- The AHCI branch has substantial divergence from the #2163 reference; its successful CI status does not establish a working desktop.

## Recovery rules

1. Keep the #2163 reference commit unchanged.
2. Build from this recovery branch, whose source starts at the #2163 commit.
3. Do not merge the divergent AHCI branch wholesale.
4. Preserve the existing desktop initialization sequence and P0 features.
5. Reintroduce later changes in small, reviewable groups only after inspecting their dependencies.
6. Keep automated checks host-side; never boot/test generated ISO artifacts in CI.
7. A successful build is not evidence that the desktop was manually boot-verified. The owner performs ISO testing.

## First recovery build

This commit intentionally contains documentation only. Its workflow run is a baseline build of the exact #2163 source tree plus recovery documentation; it does not yet introduce driver or kernel changes.
