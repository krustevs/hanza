# Hanza development workflow

🇺🇸 **English** / [🇷🇺 Русский](AGENTS.ru.md)

GitHub (`krustevs/hanza`) is the source of truth for this project.
Apply these rules to every task, including follow-up tasks in the same chat.

## Before each task

1. Check the current branch and local changes with `git status -sb`. Fetch
   updates with `git fetch origin` and inspect incoming changes.
2. Fast-forward the current branch to its upstream with `git merge --ff-only @{upstream}`
   when it is behind. On `main`, the upstream is `origin/main`. Preserve local
   work. If synchronization fails, report the problem before relying on local files.
3. Read the current decisions in `docs/adr/`. On other branches, also check
   `origin/main:docs/adr/` for new or updated decisions. Follow all applicable
   accepted ADRs. Never change an accepted ADR without explicit user approval.
   If a task conflicts with an accepted decision, flag it before implementing it.

## Working on both architectures

- Follow [ADR-0003](docs/adr/0003-parallel-architectures.md). Establish new
  mechanisms on ARM64 first, then implement the corresponding x86-64 parts
  within the same milestone. Keep shared logic in one place. Separate UEFI,
  CPU and platform details from the common kernel.
- Use `make test-arm64` or `make test-x86_64` during iteration. Keep the
  outputs under `build/arm64/` and `build/x86_64/` separate. Use HVF for
  ARM64 when available on Apple silicon and TCG for x86-64.
- Follow [ADR-0005](docs/adr/0005-platform-support-matrix.md): keep the
  Apple silicon synthetic boot suite passing alongside both reference
  architectures. Physical trials and actual third-party hypervisor
  compatibility require separate verification; no physical boot guard
  may be bypassed to complete a stage.
- Report blocked or unverified targets explicitly. Emulator results cover
  functional behavior only.

## After each logical stage

1. Run checks appropriate to the changes and review the diff. Fix failures
   before committing. Stage only files or hunks belonging to this stage.
2. After every kernel or loader development stage, run
   `make test && make test-apple-silicon && make utm` yourself from
   the repository root. Fix test failures and rerun the sequence before
   updating the VMs. Verify all three test suites and both disk updates. Leave
   **Hanza** (ARM64) and **Hanza x86-64** stopped and ready for Play in UTM.
   After display, firmware or VM configuration changes, also check the
   affected UTM displays and shut down the guests with Enter.
   If either VM is in use or the update is blocked, preserve its state,
   report the blocker and retry when safe. Never force-stop a VM or bypass
   the updater's checks. See the [UTM guide](docs/utm.md).
3. Commit each verified stage with an informative message. Push it to the
   corresponding branch on GitHub immediately and verify the remote commit ID.
   Do not create empty commits for read-only tasks.
4. If a conflict occurs or a push is rejected, preserve everyone's changes,
   stop the affected work and tell the user what happened. Never force-push
   or discard local work to resolve a conflict.

## Documentation language

- English is the canonical language of the project documentation.
- Maintain a Russian translation of every substantive documentation file,
  including the README, ADRs, guides and these agent instructions. Keep
  translations alongside the English originals using the `.ru.md` suffix.
- Provide reciprocal language links at the top of each document. Match the
  flag, emphasis and separator formatting in `README.md` and `README.ru.md`.
  Link to Russian versions of related documentation from Russian pages.
- Create or update both language versions in the same commit. Translations
  must preserve the technical meaning, commands and decisions of the
  English original; if the versions disagree, the English original is
  authoritative. Translating an accepted ADR must not change its substance.
- Keep source-code identifiers, source-code comments and commit messages
  in English. Do not duplicate source code or local build artifacts solely
  for translation.
- `AGENTS.md` is the authoritative agent instruction file; `AGENTS.ru.md`
  is its Russian translation for readers.
