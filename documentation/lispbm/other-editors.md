---
title: LispBM in other editors
keywords: other editor, external editor, vs code, vscode, visual studio code, vscodium, neovim, nvim, vim, emacs, helix, sublime, language server, lsp, language server protocol, extension, plugin, port, 65103, command line, terminal, cli, script check, exit code, ai agent, @hw, hw_conf.c, hwconf, custom hardware, own hardware, custom firmware, lbm_add_extension, extensions, lispServer, lispCheck, lispDoc, lispRun
sources: vesc_tool lisptools/lispcheck.cpp hardware extensions, lisptools/lispserver.cpp initialize completion hover definition setPort, lisptools/lispcli.cpp check doc simulate, preferences.cpp lispServerBox, main.cpp showHelp
---

# LispBM in other editors

Other editors, such as VS Code and Neovim, can show the same mistakes and warnings as the LispBM editor of VESC Tool. They also get the documentation of functions, completion and the way to definitions. For that VESC Tool has a language server, which works with all editors that support the Language Server Protocol (LSP).

The code is checked as it is in the editor, also when it is not saved, together with the other files of the program.

## Two ways to connect

- The editor starts the server with the command `vesc_tool --lispServer`. It opens no window, and VESC Tool does not have to be running. If the editor does not find the command, use the full path of the program.
- The editor connects to VESC Tool while that is running. Turn on **Edit > Preferences > Language Server for Other Editors on Port**, and use the address `127.0.0.1` with the port that is shown there. The code is then checked for the device that is connected. Only programs on the same computer can connect.

## VS Code

VS Code needs an extension to use a language server. Generic LSP Client (`llllvvuu.llllvvuu-glspc`) can start any of them. Install it, and add this to the settings with the command Preferences: Open User Settings (JSON):

```json
"files.associations": { "*.lisp": "clojure", "*.lbm": "clojure" },
"glspc.languageId": "clojure",
"glspc.serverCommand": "vesc_tool",
"glspc.serverCommandArguments": ["--lispServer"]
```

VS Code does not know LispBM. With this it opens the files as Clojure, which is a Lisp too, so that they get colors. The extension handles one language server and cannot connect to a port.

## Neovim

Neovim 0.11 and later need no plugin. Add this to `init.lua`:

```lua
vim.filetype.add({ extension = { lbm = "lisp" } })
vim.lsp.config("lispbm", {
    cmd = { "vesc_tool", "--lispServer" },
    filetypes = { "lisp" },
})
vim.lsp.enable("lispbm")
vim.diagnostic.config({ virtual_text = true }) -- Shows the messages next to the code
```

K shows the documentation of the function at the cursor, Ctrl + ] goes to its definition and Ctrl + X Ctrl + O completes a name. To connect to VESC Tool while it is running, use this as `cmd`:

```lua
cmd = vim.lsp.rpc.connect("127.0.0.1", 65103)
```

## Platform and hardware

What is checked depends on what the code runs on. A comment in the main script tells that, for the LispBM editor of VESC Tool, for other editors and for the command line:

```clj
; @hw Express
```

The platform is `ESC` for motor controllers or `Express` for the VESC Express. A connected device goes before the comment. For a script that runs on both, name [both of them](checking.md#scripts-for-both-platforms), as in `; @hw ESC Express`.

Firmware can have a hardware file that adds functions to LispBM. That is a C file with lines such as `lbm_add_extension("lamp-set", ext_lamp_set)`. It is in the folder `bldc/hwconf` for motor controllers, in `vesc_express/main/hwconf` for the VESC Express, or in a repository of its own. Name it in the comment, with a path that is relative to the script:

```clj
; @hw ../conf/hw_conf.c
(lamp-set 1)
```

- The functions that the file adds are then known, and are there in the completion. Their arguments are not checked. Local files that it includes count too.
- The platform is taken from what the file includes. If that is not possible, it goes before the path, as in `; @hw Express ../conf/hw_conf.c`.
- For more files, use one comment for each.
- The other files of the program know the functions too, so the comment is only needed in the main script.

## Settings of the server

The other editor can send these settings, which LSP calls initialization options:

| Setting | Meaning |
|---|---|
| `platform` | `ESC` or `Express`, for scripts without the comment |
| `firmware` | The firmware version, such as `6.05`. Functions that it does not have are then marked. |
| `bytecode` | `false` to not show which functions are not compiled to bytecode |

For VS Code that is `"glspc.initializationOptions": { "platform": "Express" }` in the settings, and for Neovim `init_options = { platform = "Express" }` next to `cmd`.

## Command line

These commands are for scripts and for AI tools that write LispBM code. They open no window.

| Command | What it does |
|---|---|
| `vesc_tool --lispCheck main.lisp` | Lists the problems in all files of a program, one on each line. The exit code is 1 when there is an error. The platform and the firmware can follow the file, as in `main.lisp:Express:6.05`. |
| `vesc_tool --lispDoc "get-adc set-current"` | Prints the documentation of functions, or similar names for one that does not exist |
| `vesc_tool --lispRun "(+ 1 2)"` | Runs code in a simulation. It prints what the code prints, its result, and what it sends to the motor, the outputs or other devices. |
| `vesc_tool --lispRun "main.lisp:(my-function 1)"` | The same, with what a file defines |
| `vesc_tool --lispRun main.lisp` | Runs a whole file for a moment, while the throttle, the speed and other signals change |
