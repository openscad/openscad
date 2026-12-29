# AGENTS.md - OpenSCAD

Guidance for AI coding agents and agent-assisted contributors working on OpenSCAD.


## Working Agreements

- **The human contributor is in charge.** Agents assist analysis and implementation; the contributor owns all technical decisions, code review, and GitHub communication.
- **Never interact with GitHub autonomously.** Do not post comments, open issues/PRs, add reactions, or push commits without explicit human review and approval.
- **Be honest about verification.** Never claim tests or platforms were verified when they were not; explicitly report skipped, blocked, or unverified checks.
- **Do not weaken or rewrite tests just to pass CI.** Inspect every regression baseline change manually and explain why it is expected.

---

## Repository Overview & Build

See [`README.md`](./README.md) for build dependencies/instructions, [`doc/hacking.md`](./doc/hacking.md) for coding/beautify setup, and [`doc/specs/`](./doc/specs/) for feature specifications.

<!-- Room to expand: high-level directory map, standard CMake presets/commands, subsystem boundaries (Manifold/CGAL, Core/GUI, platform). -->

---

## Coding Style & Conventions

- **Strict C++17:** GCC/Clang builds enforce `CXX_STANDARD 17` with `CXX_EXTENSIONS OFF`; do not use C++20-only features (e.g., `std::span`, `<format>`).
- **Formatting & static analysis:** Run `./scripts/beautify.sh --check` on changed files (`./scripts/beautify.sh --all --check` matches CI) and introduce no new `clang-tidy` warnings.
- **GUI styling:** Do not use Qt stylesheets on widgets; any stylesheet blocks color/font inheritance and breaks dynamic light/dark theme switching.
- **Scope discipline:** No drive-by edits, no unrelated reformatting, and no accidental submodule pointer changes.

<!-- Room to expand: preferred OpenSCAD helpers, logging (`LOG`/`message_group`), path/error handling, legacy patterns to avoid. -->

---

## Testing & Verification

Every behavioral change needs a test that **fails without the fix and passes with it** (if automated testing is genuinely impossible, e.g., an OS window-manager race, explain why and provide exact manual reproduction steps).

Pick the right OpenSCAD test layer:
- **`.scad` CTest regression framework (default choice):** Use for language, evaluator, geometry, importer/exporter, and CLI behavior. Add or extend a `.scad` file under `tests/data/` and register it in the matching section of `tests/CMakeLists.txt`. Prefer **non-graphical tests** (`echo`, `dump`, `astdump`, `export-param`) over PNG render tests unless visual rendering is what changed (caveat: text comparison of lots of decimal values is not great). Reuse existing fixtures when possible and inspect every baseline diff manually.
- **Catch2 unit tests (`OpenSCADUnitTests`):** Use for pure C++ utilities, parsers, data structures, or math internals that are awkward to express in `.scad`, but only use for low-level components that are likely to change seldomly.
- **Qt GUI tests (`src/guitests/`):** Use for GUI state and interactions (tabs, editor, main window, dialogs, module cache).

<!-- Room to expand: exact CTest/Catch2/offscreen GUI test commands and platform caveats. -->

---

## Pull Request Requirements

Note: Human maintainer review time is OpenSCAD's scarcest resource; every contribution must carry enough real user value and verifiable evidence to justify human review.

### Hard Gates

**Do not create a PR until and unless ALL of the following are true:**

1. **It resolves a team-validated GitHub issue** *(exception: serious security fixes; see [Security Fixes](#security-fixes)).*
   - The issue must be validated by an OpenSCAD organization member (filed by a member, labeled `Tag: Verified`, or with explicit member agreement on the problem and approach in comments).
   - Self-assigning with `/assign-me` (`📍 Assigned`) is **not** validation.
   - Filing an issue yourself and immediately opening a PR without member triage is **not** validation.
   - Do not open unsolicited PRs for unused scripts, speculative cleanups, or aimless automated bug-hunt findings without observed user impact (human-vetted security audits addressing serious security risks are welcome; see [Security Fixes](#security-fixes)).
2. **Language, CLI, or file-format changes have settled design consensus.**
   - `.scad` backward compatibility is effectively permanent. Do not submit an implementation PR for new syntax, builtins, or behavior changes until maintainers agree on the design in the issue or spec (`doc/specs/`).
   - Gate new experimental language/geometry features behind `Feature::Experimental*` and verify `EXPERIMENTAL=OFF` still builds.
3. **Tests and checks pass** (see [Testing & Verification](#testing--verification) and [Coding Style & Conventions](#coding-style--conventions)).
4. **Required evidence is attached** (see [Required Evidence](#required-evidence) below).

### Required Evidence

In all cases, the PR description must be evidence-focused, demonstrating that the change has been exercised and validated before asking maintainers to review it:

- **Bug fix:** Minimal before/after reproduction (`.scad` snippet or CLI command) and before/after test output.
- **Feature / enhancement:** Concrete usage example(s) (`.scad`, CLI, or UI) showing the new behavior, edge cases and error paths exercised, and passing test output validating it against the agreed design or spec.
- **UI / visual fix:** **Before and after screenshots** (include light/dark mode if widgets or styling change).
- **Performance fix:** **Before and after benchmark or profiling numbers** on a reproducible test case (state build type and hardware).
- **Workflow / UX improvement:** A brief **CUJ (Critical User Journey) walkthrough** showing the user steps before and after.

### Security Fixes

Serious security issues have different workflow and disclosure rules than ordinary bugs. For serious security issues, e.g. arbitrary code execution or privilege escalation from interacting with OpenSCAD:

- **Follow [`SECURITY.md`](./SECURITY.md) for undisclosed vulnerabilities.** Do not report unpatched vulnerabilities or post a working proof-of-concept for an actively deployed, non-public issue in a public GitHub issue or PR; instead send a human-vetted report and proof-of-concept privately to `security@openscad.org` (fully automated dumps are discarded).
- **No pre-existing issue required.** Known/public serious security fixes and proactive hardening from security audits are exempt from Hard Gate #1; well-reasoned fixes for serious security issues are welcome even before users report them.
- **Handle evidence carefully.** When opening a public PR for a security fix (after coordination if undisclosed), describe the fix and include safe regression tests without publishing an active exploit proof-of-concept against released versions.

### Separate Green Refactoring

If fixing an issue reveals code that needs cleanup or restructuring first, **do not mix that refactoring into the fix PR**. Split the **green (strictly behavior-preserving) refactoring** into a separate prerequisite PR.

**Why:**
- A pure green refactor with zero behavior change is fast and low-risk for maintainers to review and merge.
- It keeps the actual bug-fix or feature diff small, readable, and easy to verify.
- It avoids holding back clean improvements if the follow-up fix needs design discussion or waits until after a release.

State explicitly in the refactoring PR that behavior is unchanged and what follow-up issue it prepares for.

### PR Description Format

Keep the PR body brief and scannable; reviewers can already read the diff.

- **Explain the *why* and the high-level shape; never narrate the diff.** Do **not** list changes file-by-file, enumerate every touched helper/test, or restate mechanical renames.
- **Keep it short (~10-20 lines for small/medium PRs).** Use the smallest clear representation (a 2-4 sentence summary, pseudocode, call/component tree, or diagram) and state each fact once.
- **Skip standard CI boilerplate.** Don't list `beautify.sh`, full unit/CTest suites, or compiler/OS banners that CI already reports; name only the specific test(s) exercising the changed behavior and anything CI cannot verify.
- **Focus on what the diff can't show:** design trade-offs, deliberate non-goals, subtle risks, and verification evidence.

Suggested PR description template:

```markdown
Closes #<validated-issue>

## Summary
<!-- 2-4 sentences (or a compact diagram/pseudocode) covering the problem, approach, and non-goals.
     Do NOT write a file-by-file changelog. -->

## Evidence
- **Before:** <!-- failing test/repro, screenshot, or benchmark -->
- **After:** <!-- passing result, screenshot, or benchmark -->
- **Tests:** <!-- specific test(s) covering the change; omit full CI suites; note anything unverified -->

## Merge Danger
- **Reversibility:** <!-- Easy to revert (internal/UI/refactor) or Hard to revert (public .scad/CLI/file-format contract) -->
- **Blast radius:** <!-- affected area + any subtle risk or caveat -->
```
