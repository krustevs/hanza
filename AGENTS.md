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

## After each logical stage

1. Run checks appropriate to the changes and review the diff. Fix failures
   before committing. Stage only files or hunks belonging to this stage.
2. After every development stage, run `make test && make utm` yourself from
   the repository root. Fix test failures and rerun the sequence before
   updating the VM. Verify the update succeeded and leave Hanza stopped so
   the user can press Play in UTM to boot the tested build. If the VM is in
   use or the update is blocked, preserve its state, report the blocker and
   retry when safe. Never force-stop the VM or bypass the updater's checks.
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
