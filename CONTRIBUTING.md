# Contributing

These rules apply to everyone who opens a pull request, including coding agents.

## Include screenshots in every pull request

- Show the problem before the change and the result after it, in the pull request description.
- Take them in the running program, not from a mock-up. Say which desktop and GPU they are from.
- If the change isn't visible on screen, show the test result before and after instead.
- Check each picture before you upload it. It must not show a serial number, account details or private
  files.

## Say what you tested

List what you ran and what you did not try, for example another desktop or GPU.

## Before you start

[docs/DEVELOPMENT.md](docs/DEVELOPMENT.md) explains the layout, how to rebuild Wine after changing a patch,
and how to test. Never commit anything from `$SWL_DATA/reg/` or MSI logs: they contain the serial number.
