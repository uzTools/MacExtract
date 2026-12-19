# RELEASING.md — cutting a release

**Never tag one unasked** (CLAUDE.md, *Cutting a release*). Pushing a `v*`
tag publishes a GitHub release under the maintainer's name, the application
attached (`.github/workflows/release.yml`, the runner's own token; a
deploy-key push may add workflow files — do not re-derive either).

```sh
# bump UNC_VERSION in include/macextract.h FIRST
sh tools/make_dist.sh                    # rebuild dist/ from current source
# commit dist/ + docs, ./ci.sh green, push main FIRST
git tag -a v0.12 -m "..."                # annotated; the message is the tag's
git push origin v0.12
```

- **`UNC_VERSION` is the source of truth**; `check_docs.py` and
  `check_helpers.py` fail on anything that missed the bump.
- **Push `main` before tagging** (Actions reads the workflow from the pushed
  ref), with `dist/` current: the workflow publishes what is committed.
- **The release notes are `dist/README.txt`, verbatim**, this version's
  changes only; the previous notes move to the top of `CHANGES.md`. The
  floppies' "Read Me" is `docs/floppy-read-me.txt`.
- **`PROGRESS.md` names the release** in its opening line ("released in
  vX.Y.Z (date)"): update it, and any milestone row since the last tag, in
  the commit that bumps `UNC_VERSION`.
- **The maintainer reads `README.md` and `dist/README.txt` before every
  release.** Hand him both as they will ship and wait for his go; a request
  to release is not that go.
- **Report a release published only once the API lists its assets**:
  `git ls-remote --tags origin`, then
  `curl -sS https://api.github.com/repos/uzTools/MacExtract/releases/tags/vX.Y.Z`
  (about a minute after the push).
- **If it does not show the new version, re-push the same tag**:
  `git push origin :refs/tags/vX.Y.Z && git push origin vX.Y.Z` (DECISIONS.md
  2026-08-26, *the tag that did not fire*).
