---
title: LispBM Scripting overview
keywords: lispbm, lisp, script, scripting, program the controller, own code, custom code, editor, script editor, code editor, upload, stream, erase, read code, autorun, start on boot, console, repl, binding plot, variables, examples, recent files, file size, keyboard commands, keyboard shortcuts, hotkeys, keys, font size, autocomplete, auto-complete, documentation of a function, go to definition, rename, comment, indent
sources: vesc_tool pages/pagelisp.cpp createUploadMenu on_checkButton_clicked on_infoButton_clicked autoRunBox simulateBox replHelpButton docShortcut, QCodeEditor/src/internal/QCodeEditor.cpp runEmbeddedTriggered runWindowTriggered renameTriggered, widgets/scripteditor.cpp runPartTriggered
---

# LispBM Scripting

The page **VESC Dev Tools > LispBM Scripting** is an editor for LispBM scripts. LispBM is a small Lisp that runs on the motor controller or the VESC Express itself, with functions for reading sensors, controlling the motor, communicating over CAN, UART and I2C and much more. Scripts can also contain C code.

| Page | What it is about |
|---|---|
| [Running code in a simulation](simulation.md) | Trying an expression, a function or a whole display without a device |
| [Checking the code](checking.md) | Mistakes that are underlined while typing, and the list of all problems of a program |
| [Bytecode](bytecode.md) | Functions that are compiled on upload, so that they run faster |
| [C code in LispBM scripts](c-code.md) | Writing or pasting C, which is translated to LispBM |
| [LispBM in other editors](other-editors.md) | The check, documentation and completion in VS Code, Neovim and others, and on the command line |

## Uploading and running

| Button | What it does |
|---|---|
| Upload | Stores the code in flash with its imports, where it starts on every boot. With **AutoRun** it also runs right away. The arrow next to it chooses a [simulated display](simulation.md#simulated-displays) instead of the device. |
| Stream | Sends the code without storing it. That is faster for testing, but it does not work with imports. |
| Read | Reads the code back from the device |
| Erase | Removes the code from the device |
| Run and Stop | Start and stop the script on the device |

The buttons with only a symbol, to the right of Read, are for the code in the editor:

| Symbol | What it does |
|---|---|
| i | Shows the size of the code with its imports, also as bytecode |
| Checklist | Lists the [mistakes and warnings](checking.md#all-problems-of-a-program) in all files of the program, and shows its [bytecode](bytecode.md) |
| Wand | Shows the assistant, which writes and explains code with a language model |
| Document | Shows the documentation for the symbol at the cursor, as F1 does |
| Question mark | Opens this page |

## Console and plots

These are the tabs below the editor:

- The **Console** shows what the script prints. In the line below it, the REPL runs what is typed on the device, or in the simulation with **Simulate** checked. It suggests symbols and shows their documentation as the editor does, with what the open file defines. The button at the end of that line prints the available commands.
- The **Binding Plot** reads and plots the global variables of the running script, and the [Experiment Plot](../data-analysis/experiment-plot.md) shows what the script sends with `plot-send-points`.
- **Recent** and **Examples** open files that were used before and example scripts.

## Finding and changing names

While typing, the editor suggests symbols with their documentation. The suggestions, F1 and going to a definition also know what the [other files of the program](checking.md#programs-of-several-files) define. The comments above a definition are its documentation.

## Keyboard commands

| Keys | What they do |
|---|---|
| Ctrl + Enter | Run the expression, function or selection at the cursor in a [simulation](simulation.md) |
| Ctrl + R | Run the selected block in the REPL |
| Ctrl + E | Upload, and run with AutoRun |
| Ctrl + W | Stream |
| Ctrl + Q | Stop the script |
| Ctrl + D | Clear the console |
| Ctrl + S | Save the file |
| Ctrl + F | Search and replace |
| Ctrl + Space | Show suggestions |
| F1 | Show the documentation of the symbol, also in the REPL |
| F2 or Ctrl + click | Go to the definition of the symbol |
| Shift + F2 | Rename the symbol in the file |
| Alt + Left or Right | Go back or forward |
| Ctrl + I | Indent the selected lines |
| Ctrl + / or Ctrl + # | Turn the line or selection into a comment, or back |
| Ctrl + Shift + D | Duplicate the line |
| Ctrl + + or - | Larger or smaller text |

## More about LispBM

The functions of the firmware are described in the [LispBM reference](https://github.com/vedderb/bldc/blob/master/lispBM/README.md), which F1 and the suggestions show too. The channel lisp-and-qml-scripting on the unofficial [VESC Discord server](https://discord.gg/JgvV5NwYts) is a place for questions.
