# Scoping the Build workflow by the paths a change touches

## Why

`.github/workflows/build.yml` triggers on every pull request to `mercuryv2`
and every push to it, with no `paths:` filter, and each of its ten jobs
admits every pull request through its own condition
(`github.event_name == 'pull_request' || github.event_name == 'push' ||
github.event.inputs.build_X == 'true'`).

A pull request that touches only `packaging/flatpak/` therefore builds Linux
amd64, arm64 and armhf, Windows, macOS, Android and iOS, plus the three Fyne
UI jobs, on top of the Integration, Sanitizers, UT, AppImage and Flatpak
workflows. PR 808 at `4c312f1d` produced ten Build jobs, one of them on the
macOS runner, for a change confined to packaging, documentation and one Go
file.

## Goal

Skip a platform only when every path the change touches is on a list that
proves the platform cannot be affected. Build everything else, including
every change to packaging or to shared code.

## Design: skip only what is provably idle

The filter lives in the job condition, not in the trigger, because GitHub
applies `paths:` to the whole workflow: a documentation-only pull request
would lose every target at once.

1. A first job, `changes`, runs on one runner and costs seconds. It collects
   the paths between the merge base and the head of the change and publishes
   booleans such as `docs_only`.
2. Each platform job keeps its current condition and adds
   `&& needs.changes.outputs.docs_only != 'true'`.
3. The list of harmless paths starts minimal: `docs/**`, `*.md`, `LICENSE*`,
   `.github/ISSUE_TEMPLATE/**`. `packaging/**` is not on it.
4. The job fails open. When it cannot compute the diff, when the event is not
   a pull request, or when the change touches any path it does not know, it
   publishes `docs_only=false` and everything builds.

`push` to `mercuryv2` and `release.yml` keep running every target without a
condition.

## Implementation options

- Shell only, no new dependency: a step running `git diff --name-only
  "${{ github.event.pull_request.base.sha }}"...HEAD`, checked against the
  list, writing `docs_only=...` to `$GITHUB_OUTPUT`. The workflow's supply
  chain stays as it is today.
- `dorny/paths-filter`: less hand-written matching, but adds a third-party
  action that this repository does not use today.

Both need a checkout deep enough to reach the merge base, which the platform
jobs' checkout already uses.

## Growth of the list

A path joins the list only with evidence that each target it lets skip cannot
consume it, one path and one target at a time. `packaging/**` stays out on
purpose: the Flatpak manifest embeds files from `packaging/appimage/**` and
sets `FYNE_UI_TAGS`, so a packaging change is the case that should build
everything.

## Checks

- A pull request touching one file under `docs/` produces one `changes` job
  and zero platform jobs.
- A pull request touching `packaging/flatpak/build.sh` produces the same jobs
  as today.
- A `workflow_dispatch` run builds everything, as does any event where
  `docs_only` cannot be computed.
- Job counts and total minutes are compared on one documentation pull request
  and one code pull request before the change merges.

## Open questions

- Whether the saving pays for the extra job on every pull request: the gate
  costs a runner start and a deep enough checkout.
- Whether `Integration`, `Sanitizers` and `UT` should share the gate. They are
  the longest runs and they verify the shared C core that documentation
  cannot change.
- Which paths are truly idle. Only `docs/**` and the root Markdown files are
  argued for above; anything else needs the evidence in "Growth of the list".
