---
title: LispBM bytecode
keywords: bytecode, byte code, compile, compiler, compiled, faster, speed, performance, slow script, optimize, no-compile, interpreted, not compiled
sources: vesc_tool codeloader.cpp lispCompile lispBytecodeSupported lispCompileOnUpload, lispbytecode.cpp, widgets/lispprogramdialog.cpp showBytecode, preferences.cpp compileLispBox
---

# LispBM bytecode

With **Edit > Preferences > Compile to Bytecode on Upload**, the function definitions of the code and its imports are compiled to bytecode, which runs faster. The firmware has to support it, otherwise the code is uploaded as it is.

## Which functions are compiled

The button with the checklist at the top of the LispBM page shows it in the tab **Bytecode**: the size of each function that was compiled, and the reason for each one that was not. Select a function to see its bytecode, or the part of the code that stopped the compilation. Functions that are not compiled still work and run as before.

## Keeping code interpreted

Put a comment line in the code:

- `;; no-compile` right before a definition, for that definition only
- `;; no-compile-file` anywhere in a file, for all definitions of that file
