---
name: raidline-build-test-regression
description: Run or diagnose Raidline builds, regression tests and exact-revision CI; not documentation wording changes.
---

# Build, Test and Regression

Follow [root validation](../../../AGENTS.md#validation) and [build instructions](../../../doc/engineering/BUILD_AND_TEST.md). Check the active preset, toolchain and worktree binding. Reuse compatible dependencies, never another active checkout's output. Start with incremental builds and focused regressions. Verify header dependencies and stale objects when class layout changes.

Keep exact input, binary and test identities. Use preflight run once per frozen input and verify unchanged evidence for commit and push. Separate infrastructure errors from test failures. Diagnose before any retry. Report actual platform, counts, skipped checks and failed evidence separately.
