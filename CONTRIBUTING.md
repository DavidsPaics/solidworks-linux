# Contributing

These rules apply to everyone who opens a pull request, including coding agents.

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
