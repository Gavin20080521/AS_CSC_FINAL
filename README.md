# AS_CSC_FINAL: Calculator

A command-line calculator written in C++23. It started as an AS Computer Science final
project in November 2026; the goal now is simply a good calculator, built in stages toward a
TI-84-style graphing calculator (see `docs/03-roadmap.md`).

**Current state (2026-12-03): the first runnable loop.** The program reads arithmetic
expressions, evaluates them or explains what is wrong, and keeps going after an error.
Successful calculations are saved and restored the next time the program starts, a damaged
save file is never overwritten, and only one program at a time can save to a file. The next
steps are planned in `docs/05-development-plan.md`: a few fixes, a new save file format, a
fixed save location and line editing, then stage 1, a scientific home screen (powers, built-in
functions, angle modes, `Ans` and variables).

## Requirements

- macOS or Linux.
- A C++23 compiler. Tested on macOS 27 (arm64) with Apple clang 21 from Command Line Tools
  27.2, including the `asan` preset. With the older Command Line Tools 26.2 on macOS 27, the
  debugger crashed and AddressSanitizer programs hung. GitHub Actions also builds and tests
  the project on Ubuntu (GCC 15.2) and macOS (Apple clang 21), and runs AddressSanitizer and
  UBSan on Ubuntu; all three jobs passed for commit a856d67 on 2026-12-04.
- CMake 3.25 or newer.
- Network access the first time you configure: CMake downloads the Catch2 test framework
  (v3.16.1). To build only the program without network access, add `-DBUILD_TESTING=OFF` to
  the configure command.

## Build, test and run

From the repository root:

```bash
cmake --preset debug
cmake --build --preset debug
ctest --preset debug
build/debug/apps/cli/calc
```

The first three commands can also run as one: `cmake --workflow --preset debug`.
`cmake --workflow --preset asan` does the same with AddressSanitizer and UBSan.

Type an expression and press Enter. `:history` lists the saved calculations, `:help` lists
the commands, and `:quit` (or Ctrl-D) exits.

Example, with the input piped in from a file instead of typed:

```text
$ printf '1+2*3\n1+2 junk\n1/0\n(1+2)*3\n' | build/debug/apps/cli/calc
Calculator (first runnable loop). Type an expression such as (1+2)*3, or :help.
Calculations will be saved in 'calc-session.txt'.
= 7
Error: Unexpected text 'junk'
  1+2 junk
      ^^^^
Error: Division by zero
  1/0
    ^
= 9
```

The second line is different when `calc-session.txt` already exists: then the program says how
many calculations it restored.

With `--echo`, calc also prints each input line after a `> ` prompt, so that the output reads
like the same input typed in a terminal:

```text
$ printf '1+2*3\n1/0\n' | build/debug/apps/cli/calc --echo
Calculator (first runnable loop). Type an expression such as (1+2)*3, or :help.
Calculations will be saved in 'calc-session.txt'.
> 1+2*3
= 7
> 1/0
Error: Division by zero
  1/0
    ^
```

`ctest` runs the unit tests and the transcript tests: text files in `tests/transcripts/` that
show commands and what a terminal shows for them, checked by running them (see
`docs/tests.md`).

In VS Code, with the CodeLLDB extension (vadimcn.vscode-lldb) and the C/C++ extension
(ms-vscode.cpptools), which VS Code offers to install when it opens the folder:

- F5 builds with the debug preset and starts `calc` under CodeLLDB's debugger, in VS Code's
  terminal panel. On macOS, a "Developer Tools Access" window may first ask for your
  password: macOS asks before it lets a debugger control a program. F5 is checked by hand,
  as U1.2 in `docs/tests.md`.
- Terminal > Run Task > Run calc builds and runs `calc` in VS Code's terminal panel, without
  the debugger.
- Terminal > Run Build Task (Shift-Cmd-B) only builds. Terminal > Run Task > CMake: test
  (debug) builds and runs the tests.

## Saving and restoring

- After every successful calculation, the history is saved in `calc-session.txt` in the
  current folder. `--session FILE` chooses another file. Errors are not saved.
- When the program starts, it restores the history from that file; `:history` lists it.
- The file is plain text. Each line between the first and the last holds one calculation:
  the type of the line (`entry`), the result, the expression and a checksum, with a tab
  between them. The last line says how many lines there are between it and the first:

  ```text
  calc-session 2
  entry	7	1+2*3	742e6575
  entry	9	(1+2)*3	8fd75cdc
  end 2
  ```

- The checksum is the CRC-32 of the rest of its line. When the file is read, the checksum of
  every line and the number of lines are checked, so a damaged line and a file that was cut
  short are noticed; the expressions are not calculated again. The checksums find accidental
  damage, not deliberate edits. If anything is wrong, the program says what, leaves the file
  unchanged, and saves nothing until you type `:recover` (keep the calculations on the lines
  that passed the checks, plus the new ones) or `:reset` (keep only the new ones). Both first
  rename the damaged file to `calc-session.txt.damaged-1` (or the next unused number), so it
  is never overwritten.
- A file in the format used before 2026-12-08 (first line `calc-session 1`, without types and
  checksums) is still read; its expressions are checked by calculating them again. The next
  save writes the new format.
- If the session path is a folder, or anything else that is not a regular file, the program
  says so at the start and leaves it alone: it calculates but saves nothing, `:recover` and
  `:reset` are refused, and nothing is renamed or created next to it. To save, start the
  program again with `--session` and a file name.
- Only one calc program at a time can save to a session file. The first program to open the
  file locks `calc-session.txt.lock` next to it. A second program on the same file is warned at
  the start: it can still calculate, but it saves nothing and cannot use `:recover` or
  `:reset`, and on exit it says how many calculations were not saved. To save in it, quit the
  first program, then start the second one again. The lock is released when a program ends,
  even if it crashes. The `.lock` file stays; delete it only when no calc program is running.

## What the calculator accepts

- Numbers: `12`, `1.5`, `.5`, `1.`, and scientific notation such as `2.5e-3`. An `e` or `E`
  directly after a number always starts an exponent, so `2e` is an error.
- Operators `+ - * /`, parentheses, and unary minus (`-2`, `--2`, `2*-3`). `*` and `/` are
  done before `+` and `-`.
- Every multiplication needs `*`: `2(3+4)` and `2x` are errors.
- ASCII characters only.

## Limits

- At most 1000 characters in one line.
- At most 64 levels of parentheses and minus signs.
- At most 256 operators in one expression.
- At most 100 calculations in the history; the oldest is dropped. A session file larger than
  1 MiB is treated as damaged.
- Results are IEEE 754 doubles shown with up to 10 significant digits. Division by zero,
  overflow and numbers outside the range of a double are reported as errors.
- The save-file lock only stops other calc programs, not other programs such as text
  editors. It has not been tested on network drives. Opening the same file under another name
  (a symbolic or hard link) gets around it: the two names then become two separate files.

## Documentation

- `docs/tests.md`: how the program is checked (automated tests, including transcript tests
  that read like terminal sessions) and the record of the checks done by hand.
- `docs/01-requirements.md` to `docs/04-first-loop.md`: planning and design notes, in Chinese.
  The stages are in `docs/03-roadmap.md`.
- `docs/05-development-plan.md`: the next 20 steps, each with concrete goals and a user test,
  in Chinese.
- `docs/00-course-plan.md`: the original course requirements, kept as a record. They no longer
  shape the plan.

## Repository layout

```
libs/expr/     lexer, parser, syntax tree, evaluator, number formatting (library calc_expr)
libs/session/  history, session file, file lock, damaged-file recovery (library calc_session)
apps/cli/      the read-evaluate-print loop (library calc_repl) and the calc program
tests/         Catch2 unit tests; transcript tests (tests/transcripts/) and programs that
               run the real calc
docs/          planning notes, test record, small experiments
main.cpp       the original one-step calculator, kept for reference; not part of the build
```

## AI tools

The application code, the automated tests and the build configuration in this repository were
generated by AI tools: Claude Code (Anthropic), using the Claude Opus 5.5 model, and Codex
(OpenAI). The rules they follow are in `CLAUDE.md` (Claude Code) and `AGENTS.md` (Codex); only
one of them works on the repository at a time. The student defines what the product should do,
directs the AI in small tasks, and runs and checks the program. No external assets are used.
The test framework Catch2 (Boost Software License 1.0) is downloaded at build time and is not
part of this repository.
