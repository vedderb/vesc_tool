---
title: Checking LispBM code
keywords: check, mistakes, errors, warnings, problems, underlined, red underline, orange underline, squiggly, lint, linter, syntax error, brackets, unknown function, not defined, variable not bound, misspelled, typo, several files, project, library, import, main script, false warning, hardware comment, @hw, hw_conf.c, own extensions, custom firmware, lbm_add_extension, platform, both platforms, hw-type, sysinfo
sources: vesc_tool lisptools/lispcheck.cpp checkFile importedCode loaders hardware, widgets/lispprogramdialog.cpp checkNext, widgets/scripteditor.cpp updateMarkers addMarkers, pages/pagelisp.cpp updateTarget on_checkButton_clicked, preferences.cpp checkLispBox
---

# Checking LispBM code

Many mistakes can be found without running the code. The editor underlines them while typing, and a button lists those of a whole program.

## Underlined mistakes

Hover over an underlined part to see what is wrong:

- **Red** is a mistake: brackets that do not match, a function that does not exist or that the connected device does not have, missing arguments, or code that never runs.
- **Orange** may be a mistake, such as a name that is not defined. What stops a function from being compiled to [bytecode](bytecode.md) is orange too.

When many names in a file are not found, or a file that it imports is missing, only those are marked that look like a misspelled one, as something else can define them.

The check can be turned off with **Edit > Preferences > Check LispBM while Typing**.

## All problems of a program

The button with the checklist at the top lists the mistakes and warnings in the tab **Problems**. It checks the file that is open, the files that it imports and the scripts that import it. Select a problem to see the code around it, and use **Go to line** to open the place in the editor.

Changes in other tabs count too, also when they are not saved. Names that are not found but not marked are there as a note. **Refresh** checks everything again.

## Programs of several files

A file is checked together with the files that it imports and with the scripts that import it, so that it can use what they define. Those scripts are found in the folder of the file, in the one above it, in the other tabs and in the list of recent files. When a library is in a folder further away, open the main script that uses it once.

If several scripts import a library, a name is only marked when none of them defines it.

## The @hw comment

A comment in the main script, such as at the start of it, can tell what the script runs on:

```clj
; @hw Express
```

The platform is `ESC` or `Express`. It is used when no device is connected and no [simulated display](simulation.md#simulated-displays) is chosen. The Lisp Assistant writes code for it too, unless the request names another one.

## Scripts for both platforms

A script can find out what it runs on, for example with `(eq (sysinfo 'hw-type) 'hw-esc)`, and use functions that only one of the platforms has. Name both in the comment then:

```clj
; @hw ESC Express
```

The functions of both are then allowed everywhere in the program, also when a device is connected. The check does not find out which parts run on which of them.

## Firmware with extensions of its own

If the firmware has a hardware file that adds functions to LispBM, name that file in the comment. The path is relative to the script:

```clj
; @hw ../conf/hw_conf.c
```

The functions that this file and the local files that it includes add with `lbm_add_extension("name", ...)` are then known, without a check of their arguments. In most cases the platform can also be taken from the file. If not, it goes before the path:

```clj
; @hw Express ../conf/hw_conf.c
```

For more files, use one comment for each. When they are for different platforms, the script counts as one for both.
