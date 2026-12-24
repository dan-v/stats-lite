# Releasing

1. Write what changed into [CHANGELOG.md](../CHANGELOG.md), under a heading with the version, such as `## 0.2.0`. It becomes the text of the release, below [how to open the app the first time](first-launch.md), and without it the run stops at once.
2. Merge to `main`.
3. On GitHub open [Actions → build](https://github.com/dan-v/stats-lite/actions/workflows/build.yml) and click **Run workflow**. Type the version and leave "Publish it" off: that is a practice run. It builds and tests everything as for a release and shows the release notes on its page, with the zip under Artifacts, but makes no tag and no release.
4. Do the same with "Publish it" on. After the tests this makes the tag and the [release](https://github.com/dan-v/stats-lite/releases), with `StatsLite.zip` and its SHA-256 checksum attached.

GitHub shows the button only once this workflow is on `main`. Practice runs work on any branch, releases only on `main`.

Pushing a tag makes a release too, without the button:

```sh
git tag v0.2.0
git push origin v0.2.0
```

## When a run fails

Nothing is published before all tests have passed. If the failure was bad luck, open the run and choose **Re-run failed jobs**, or **Re-run all jobs** if it is older than a day, because the packed tests are kept that long.

If something has to be fixed, fix it on `main` and start a new run. After a pushed tag, delete the tag first, since it points to the commit without the fix:

```sh
git push origin --delete v0.2.0
git tag -d v0.2.0
```

If only the last job fails, with a word about permissions or the `workflow` scope, `main` has probably moved on while the run was busy, and the workflow with it. Start a new run.

## The actions it uses

They are pinned to commits, with the version beside them, so that nobody can change them under us. To update one, take the commit of its new version from `git ls-remote --tags https://github.com/actions/checkout`.
