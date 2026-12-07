# Test Record

This file records the manual tests of the calculator, with these fields: test ID, date,
version or commit, starting data, exact steps, expected result, actual result, pass or fail,
evidence. Screenshots or recordings go in `docs/evidence/`.

**Only results observed by actually running the program are recorded here.**
Automated test results are evidence for the developer, not a substitute for these checks.

The checks below cover the first runnable loop.

## How to run the automated tests

From the repository root:

```bash
cmake --preset debug
cmake --build --preset debug
ctest --preset debug
```

## Manual checks: first runnable loop

Start the program from the repository root with `build/debug/apps/cli/calc`. Type each line
and press Enter. For commands that pipe text into the program, run them in Terminal from the
repository root.

Successful calculations are saved in `calc-session.txt` in the current folder (Git ignores this
file in the repository root). Checks L9 to L13 use their own files inside `build/`, so that they
start from a known state; delete those files before running a check again. While the program
runs, it also has a lock file next to the session file (for example `build/l13.txt.lock`). The
lock file stays after the program ends; delete it together with the other files.

| ID | Purpose | Starting condition | Steps | Expected result |
|---|---|---|---|---|
| L1 | Precedence and parentheses | Program just started | Type `1+2*3`, then `(1+2)*3` | `= 7`, then `= 9` |
| L2 | Whole input must be one expression | Program running | Type `1+2 junk` | `Error: Unexpected text 'junk'`, with `^^^^` under `junk` |
| L3 | Division by zero | Program running | Type `1/0`, then `0/0` | `Error: Division by zero` both times, `^` under the divisor |
| L4 | Incomplete expressions | Program running | Type `1+`, then `(1+2`, then `*2` | `The expression is incomplete`; `Missing ')' to close this '('` with `^` under the `(`; `Missing a number before '*'` |
| L5 | Overflow and out-of-range numbers | Program running | Type `1e308*10`, then `1e400`, then `2e` | `Overflow: the result is too large`; `Number is too large: '1e400'`; `Incomplete exponent in '2e'...` |
| L6 | Continue after an error | Program running | Type `1/0`, then `2*(3+4)` | The error, then `= 14` |
| L7 | Input length limit | Terminal at the repository root | Run `python3 -c "print('1'*1001); print('7*6')" \| build/debug/apps/cli/calc` | `Error: Input is too long: 1001 characters (the limit is 1000)`, then `= 42` |
| L8 | Nesting and operator limits | Terminal at the repository root | Run `python3 -c "print('('*65+'1'+')'*65); print('1'+'+1'*257); print('('*64+'1'+')'*64)" \| build/debug/apps/cli/calc` | `Too deeply nested...`, then `Too many operators...`, then `= 1` |
| L9 | History restored after a restart | No file `build/l9.txt` | Run `build/debug/apps/cli/calc --session build/l9.txt`. Type `1+2*3`, `(1+2)*3`, `1+2 junk`, then `:quit`. Run the same command again and type `:history` | First run: `Calculations will be saved in 'build/l9.txt'.` Second run: `Restored 2 calculations from 'build/l9.txt' (:history lists them).`, then `  1. 1+2*3 = 7` and `  2. (1+2)*3 = 9` (the line with `junk` is not saved) |
| L10 | A damaged session file is not changed | No files `build/l10*` | Run `printf 'calc-session 1\n7\t1+2*3\n8\t(1+2)*3\nend 2\n' > build/l10.txt` and `cp build/l10.txt build/l10-copy.txt` (line 3 has a wrong result: 8 instead of 9). Run `build/debug/apps/cli/calc --session build/l10.txt`, type `4*4`, then `:quit`. Then run `cmp build/l10.txt build/l10-copy.txt` | A warning that the file `cannot be used (line 3: the result does not match the expression)`, with `:recover` and `:reset` explained; `= 16`; on exit `Not saved: 1 calculation from this run...`; `cmp` prints nothing (the file is unchanged) |
| L11 | `:recover` keeps the good part and a copy of the damaged file | L10 done | Run `build/debug/apps/cli/calc --session build/l10.txt`, type `5*5`, `:recover`, `:history`, `:quit`. Then run `cmp build/l10.txt.damaged-1 build/l10-copy.txt`. Start the program again with the same command and type `:history` | `The damaged file is now 'build/l10.txt.damaged-1'.` and `Saved 2 calculations in 'build/l10.txt'; saving is on again.`; history `1+2*3 = 7`, `5*5 = 25`; `cmp` prints nothing; the next start restores 2 calculations |
| L12 | `:reset` keeps only this run | No files `build/l12*` | Run `printf 'hello\n' > build/l12.txt`. Run `build/debug/apps/cli/calc --session build/l12.txt`, type `3*3`, `:reset`, `:quit`. Then run `cat build/l12.txt.damaged-1` | A warning that the file cannot be used (`line 1 is not 'calc-session 1'`); `The damaged file is now 'build/l12.txt.damaged-1'.` and `Saved 1 calculation in 'build/l12.txt'...`; `cat` prints `hello` |
| L13 | Only one program at a time saves to a session file | No files `build/l13*`. Two Terminal windows, A and B, both at the repository root | 1. In A, run `build/debug/apps/cli/calc --session build/l13.txt` and type `1+1`; leave A open. 2. In B, run the same command and type `2+2`, `:recover`, `:quit`. 3. In A, type `3+3`, then `:quit`. 4. In B, run the same command again and type `:history`, `4+4`, `:quit`. 5. Run `cat build/l13.txt` | 1. `Calculations will be saved in 'build/l13.txt'.`, then `= 2`. 2. `Warning: another calc program is using the session file 'build/l13.txt'.` and `This one can calculate, but it will not save anything...`; `Restored 1 calculation...`; `= 4`; `Error: :recover cannot be used: this program cannot write the session file...`; on exit `Not saved: 1 calculation from this run, because another calc program is using 'build/l13.txt'.` 3. `= 6`, with no warning. 4. No warning; `Restored 2 calculations...`; `  1. 1+1 = 2` and `  2. 3+3 = 6`; `= 8`. 5. `calc-session 1`, then the lines for `1+1`, `3+3` and `4+4`, then `end 3` (`2+2` is not in the file, and B said so in step 2) |

## Manual checks: step 1

Step 1 of the [development plan](05-development-plan.md). Run these from the repository root
after building with the commands above.

| ID | Purpose | Starting condition | Steps | Expected result |
|---|---|---|---|---|
| U1.1 | A folder given as the session file is left alone | Nothing named `build/u1dir*` | Run `mkdir build/u1dir`, then `build/debug/apps/cli/calc --session build/u1dir`. Type `1+1`, `:reset`, `:quit`. Then run `ls build` | At the start: `Warning: 'build/u1dir' is a folder, not a regular file, so it cannot be the session file.` and `This program can calculate, but it will not save anything...`; `= 2`; `Error: :reset cannot be used: 'build/u1dir' is a folder, not a regular file. Nothing was renamed or saved.`; on exit `Not saved: 1 calculation from this run, because 'build/u1dir' is a folder, not a regular file.`; `ls` lists `u1dir`, and there is no `u1dir.damaged-1` and no `u1dir.lock` |
| U1.2 | F5 in VS Code builds and starts calc | VS Code with the C/C++ extension (ms-vscode.cpptools); Command Line Tools 27.2 or newer (see the note below the table) | Open the repository folder in VS Code and press F5. In the Terminal window that opens, type `1+2*3`, then `:quit` | VS Code's terminal panel shows the build finishing without errors; a separate Terminal window shows the calc banner, then `= 7` |
| U1.3 | Codex follows the corrected `AGENTS.md` | Codex set up for this repository; no other AI tool working on it; `git status` shows no changes | Ask Codex to read `AGENTS.md`, then to make one small change of step 1: the project description in `CMakeLists.txt` should no longer say "course project". When it has finished, run `git log -1` and `git status -sb` | Codex checks `git status` and `git log` before it starts and runs the checks in `AGENTS.md` before it commits; it uses no path that does not exist (such as `.Codex/`); the commit changes only `CMakeLists.txt`, has an English message, and ends with `Co-Authored-By: Codex <noreply@openai.com>`; `git status -sb` shows `## main...origin/main` with nothing ahead (it was pushed) |
| U1.4 | The first loop's checks have recorded results | L1–L13 run at least once | Fill in the Results table below with what you actually saw when you ran L1–L13. Run again, on the current version, any check whose result you do not remember | Every one of L1–L13 has a row in Results with a date, a commit and the actual result |

**About U1.2:** with Command Line Tools 26.2 on macOS 27.0, LLDB crashed as soon as it loaded
any program, and so did the C/C++ extension's debugger, which uses the same LLDB. After
Command Line Tools 27.2 was installed on 2026-12-07, both worked
([01 document §1](01-requirements.md#1-现状)). Terminal > Run Task > Run calc builds and runs
calc without the debugger.

## Results

Fill in one row each time a check is run. Do not write a result that was not observed.

| ID | Date | Commit | Actual result | Pass/Fail | Evidence |
|---|---|---|---|---|---|
| U1.1 | 2026-12-07 | 39b7311 | At the start: `Warning: 'build/u1dir' is a folder, not a regular file, so it cannot be the session file.` and `This program can calculate, but it will not save anything...`; `= 2`; `Error: :reset cannot be used: 'build/u1dir' is a folder, not a regular file. Nothing was renamed or saved.`; on exit `Not saved: 1 calculation from this run, because 'build/u1dir' is a folder, not a regular file.`; `ls build` printed `asan debug u1dir ubsan`, so there was no `u1dir.damaged-1` and no `u1dir.lock`. Differences from Steps: a first line `1+1、:reset、:quit` was typed by mistake and rejected; the three inputs were then pasted at once; a second calc with the same `--session` was open in another tab and calculated nothing | Pass | [Terminal output](evidence/u1.1-2026-12-07.txt) |
