# Contributing

These rules apply to everyone who opens a pull request, including coding agents.

## Use issues, so that nobody does the same work twice

Several people and coding agents work on this repository at the same time. Open problems and planned work are
[GitHub issues](https://github.com/DavidsPaics/solidworks-linux/issues).

1. **Before you start**, search the open issues and pull requests. If there is no issue for what you want to
   do, open one: what happens, what should happen, how to reproduce it, and what is already known.
2. **Claim it.** Assign yourself: `gh issue edit <number> --add-assignee @me`. This needs write access. Without
   it, comment "Working on this". Leave issues alone that someone else has claimed, or ask there first.
3. **Link it.** Write `Fixes #<number>` in the pull request description, so that merging closes the issue.
4. **If you stop**, write what you found in the issue and unassign yourself.

If you notice another problem on the way, open an issue for it instead of fixing it in the same pull request.
Issues are public: no serial numbers, account details or private files.

Small corrections, such as a typo, don't need an issue.

## Show visible changes with screenshots

If a change looks different on screen, put a picture from before and one from after it in the pull request
description. Changes without a visible difference, such as documentation, scripts or speed, don't need
pictures or charts.

- Take them in the running program, not from a mock-up. Say which desktop and GPU they are from.
- Check each picture before you upload it. It must not show a serial number, account details or private
  files.

## Say what you tested

List what you ran and what you did not try, for example another desktop or GPU.

## Before you start

[docs/DEVELOPMENT.md](docs/DEVELOPMENT.md) explains the layout, how to rebuild Wine after changing a patch,
and how to test. Never commit anything from `$SWL_DATA/reg/` or MSI logs: they contain the serial number.
