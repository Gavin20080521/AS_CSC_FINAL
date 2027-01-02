# Test Record

How the calculator is checked, and the record of the checks that a person does by hand.

Since 2026-12-08, every check that can be judged from what `calc` prints and what it does to
files is automated. A person does only the checks that need one: a TI-84 (a real one or an
emulator), VS Code or Codex, looking at a graph, how the program feels to use, a classmate's
trial. Each step of the [development plan](05-development-plan.md) says which checks are
which (the 谁做 column of its 验收 table).

## Automated checks

From the repository root:

```bash
cmake --preset debug
cmake --build --preset debug
ctest --preset debug
```

Or all three as one command: `cmake --workflow --preset debug`. With `--parallel 8`, `ctest`
runs the tests at the same time, which takes about half as long.
`cmake --workflow --preset asan` does the same with AddressSanitizer and UBSan.

GitHub Actions runs the same tests on every push: on Ubuntu and macOS, and on Ubuntu also
with AddressSanitizer and UBSan.

In a debug build, the standard library checks how it is used: taking the first number of an empty
vector, or the value of an empty `optional`, ends the program with a message. GCC 15 does that by
itself, and on a Mac [CMakeLists.txt](../CMakeLists.txt) asks for it (`_LIBCPP_HARDENING_MODE`). A
release build does not check, and can go on with whatever is in memory there.

Tests with random lines, keys or numbers use the same ones each time, but the standard libraries of
macOS and Linux make different ones. `CALC_TEST_SEED=5` adds 5 to the seeds
([seed.hpp](../tests/seed.hpp)), and any other number has to pass too:

```bash
CALC_TEST_SEED=5 build/debug/tests/calc_tests "Typed: any keys in any order"
```

After a change to how lines are read or typed, try some 50 of them. The tests with random lines and
tables (`"Sheet: whatever*,List: whatever*,Table: whatever*"`) do not know what is right, only what
a line of each kind has to have, and that its copy and its derivative are read again. That still
finds much: faults that come from two lines or columns together, which nobody thinks of.

On a Mac, `ctest` also runs `mac_app.1` to `mac_app.9`: the Mac app's own check (`Calc
--self-test`, in [SelfTest.swift](../apps/mac/Sources/SelfTest.swift)) in nine shares,
so that they can run at the same time (`ctest --preset debug -j 14` takes about 40
seconds: these tests mostly wait). It opens the app's window without showing it and
works it with key, mouse and trackpad events: typing in formulas and the keys of the
sheet, the keypad, the names that are offered while typing, functions in functions, both
angle modes and the hints about them, sliders with their ends, steps and ▶, tables and what
is pasted into them, points and scatter plots, fits and the list of formulas to choose from,
distributions with their curves, bars and shaded probabilities, lists, statistics,
histograms and box plots, complex numbers, systems of equations, matrices, undo, the graph's
dragging, zooming and pointer, hiding curves, messages with the part of a line that is wrong,
what other programs get of a line, a table and the graph, the names of the axes, printed pages,
several sheets and the list of them, the examples of the Help window typed key by key, the small window of
Quick Calc, saving and reopening, a sheet that cannot be saved, or that ends the app each time it is opened,
hundreds of random keys and clicks, and the layout of long lines and narrow windows, 1180 checks
in all on 2027-01-02. One part starts a copy of the whole app, which nobody sees, and uses its menus
and their shortcuts.
`Calc --self-test undo` runs one part of them.

Whether the small window gets the keyboard while another app is in front can be tested only with real
keys, which would disturb whoever uses the Mac. So that is a job of GitHub Actions of its own, "Quick
Calc over other apps": `Calc --self-test-keys` presses Control-Option-C over TextEdit, types,
copies and pastes, clicks on √x in the menu bar, and does the same over a window in full screen.
Then it opens Calc again: as Finder does, as a second program, and after a new version was installed.
It also opens the panel for printing.

The app's system log is printed too, and SwiftUI's warnings about the window, such as "Cycle
detected", fail the test. How the app feels to use (the trackpad, the look, a Chinese input
method) is for a person.

The tests must run with the computer awake. If it sleeps while they run (for example, when
the lid of a laptop is closed), a test that waits for calc can fail: its time limit goes on
counting during sleep. This happened to `line_editing` twice on 2026-12-12; the sleep log
(`pmset -g log`) showed sleeps that started when those runs did and lasted as long. Run the
tests again with the computer awake.

### Transcript tests

A transcript test is a text file in `tests/transcripts/` that shows a few commands and
everything a terminal shows for them, as if they had been typed by hand. CTest runs one test
per file, named `transcript.<file name>`: it runs the commands and checks that they print
exactly what the file shows. To see how the program behaves in a check, read the file.

```text
# L1: precedence and parentheses. * and / are done before + and -.
$ calc
Calculator. Type an expression such as (1+2)*3, or :help.
Calculations will be saved in '~/.local/share/calc/session.txt'.
> 1+2*3
= 7
> (1+2)*3
= 9
```

- Lines that start with `#` before the first command describe the test.
- A line that starts with `$ ` is a command for `/bin/sh`. In it, `calc` is the program that
  was just built, `build/debug/apps/cli/calc`.
- The lines that start with `> ` after a command that starts with `calc` (or with
  `cd FOLDER && calc`, to run calc in another folder) are typed into calc. They appear where
  calc reads them, because the test runs calc with `--echo`.
- Every other line is what the commands print, standard output and standard error together,
  as a terminal shows them. When a command exits with a status other than 0, the line
  `[exit status N]` follows its output.
- Spaces at the end of a line do not count.
- Each file runs in a new, empty folder, which is also `HOME`, so the commands never touch
  your own files. Paths are relative to that folder. `XDG_DATA_HOME` is unset, so calc's
  default session file is `.local/share/calc/session.txt` in that folder, which calc writes
  as `~/.local/share/calc/session.txt`. `LC_ALL=C` makes commands such as `ls` behave the
  same on macOS and Linux.

When a transcript test fails, it prints the transcript with `-` before each line that was
expected but not printed and `+` before each line that was printed instead, and keeps all
that was printed in `build/debug/tests/transcripts/<file name>/actual.txt`. If the new output
is what the program should print now (for example, a message was reworded on purpose),
update the files with

```bash
CALC_UPDATE_TRANSCRIPTS=1 ctest --preset debug -R transcript
```

and read the change with `git diff` before committing it.

### Checks with an ID

Checks L1–L13 of the first loop were done by hand until 2026-12-07; their steps are in this
file at commit 2bc522d. Now they are automated, like the checks of the development plan that
are marked 自动 (UN.1, UN.2, ... for step N):

| ID | Purpose | Checked by |
|---|---|---|
| L1 | Precedence and parentheses | [l1-precedence.txt](../tests/transcripts/l1-precedence.txt) |
| L2 | Whole input must be one expression | [l2-unexpected-text.txt](../tests/transcripts/l2-unexpected-text.txt) |
| L3 | Division by zero | [l3-division-by-zero.txt](../tests/transcripts/l3-division-by-zero.txt) |
| L4 | Incomplete expressions. Since step 13 a `(` left open is closed, so `(1+2` is 3 and `(1+` is shown as `(1+)` | [l4-incomplete.txt](../tests/transcripts/l4-incomplete.txt) |
| L5 | Overflow and out-of-range numbers | [l5-overflow.txt](../tests/transcripts/l5-overflow.txt) |
| L6 | Continue after an error | [l6-continue-after-error.txt](../tests/transcripts/l6-continue-after-error.txt) |
| L7 | Input length limit | [l7-input-length.txt](../tests/transcripts/l7-input-length.txt) |
| L8 | Nesting and operator limits | [l8-nesting-and-operators.txt](../tests/transcripts/l8-nesting-and-operators.txt) |
| L9 | History restored after a restart | [l9-history-restored.txt](../tests/transcripts/l9-history-restored.txt) |
| L10 | A damaged session file is not changed | [l10-damaged-file-unchanged.txt](../tests/transcripts/l10-damaged-file-unchanged.txt) |
| L11 | `:recover` keeps the good part and a copy of the damaged file | [l11-recover.txt](../tests/transcripts/l11-recover.txt) |
| L12 | `:reset` keeps only this run | [l12-reset.txt](../tests/transcripts/l12-reset.txt) |
| L13 | Only one program at a time saves to a session file | The `two_programs` test ([two_programs.cpp](../tests/two_programs.cpp)): two calc programs use one session file at the same time, as in two Terminal windows. A transcript cannot show this, because its commands run one after another |
| U1.1 | A folder given as the session file is left alone | [u1.1-folder-session.txt](../tests/transcripts/u1.1-folder-session.txt) |
| U2.1 | A session file in the old format, version 1, is still read; the next save writes version 2 | [u2.1-version-1-file.txt](../tests/transcripts/u2.1-version-1-file.txt) |
| U2.2 | A session file that was cut short is noticed and not changed | [u2.2-cut-file-unchanged.txt](../tests/transcripts/u2.2-cut-file-unchanged.txt) |
| U2.3 | `:recover` keeps the whole lines of a file that was cut short | [u2.3-recover-cut-file.txt](../tests/transcripts/u2.3-recover-cut-file.txt) |
| U2.4 | A changed digit is found by its line's checksum; `:recover` keeps the other lines | [u2.4-changed-result.txt](../tests/transcripts/u2.4-changed-result.txt) |
| U3.2 | One session file for each user, in `~/.local/share/calc`, whichever folder calc runs in | [u3.2-same-file-in-every-folder.txt](../tests/transcripts/u3.2-same-file-in-every-folder.txt) |
| U3.3 | `--session` still chooses another file | [u3.3-session-option.txt](../tests/transcripts/u3.3-session-option.txt) |
| U3.4 | An old `calc-session.txt` is not moved and can still be used; the README's two commands move it | [u3.4-old-session-file.txt](../tests/transcripts/u3.4-old-session-file.txt) |
| U4.1 | Up brings back the last line; Left moves the cursor onto a character, which is then replaced | The `line_editing` test ([line_editing_test.cpp](../tests/line_editing_test.cpp)): runs calc in a pseudo-terminal, sends the bytes that a terminal sends for each key, and checks the screen |
| U4.2 | End goes to the end of a recalled line (the test presses Left 3 times first), where the rest is added. Since step 13 a missing `)` is added anyway, so the test types `2*(3+` (an error), then adds `4)` and gets `= 14` | The `line_editing` test |
| U4.3 | After a restart, Up shows the calculations of the last run, newest first | The `line_editing` test |
| U4.4 | Ctrl-C drops the line and calc goes on; Ctrl-D on an empty line exits; the terminal's settings are then as before calc started, and it echoes what is typed | The `line_editing` test |
| U4.5 | A line wider than the window (60 `1+` and a `1`, at 80 columns): the cursor is in the right place after every key; deleting a `+1` in the middle gives `= 60` | The `line_editing` test |
| U4.6 | Input from a pipe works as before: no prompt and no escape sequences | [u4.6-piped-input.txt](../tests/transcripts/u4.6-piped-input.txt); the `line_editing` test runs it again with the output going to a terminal |
| U5.1 | `^` is done before unary minus and from the right: `2^3^2` = 512, `-2^2` = -4, `2^-3` = 0.125, `(-2)^3` = -8 | [u5.1-powers.txt](../tests/transcripts/u5.1-powers.txt); the unit tests also print the trees fully parenthesized, such as `(2 ^ (3 ^ 2))` |
| U5.3 | calc's part: a negative number to a power that is not a whole number is a domain error that marks the whole power; `(-8)^(2/2)` = -8 | [u5.3-negative-base.txt](../tests/transcripts/u5.3-negative-base.txt) |
| U5.4 | `0^-1` is a division by zero, `0^0` = 1, `10^400` overflows, `10^-400` = 0 | [u5.4-zero-overflow-underflow.txt](../tests/transcripts/u5.4-zero-overflow-underflow.txt) |
| U5.5 | Calculations with `^` are restored after a restart | [u5.5-history-with-powers.txt](../tests/transcripts/u5.5-history-with-powers.txt) |
| U6.1 | The functions and constants: `sqrt(16)` = 4, `cbrt(-8)` = -2, `root(81, 4)` = 3, `abs(-3.5)` = 3.5, `ln(e)` = 1, `log(1000)` = 3, `exp(1)` = 2.718281828, `pi` = 3.141592654 | [u6.1-functions-and-constants.txt](../tests/transcripts/u6.1-functions-and-constants.txt); the unit tests also check that a root that is a whole number is exact, such as `root(1e6, 6)` = 10 |
| U6.3 | A value outside a function's domain is an error that says why and marks the part that is wrong: `sqrt(-1)`, `ln(0)`, `log(-1)`, `root(-16, 4)` (the whole call), `root(8, 2.5)` | [u6.3-domain-errors.txt](../tests/transcripts/u6.3-domain-errors.txt) |
| U6.4 | `PI` is an unknown name and the message suggests `pi`; `sqrt(1, 2)` has too many arguments and `sqrt()` too few; `2e` is an incomplete exponent and the message says to write `2*e`; `2*e` = 5.436563657 | [u6.4-names-and-arguments.txt](../tests/transcripts/u6.4-names-and-arguments.txt) |
| U6.5 | The error for `(-8)^(1/3)` suggests `cbrt(-8)` or `root(-8, 3)`, and both give -2 | [u6.5-negative-base-hint.txt](../tests/transcripts/u6.5-negative-base-hint.txt) |
| U7.1 | A new session starts in radians: `:mode` shows RAD, and `sin(pi/6)` = 0.5 | [u7.1-default-radians.txt](../tests/transcripts/u7.1-default-radians.txt) |
| U7.2 | In degrees, `sin(30)` = 0.5, `cos(90)` = 0, `sin(180)` = 0, `tan(45)` = 1 and `asin(1)` = 90, and `sin(30)`, `tan(45)` and `asin(0.5)` are exact | [u7.2-degrees.txt](../tests/transcripts/u7.2-degrees.txt); the unit tests in [trig_tests.cpp](../tests/trig_tests.cpp) also check every multiple of 15 degrees from -720 to 720 and the accuracy near 90 degrees |
| U7.3 | `tan(90)` in degrees, `tan(pi/2)` in radians, `asin(2)` and `acos(-1.5)` are domain errors that mark the argument | [u7.3-trig-domain-errors.txt](../tests/transcripts/u7.3-trig-domain-errors.txt) |
| U7.4 | calc's part: in radians, `sin(pi)`, `cos(pi/2)`, `sin(1000*pi)`, `cos(3*pi/2)` and `tan(pi)` are 0, while `sin(3.14159265358979)` keeps its small value | [u7.4-multiples-of-pi.txt](../tests/transcripts/u7.4-multiples-of-pi.txt); the unit tests also check every `n*pi` and `n*pi/2` up to 10^6, that no whole number up to 10^6, no number with one decimal up to 10^5 and no number with two decimals up to 10^4 is changed, and the limit at 10^6 |
| U7.5 | The angle mode is saved at once and restored after a restart; `sin(30) = 0.5` from degrees stays in the history in radians, and the file is not judged damaged; only degrees adds a mode line to the file | [u7.5-mode-saved.txt](../tests/transcripts/u7.5-mode-saved.txt); the unit tests also check the mode line of a damaged file, a mode that cannot be saved, and the message at the end |
| U8.1 | `Ans` is the last result: `3*4`, `Ans+1`, `*2` and `-2` give 12, 13, 26 and -2. A line that starts with `+`, `*`, `/` or `^` goes on from `Ans`, and `:history` shows it with `Ans` in front; `*` alone is reported as the incomplete `Ans*`; after `2/3`, `Ans*3` is exactly 2 | [u8.1-ans.txt](../tests/transcripts/u8.1-ans.txt); the unit tests also check a line that starts with spaces, that an error does not change `Ans`, and that the `Ans` in front counts toward the length limit |
| U8.3 | After a restart, `Ans` is the last result of the run before | [u8.3-ans-restored.txt](../tests/transcripts/u8.3-ans-restored.txt); the unit tests also check that every bit of `Ans` comes back, and that `Ans` starts again from 0 while the session file is damaged |
| U8.4 | In a new session `Ans` is 0; `ans` and `ANS` are unknown names, and the message suggests `Ans` | [u8.4-ans-new-session.txt](../tests/transcripts/u8.4-ans-new-session.txt) |
| U8.5 | In a terminal, `*` typed on an empty line shows `Ans*` at once, `-` stays `-`, and Up brings back `Ans*2` | The `line_editing` test (run 9); the unit tests in [line_editor_tests.cpp](../tests/line_editor_tests.cpp) also check `+`, `/` and `^`, a line with a space in it, and a line that was emptied |
| U9.1 | Variables: `5->A`, `A^2`, `2->B`, `A*B` and `Ans` give 5, 25, 2, 10 and 10. `1+2->C` stores 3, `A+1->A` uses the old value of A, `A` and `a` are two variables, and after `2/3->x`, `x*3` is exactly 2; `:vars` lists A to Z, then a to z, and `:history` keeps each store | [u9.1-variables.txt](../tests/transcripts/u9.1-variables.txt); the unit tests also check which names can be variables, and that the history and `Ans` change with a store as with any calculation |
| U9.2 | `3->pi` cannot store into `pi`, `1/0->A` is a division by zero and leaves A at 5, and `C`, never stored, is an unknown name. `3->e`, `3->Ans`, `3->sqrt`, a missing or wrong variable after `->`, anything after `->A`, `->` inside parentheses and `5- >A` are errors with the right mark, `a` suggests `A`, and afterwards `:vars` and `:history` are unchanged | [u9.2-store-errors.txt](../tests/transcripts/u9.2-store-errors.txt); the unit tests also check `->` inside a function call, `2x` before and after `x` has a value, and that an error changes no variable, the history or `Ans` |
| U9.3 | After a restart, `A` is 5 and `:vars` lists A and B; the session file has one `var` line for each, and `1/3->B` comes back exactly: `B*3` is 1 | [u9.3-variables-restored.txt](../tests/transcripts/u9.3-variables-restored.txt); the unit tests also check every kind of damaged `var` line, that a damaged file's variables wait for `:recover` (where this run's values win), and that `:reset` keeps only this run's |
| U9.5 | A line that starts with `->` stores `Ans`: after `3*4`, `->A` stores 12 and `:history` shows `Ans->A`; `-2->B` stores -2. In a terminal, `-` typed on an empty line stays `-`, and `>` typed right after it shows `Ans->` at once | [u9.5-store-ans.txt](../tests/transcripts/u9.5-store-ans.txt) and the `line_editing` test (run 10); the unit tests in [line_editor_tests.cpp](../tests/line_editor_tests.cpp) also check `-2->A`, `--`, a space first, and the cursor moved before the `-` |
| U10.1 | The display modes: in SCI, `1234.5678` is `1.2345678e3`; in ENG, `12345` is `12.345e3`; in NORMAL FIX 2, `1/3` and `2/3` are `0.33` and `0.67`. Each `:mode` change shows 12345.678 in the new mode. Also: an exact half rounds away from zero on the shortest decimal (choice A1: in FIX 2 `1.005` is `1.01` and `0.125` is `0.13`; in FIX 0 `2.5` is `3` and `-2.5` is `-3`), rounding up can add a digit (`99.996` is `100.00`), `-0.001` is `0.00` with no sign, NORMAL changes to scientific notation below 0.0001 (`0.00002` is `2.00e-5`), FIX 9 shows at most 10 digits, zero is `0.000000000` in SCI FIX 9 and `0` in FLOAT, `:mode` lists both modes, and `:mode fix 10` and `:mode SCI` are errors | [u10.1-display-modes.txt](../tests/transcripts/u10.1-display-modes.txt); the unit tests in [display_tests.cpp](../tests/display_tests.cpp) also check 24 numbers in 8 modes, carries in ENG, the limits of NORMAL, `DBL_MAX` and subnormal numbers, and compare FLOAT (200,000 fixed random numbers) and FIX 2 (100,000) with `printf`: they agree except where A1 means to differ |
| U10.3 | The display mode changes only what is shown: in FIX 2, `:history` and `:vars` show 2 decimals and `Ans*3` after `2/3` is `2.00`; back in FLOAT, `:history` shows `0.3333333333` again and `Ans*3` as `2`; in ENG, `:history` shows `333.3333333e-3`; the session file keeps every digit | [u10.3-history-in-modes.txt](../tests/transcripts/u10.3-history-in-modes.txt); the unit tests also check that `Session` calculates with the exact value in every mode |
| U10.4 | The display mode is saved at once and restored: after `:mode sci`, a restart says `Display mode: SCI FLOAT`, and `:mode` shows SCI. The file gets a `notation` and a `decimals` line after the angle line, only when they are not NORMAL and FLOAT, so going back to NORMAL FLOAT and RAD leaves the file as it would be without the modes | [u10.4-display-mode-saved.txt](../tests/transcripts/u10.4-display-mode-saved.txt); the unit tests also check every kind of wrong `notation` or `decimals` line, that a damaged file keeps its display mode, and that a display mode that could not be saved is reported at the end |
| U11.1 | Fractions: `0.75 >Frac`, `1/3+1/6 >Frac`, `0.1+0.2 >Frac`, `-1.25 >Frac` and `2 >Frac` give `3/4`, `1/2`, `3/10`, `-5/4` and `2`. Also: `>Frac` alone on a line shows `Ans` as a fraction, `1/3->A>Frac` stores the number in A and shows `1/3`, a fraction looks the same in FIX 2 while `pi >Frac` there is `3.14`, `:history` shows the lines that end with `>Frac` as fractions, and `0.75>frac` (which suggests `>Frac`), `0.75> Frac`, `(0.75>Frac)` and `0.75>Frac->A` are errors with the right mark | [u11.1-fractions.txt](../tests/transcripts/u11.1-fractions.txt); the unit tests in [fraction_tests.cpp](../tests/fraction_tests.cpp) also compare the search with trying every denominator from 1 to 9999 (on about 9,000 values), check that 100,000 random fractions a few rounding errors away are all found, and check signs, whole numbers and lowest terms; [expr_tests.cpp](../tests/expr_tests.cpp) checks where `>Frac` can and cannot be written; the `line_editing` test (run 11) checks that `>` typed on an empty line in a terminal shows `Ans>` at once |
| U11.2 | calc's part: the limits of choices A1 and B1. `1/97 >Frac`, `1/997 >Frac` and `1/9973 >Frac` are fractions, `1/10007 >Frac` is `9.993004897e-5` and `pi >Frac` is `3.141592654`. Also: `1/9999` is a fraction but `1/10000` shows `0.0001`, `0.1234` is `617/5000`, `999999` is a whole number with 6 digits but `1000000/3` shows `333333.3333`, and `sqrt(2)`, `pi*86` and `1/3+100-100` show decimals | [u11.2-fraction-limits.txt](../tests/transcripts/u11.2-fraction-limits.txt); the unit tests also check each limit from both sides, results 0.9e-14 and 1.1e-14 of their size away from a fraction, the largest and smallest doubles, infinity and NaN |
| U11.3 | `>Frac` changes only how a result is shown: after `0.75 >Frac`, `Ans*4` is 3; the session file keeps the line with `>Frac` and the number 0.75, in the same format as before step 11; after a restart, `:history` shows `3/4` again | [u11.3-ans-keeps-number.txt](../tests/transcripts/u11.3-ans-keeps-number.txt); the unit tests also check that `Session` marks only that calculation, that an error is not marked, and that `->A>Frac` stores the number |
| U12.2 | Where the `*` is left out, it is done like a written `*`, at the same level as `*` and `/` and from the left, as on a TI-84 (choice A): with 2 in X, `1/2X` is 1, `6/2(1+2)` is 9, `2^3(2)` is 16, `(1+2)3` is 9 and `X(3)` is 6. Also: `1/2pi` is `1.570796327` and `1/(2pi)` is `0.1591549431` | [u12.2-like-a-ti84.txt](../tests/transcripts/u12.2-like-a-ti84.txt); the unit tests also check the syntax tree of each (`1/2X` is `((1 / 2) * X)`), every place where the `*` can or cannot be left out, spaces, `->` and `>Frac` on such a line, and that a left-out `*` counts as one of the 256 operators |
| U12.3 | R4 still comes first: `2pi` is `6.283185307` and `2e3` is `2000`, but `2e` is an incomplete exponent, and `2 3` is an error. Also: `2 e`, with a space, is 2 times e; `2exp(1)` and `2E` are incomplete exponents whose messages say to write `2*exp(...)` and `2*E`, and `2 exp(1)` works; with 5 in A, `2A` is 10 but `A2` is an error | [u12.3-exponent-first.txt](../tests/transcripts/u12.3-exponent-first.txt) |
| U13.1 | A `)` left out at the end is added: `2*(3+4` is 14, `sqrt(16` is 4, and `:history` shows `2*(3+4)` and `sqrt(16)`; `(1+2))`, with a `)` too many, is an error. Also: the `)` go before `->` and `>Frac` (`2(3+4->A` stores 14, `(1/3>Frac` is `1/3`), `(1->A)` is still an error, and `(1+` is shown as `(1+)` with the mark under the added `)` | [u13.1-close-parentheses.txt](../tests/transcripts/u13.1-close-parentheses.txt); the unit tests also check every case that is or is not closed, that the added `)` count toward the limit of 1000 bytes, and that `Session` keeps the closed line in the history and the session file |
| U13.3 | calc's part: `2π` is `6.283185307`, `√(16)` is `4`, `9÷3` is `3`, `2×3` is `6` and `5→A` is `5`. Also: `A−7`, `0.75►Frac`, `×2` (which is `Ans×2`), and the errors of `√16` and `5→`, which quote the symbol; `:history` keeps the symbols as they were typed | [u13.3-symbols.txt](../tests/transcripts/u13.3-symbols.txt); the `line_editing` test (run 12) types the bytes of `2π`, `√(16)` and `9÷3` in a pseudo-terminal; the unit tests check the value, syntax tree and errors of each symbol, and that `exπ` is `e*x*π` |
| U13.4 | Left moves over a whole `π`, and Backspace deletes it whole | The unit tests in [line_editor_tests.cpp](../tests/line_editor_tests.cpp), for all 7 symbols, with Left, Right, Backspace and Delete; the `line_editing` test (run 12) with `2π+5` in a pseudo-terminal |
| U13.5 | Any other character that is not ASCII is an error, with the mark right under it: `2☃3`, and `☃` after `π`, which takes 2 bytes but 1 column. Also: a full-width `（` takes 2 columns, gets `^^`, and the message says to write `(` | [u13.5-other-characters.txt](../tests/transcripts/u13.5-other-characters.txt); the unit tests also check Chinese characters, `·`, `–`, `²`, other full-width characters, bytes that are not UTF-8, and C1 control characters |
| U14.1 | calc's side of the [comparison with a TI-84](#comparison-with-a-ti-84-u141): 116 entries that cover every feature of stage 1 | [u14.1-ti84-comparison.txt](../tests/transcripts/u14.1-ti84-comparison.txt) |
| U14.2 | Every task of the classmate's trial can be done in calc, and the answers given to the observer are right. The trial itself needs a person (Step 14 below) | [u14.2-trial-tasks.txt](../tests/transcripts/u14.2-trial-tasks.txt) |
| U15.1 | Functions: after `Y1=x^2-2`, `Y1(2)`, `Y1(-3)` and `Y1(3)` are 2, 7 and 7, and `Y2=2Y1` means 2 times Y1(x), so `Y2(3)` is 14. Also: with 5 in `x`, `Y1(x+1)` is 34 and `x` is still 5; `Y1(Y1(3))` is 47; `Y7=A*x` uses the A of the moment (6 with 3 in A, 8 with 4); `y1 = X^2 - 2` is the same function; a missing `)` is added; `Y3=` deletes Y3; `:funcs` lists Y1 to Y9, then Y0; a definition changes neither `Ans` nor `:history` | [u15.1-functions.txt](../tests/transcripts/u15.1-functions.txt); the unit tests in [functions_tests.cpp](../tests/functions_tests.cpp) also check which lines are definitions, the syntax tree of many texts, and that a function takes the angle mode, `Ans` and the other functions of the moment when it is used |
| U15.2 | Mistakes with functions: `Y3=x^^2` marks the place and changes nothing; `Y4=Y4(x)+1`, and Y5 and Y6 that use each other, are reported when they are used, not calculated without end; with `Y3=1/x`, `Y3(0)` is a division by zero `in Y3 with x = 0`, marked in the definition, also when Y2 uses Y3. Also: a mistake in the argument is marked in the line; `Y3` alone, `Y3()`, `Y3(1, 2)`, `Y8(1)` and `Y8=` with no Y8, `Y10=x`, `Sin(x)` and `->` in a function, `5->Y7`, `A=5` and `Y1(x)=x^2` are errors that say why; names without a value are listed in a note | [u15.2-function-errors.txt](../tests/transcripts/u15.2-function-errors.txt); the unit tests also check the limits of 10000 uses and 1000 levels exactly, a circle of three functions, and that FIX does not round the x in a message |
| U15.3 | Functions are saved at once, one `func` line each, after the variables and before the calculations, and come back after a restart, and so does a change: with a new Y1, `Y2(3)` is 6 and no longer 14 | [u15.3-functions-restored.txt](../tests/transcripts/u15.3-functions-restored.txt); the unit tests also check 7 kinds of wrong `func` lines, that a damaged file's functions wait for `:recover` (where this run's win), and the message at the end about functions that are not saved |
| U15.4 | calc's side of the [comparison of functions with a TI-84](#functions-on-a-ti-84-u154): 17 entries | [u15.4-ti84-functions.txt](../tests/transcripts/u15.4-ti84-functions.txt) |
| U16.1 | Tables: after `Y1=x^2-2`, `:table Y1 from -2 to 2 step 0.5` has 9 rows, with 2 for x = -2, -2 for 0 and 0.25 for 1.5. Also: two functions, `from 2 to -2`, `:table` alone (all functions, 11 rows from 0), `from 0 to 2pi step pi/6`, where sin(x) is 0 at pi; FIX 3 rounds the values but not x; a table changes neither `Ans` nor `:history` | [u16.1-table.txt](../tests/transcripts/u16.1-table.txt); the unit tests in [repl_tests.cpp](../tests/repl_tests.cpp) also check each part that can be left out, SCI, degrees, expressions with variables and `Ans`, and a table that is too wide for one |
| U16.2 | With `Y2=1/x`, `:table Y2 from -1 to 1 step 0.5` shows ERROR for x = 0 only, and why below the table; the other cells are -1, -2, 2 and 1. Also: two reasons in one column; a function that uses itself, or a name without a value, has no column but the same error as in a line, and the other functions have theirs; a function that is not defined | [u16.2-table-errors.txt](../tests/transcripts/u16.2-table-errors.txt); the unit tests also check the two limits (10000 uses of functions in a cell, 100000 in a table) exactly |
| U16.3 | `:table Y1 from 0 to 1 step 0.1` has 11 rows, with x = 0, 0.1 and so on to 1. Also: from -0.3 in steps of 0.1 there is an x of exactly 0, so `1/x` is an error there, although `-0.3+3*0.1` is 5.6e-17; steps of 0.3 and `1/3`; too many rows, a step of 0 and mistakes in the command are marked | [u16.3-table-x-values.txt](../tests/transcripts/u16.3-table-x-values.txt); the unit tests in [table_tests.cpp](../tests/table_tests.cpp) also compare the x of 2000 random tables with exact decimals, and check that sin and cos are 0 where they should be for steps of pi/1 to pi/180 |
| U16.4 | calc's side of the [comparison of tables with a TI-84](#tables-on-a-ti-84-u164) | [u16.4-ti84-table.txt](../tests/transcripts/u16.4-ti84-table.txt) |
| U17.1 | Graphs: after `Y1=x^2-2`, `:graph Y1` writes a picture in which the curve has its lowest point at (0, -2) and crosses the x axis between 1.4 and 1.4333. Also: all functions, a function outside of the window, one that uses itself, mistakes in the command, `:open`; a graph changes neither `Ans` nor `:history` | [u17.1-graph.txt](../tests/transcripts/u17.1-graph.txt). The unit tests in [graph_tests.cpp](../tests/graph_tests.cpp) check the curves (gaps, the edges of the window, single points) and the picture (places, numbers, colors, names, legend); [repl_tests.cpp](../tests/repl_tests.cpp) checks when the page is opened. Run 13 of [line_editing_test.cpp](../tests/line_editing_test.cpp) does that with the real program in a terminal and a stand-in for `open`. That a person sees the graph in a browser is checked by hand (Step 17 below) |
| U17.3 | `:window -5 5 -3 3` changes the window of the next graph, is saved at once, and is the same after a restart. Also: `2pi` in the window, wrong windows are errors and change nothing, `:window standard` removes the line from the session file | [u17.3-window.txt](../tests/transcripts/u17.3-window.txt); the unit tests also check 6 kinds of wrong `window` lines, and that a window which is not saved is reported at the end |
| U17.4 | The curve of `sqrt(x)` starts at (0, 0), and that of `1/x` is two pieces. `tan(x)` has 6 vertical lines that do not belong to it, a known limit until step 18 | [u17.4-graph-gaps.txt](../tests/transcripts/u17.4-graph-gaps.txt) |
| U17.5 | `:graph Y1 as parabola` saves `parabola.svg`, and a second time replaces it; a file that calc did not draw stays as it is. Also: a name in quotes, another kind of file, no name | [u17.5-graph-files.txt](../tests/transcripts/u17.5-graph-files.txt); the unit tests also check `~` and folders |

How the default session file is found is also checked without transcripts: `XDG_DATA_HOME`,
a missing `HOME`, and a folder that cannot be created are in the `cli_smoke` test
([cli_smoke.cmake](../tests/cli_smoke.cmake)); the rules for the path and for writing the home
folder as `~` are in the unit tests ([session_path_tests.cpp](../tests/session_path_tests.cpp)).

Line editing is also checked without a terminal: the unit tests in
[line_editor_tests.cpp](../tests/line_editor_tests.cpp) send the bytes of keys to the editor and
check the line, the cursor, and what a terminal would show, using a model of a terminal screen
([screen.hpp](../tests/screen.hpp)). Besides U4.1–U4.6, U8.5, U9.5, the `>` of U11.1 and U13.3–U13.4, the `line_editing` test checks a paste
of 70 lines, that the terminal's settings are restored when calc is ended by SIGTERM or SIGHUP,
and that there is no line editing with `TERM=dumb` or with the output going to a file.

## Checks done by hand

Only the checks that need a person. When a step of the development plan starts, its checks
marked 你 are added here.

Since 2026-12-10 the TI-84 checks are references, not requirements: the user said that there
is no need to insist on results from a real calculator, because the aim is a good calculator
that is comfortable to use. They can be done on a real TI-84 Plus CE or on an emulator (say
which), and a step does not wait for them (development plan §1).

### Step 1

| ID | Purpose | Starting condition | Steps | Expected result |
|---|---|---|---|---|
| U1.2 | F5 in VS Code builds calc and starts it under the debugger | VS Code with the CodeLLDB extension (vadimcn.vscode-lldb); Command Line Tools 27.2 or newer | Open the repository folder in VS Code and press F5. If macOS asks for your password in a "Developer Tools Access" window, enter it. In VS Code's terminal panel, where calc starts, type `1+2*3`, then `:quit` | The build finishes without errors; the calc banner appears in VS Code's terminal panel, then `= 7`; after `:quit` the debug session ends |
| U1.3 | Codex follows the corrected `AGENTS.md` | Codex set up for this repository; no other AI tool working on it; `git status` shows no changes | Ask Codex to read `AGENTS.md`, then to make one small change of step 1: the project description in `CMakeLists.txt` should no longer say "course project". When it has finished, tell Claude Code, which checks the commit | Codex checks `git status` and `git log` before it starts and runs the checks in `AGENTS.md` before it commits; it uses no path that does not exist (such as `.Codex/`); the commit changes only `CMakeLists.txt`, has an English message, and ends with `Co-Authored-By: Codex <noreply@openai.com>`; it was pushed to `origin/main` |

**About U1.2:** with Command Line Tools 26.2 on macOS 27.0, LLDB crashed as soon as it loaded
any program, and so did the C/C++ extension's debugger, which uses the same LLDB. After
Command Line Tools 27.2 was installed on 2026-12-07, both worked
([01 document §1](01-requirements.md#1-现状)).

On 2026-12-08, F5 with the C/C++ extension's debugger built the program, but calc never
started: no Terminal window ran it, and the two debugger processes (lldb-mi) from two tries
kept waiting. At both tries, the system log has this line from macOS's privacy service:
`Refusing TCCAccessRequestIndirect for service kTCCServiceAppleEvents and client
/Applications/Visual Studio Code.app[0] without NSAppleEventsUsageDescription key`. That is,
macOS did not let VS Code (through its debugger) control Terminal, because VS Code does not
declare why it would. The debugger needs that control to open the separate Terminal window,
so this is most likely why calc never started. macOS refuses such a request without showing
a permission dialog, so there is probably nothing to switch on in System Settings. U1.2 was
then made optional.

The same day, F5 was switched to the CodeLLDB extension (version 1.12.3), which runs calc in
VS Code's own terminal panel, so no Terminal window is needed, and U1.2 is again a check of
step 1. The extension from the VS Code Marketplace is only a starter: the first time VS Code
runs it, it downloads the debugger itself, `codelldb-darwin-arm64.vsix` (45 MB), from
CodeLLDB's GitHub releases. On the developer's Mac that download stopped with
`Error: aborted`, so the same file was downloaded by hand and installed with
`code --install-extension codelldb-darwin-arm64.vsix`. From the command line, CodeLLDB's LLDB
(22.1.8) loaded calc and set breakpoints in `main` and in `repl.cpp`. It did not run calc,
because on this Mac running a program under a debugger needs the user's password first:
developer mode is off (`DevToolsSecurity -status`), and
`security authorize system.privilege.taskport.debug` answered that a password is needed.
Once the password is entered, macOS should not ask again for 10 hours, the `timeout` of that
permission.

Terminal > Run Task > Run calc builds and runs calc without the debugger.

### Step 3

| ID | Purpose | Starting condition | Steps | Expected result |
|---|---|---|---|---|
| U3.1 | The installed calc runs in any folder and uses one session file for each user | macOS with zsh; the repository at the commit to check; no calc program running | In the repository folder, build and install as the README says (Install): `cmake --preset release`, `cmake --build --preset release`, `cmake --install build/release --prefix ~/.local`. Open a new terminal window and run `command -v calc`; if it prints nothing, add the PATH line from the README to `~/.zshrc` and open another new window. Then run `cd ~` and `calc`, type `6*7`, then `:quit` | The install prints a line for `.local/bin/calc` (`Installing` or `Up-to-date`); `command -v calc` prints the path of `.local/bin/calc` in your home folder; calc's second line is `Calculations will be saved in '~/.local/share/calc/session.txt'.` (if that file already exists: `Restored N calculations from '~/.local/share/calc/session.txt' (:history lists them).`); `6*7` gives `= 42` |

U3.1 is done by hand because the automated tests never use your own home folder: U3.2–U3.4
check the same things with a temporary one.

### Step 4

| ID | Purpose | Starting condition | Steps | Expected result |
|---|---|---|---|---|
| U4.7 | Line editing feels right in the terminal you use every day | calc built and installed from the commit to check, as the README says (Install): `cmake --preset release`, `cmake --build --preset release`, `cmake --install build/release --prefix ~/.local`; the terminal you usually use | Run `calc` and use it for a few minutes as you normally would. Make a typing mistake and fix it with Left, Right, Backspace and Delete; bring back earlier input with Up and change it; drop a half-typed line with Ctrl-C; try Home and End, then Ctrl-A and Ctrl-E. Type `:quit`, then type a few characters at the shell prompt | The keys do what the README says; the cursor is always where the next character will go; after calc exits, the terminal shows what you type. Tell Claude Code the name of the terminal and anything that felt awkward |

U4.7 is done by hand because only a person can say whether editing feels right; the
`line_editing` test checks U4.1–U4.6 automatically.

### Step 5

| ID | Purpose | Starting condition | Steps | Expected result |
|---|---|---|---|---|
| U5.2 | Compare `^` with a real TI-84 | A TI-84 Plus CE. On the MODE screen, REAL is selected (the default); note whether MATHPRINT or CLASSIC is selected | On the home screen, type each of these and press ENTER: `2^3^2`, `-2^2`, `2^-3`, `(-2)^3`. Type every minus sign here with the `(-)` key, not the subtraction key. In MATHPRINT, `^` starts an exponent and a second `^` starts an exponent inside it (from memory; the results of 2026-12-09 agree), so `2^3^2` is entered as 2^(3^2): if MATHPRINT is selected, switch to CLASSIC, type `2^3^2` once more, then switch back. Write down each result as the screen shows it, and the mode it was typed in | `-2^2` = -4, `2^-3` = 0.125 and `(-2)^3` = -8, as in calc. In CLASSIC, `2^3^2` may give 64, worked out from the left (from memory; it gave 64 on 2026-12-09); calc gives 512 on purpose (decision 4 in the development plan) |
| U5.3 (TI-84 part) | What a TI-84 does with a negative number to a fractional power | As for U5.2 | Type `(-8)^(1/3)`, with the minus sign from the `(-)` key, and press ENTER. Write down what the screen shows: a number, or the name of an error | Only recorded: calc reports a domain error (checked automatically, U5.3 above); what the TI-84 shows was not known before this check |

These two need a real calculator; calc's side of them is automated (U5.1 and U5.3 above). They can be done now or later with the TI-84 comparison table of step 14, which gathers the TI-84 checks of the earlier steps.

### Step 6

| ID | Purpose | Starting condition | Steps | Expected result |
|---|---|---|---|---|
| U6.2 | Compare the functions of step 6 with a real TI-84 | A TI-84 Plus CE. On the MODE screen, REAL is selected (the default); note whether MATHPRINT or CLASSIC is selected | On the home screen, enter each of these and press ENTER. The keys are from memory and have not been checked; if a key does something else, write down what it did. Type the minus signs with the `(-)` key. In MATHPRINT, a template may close itself, so the `)` may not be needed. (1) `√(16)`: 2nd then x², 16, `)`. (2) `³√(-8)`: MATH, then 4 (`³√(`), -8, `)`. (3) `4 ˣ√ 81`: 4, MATH, then 5 (`ˣ√`), 81. (4) `abs(-3.5)`: MATH, right arrow to NUM, then 1 (`abs(`), -3.5, `)`. (5) `ln(e)`: LN, then 2nd then ÷ (`e`), `)`. (6) `log(1000)`: LOG, 1000, `)`. (7) `e^(1)`: 2nd then LN (`e^(`), 1, `)`. Write down each result as the screen shows it, and the mode | 4, -2, 3, 3.5, 1, 3 and 2.718281828: the same as calc (U6.1 above) |

This needs a real calculator; calc's side of it is automated (U6.1 above). It can be done now or later with the TI-84 comparison table of step 14.

### Step 7

| ID | Purpose | Starting condition | Steps | Expected result |
|---|---|---|---|---|
| U7.4 (TI-84 part) | What a TI-84 shows for a multiple of π in radians, and for `tan` and `sin⁻¹` where they are undefined | A TI-84 Plus CE, or, as for U6.2, the TIHub online emulator; write down which. On the MODE screen, REAL is selected; note whether MATHPRINT or CLASSIC is selected, and whether RADIAN or DEGREE is selected at the start | The keys are from memory and have not been checked; if a key does something else, write down what it did. In MATHPRINT, a template may close itself, so the `)` may not be needed. (a) Press MODE, move to RADIAN on the angle line and press ENTER, then 2nd and MODE (QUIT). On the home screen enter each of these and press ENTER: (1) `sin(π)`: SIN, then 2nd and ^ (`π`), `)`. (2) `cos(π/2)`: COS, `π`, ÷, 2, `)`. (3) `tan(π/2)`: TAN, `π`, ÷, 2, `)`. (b) Select DEGREE the same way, then enter: (4) `tan(90)`: TAN, 90, `)`. (5) `sin⁻¹(2)`: 2nd and SIN (`sin⁻¹(`), 2, `)`. When an error screen appears, write down its first line (such as `ERR:DOMAIN`) and choose Quit. At the end, set the angle back to what it was. Write down each result as the screen shows it | Only recorded: calc gives 0 for (1) and (2) (U7.4 above) and a domain error for (3), (4) and (5) (U7.3 above); what the TI-84 shows was not checked before |

This needs a real calculator or an emulator; calc's side of it is automated (U7.3 and U7.4 above). It can be done now or later with the TI-84 comparison table of step 14.

### Step 8

| ID | Purpose | Starting condition | Steps | Expected result |
|---|---|---|---|---|
| U8.2 | Whether a TI-84 puts `Ans` in front of an operator pressed first on a line, and what its subtraction key does there | A TI-84 Plus CE or the TIHub online emulator; write down which. On the MODE screen, REAL is selected; note whether MATHPRINT or CLASSIC is selected | The keys are from memory and have not been checked; if a key does something else, write down what it did. On the home screen, enter each of these and press ENTER; for (2) and (4), also write down what the line shows before ENTER. (1) 3, ×, 4. (2) × first, then 2. (3) `(-)` (the negation key), then 2. (4) − first (the subtraction key), then 2 | Only recorded. From memory, not checked: 12, 24, −2 and −4, with (2) showing `Ans*2` and (4) showing `Ans-2`. calc gives 12, 24 and −2 for the same three lines (U8.5 above), and −2 again for (4): its `-2` is minus 2 on purpose (rule S2 in docs/01-requirements.md) |

Optional, like every TI-84 comparison since 2026-12-10; calc's side of it is automated (U8.1 and U8.5 above). It was done on an emulator on 2026-12-15, with U14.1 (see Results).

### Step 9

| ID | Purpose | Starting condition | Steps | Expected result |
|---|---|---|---|---|
| U9.4 | How a TI-84 stores a number in a variable, and what STO→ does first on a line | A TI-84 Plus CE or the TIHub online emulator; write down which. On the MODE screen, REAL is selected; note whether MATHPRINT or CLASSIC is selected | The keys are from memory and have not been checked; if a key does something else, write down what it did. On the home screen, enter each of these and press ENTER: (1) 5, STO→ (the line shows `→`), then ALPHA and MATH (`A`). (2) ALPHA and MATH (`A`), then x². (3) On an empty line, STO→ first: write down what the line shows; then ALPHA and APPS (`B`) | Only recorded. From memory, not checked: (1) 5, (2) 25, and (3) the line shows `Ans→`, and ENTER stores the last result, 25, in B. calc writes `->` for `→`: `5->A` and `A^2` give 5 and 25 (U9.1 above), and `->B` on an empty line stores `Ans` (U9.5 above) |

Optional, like every TI-84 comparison since 2026-12-10; calc's side of it is automated (U9.1 and U9.5 above). It was done on an emulator on 2026-12-15, with U14.1 (see Results).

### Step 10

| ID | Purpose | Starting condition | Steps | Expected result |
|---|---|---|---|---|
| U10.2 | Whether a TI-84 shows the same digits as calc in each display mode, and how it rounds a half | A TI-84 Plus CE or the TIHub online emulator; write down which. On the MODE screen, REAL is selected; note whether MATHPRINT or CLASSIC is selected, and which of NORMAL / SCI / ENG and FLOAT / 0–9 are selected at the start | The keys are from memory and have not been checked; if a key does something else, write down what it did. To change a mode, press MODE, move to the item (NORMAL, SCI or ENG on the line that has them; FLOAT or a digit 0–9 on the line below it), press ENTER, then 2nd and MODE (QUIT). On the home screen, enter each of these and press ENTER: (1) In SCI and FLOAT: `1234.5678`. (2) In ENG: `12345`. (3) In NORMAL and 2: `1/3`, `2/3` and `1.005`. (4) In NORMAL and FLOAT: `0.0002`. At the end, set the modes back to what they were. Write down each result as the screen shows it | Only recorded. calc gives `1.2345678e3`, `12.345e3`, `0.33`, `0.67`, `1.01` and `0.0002` (U10.1 above). Not checked: the same digits, with `E` in place of `e`, except perhaps (4): a search summary of a TI knowledge base article says that in NORMAL a TI-84 uses scientific notation below 0.001, which would show `2E-4` |

Optional, like every TI-84 comparison since 2026-12-10; calc's side of it is automated (U10.1 above). It was done on an emulator on 2026-12-15, with U14.1 (see Results).

### Step 11

| ID | Purpose | Starting condition | Steps | Expected result |
|---|---|---|---|---|
| U11.2 (TI-84 part) | Whether a TI-84's ►Frac finds the same fractions as calc, and where it gives up | A TI-84 Plus CE or the TIHub online emulator; write down which. On the MODE screen, REAL, NORMAL and FLOAT are selected; note whether MATHPRINT or CLASSIC is selected, and, if the MODE screen has them, the FRACTION TYPE and ANSWERS settings | The keys are from memory and have not been checked; if a key does something else, write down what it did. ►Frac is item 1 of the MATH menu: press MATH, then ENTER. On the home screen, enter each of these and press ENTER: (1) `1/97►Frac`. (2) `1/997►Frac`. (3) `1/9973►Frac`. (4) `1/10007►Frac`. (5) `π►Frac` (π is 2nd and ^). Write down each result as the screen shows it | Only recorded. calc gives `1/97`, `1/997`, `1/9973`, `9.993004897e-5` and `3.141592654` (U11.2 above). Not checked: the TI-83 Plus manual says that ►Frac gives the decimal when the denominator would have more than three digits, which would give decimals for (2) and (3) too; an article on the TI-84 Plus CE says that its fraction display allows denominators up to 9999. If the TI-84 differs, calc's limits are three constants in `fraction.hpp` |

Optional, like every TI-84 comparison since 2026-12-10; calc's side of it is automated (U11.2 above). It can be done now, later with the TI-84 comparison table of step 14, or not at all.

### Step 12

| ID | Purpose | Starting condition | Steps | Expected result |
|---|---|---|---|---|
| U12.1 (TI-84 part) | Whether a TI-84 does a left-out `*` the way calc does: at the same level as × and ÷, from the left | A TI-84 Plus CE or the TIHub online emulator; write down which, and whether MATHPRINT or CLASSIC is selected on the MODE screen | The keys are from memory and have not been checked; if a key does something else, write down what it did. Store 2 in X: press 2, STO→, X,T,θ,n, then ENTER. Then enter each of these and press ENTER: (1) `1/2X`, with the ÷ key. (2) `6/2(1+2)`. (3) `2^3(2)`: in MATHPRINT, press the right arrow once after the 3, so that `(2)` is not in the exponent. (4) `(1+2)3`. (5) `X(3)`. Write down each result as the screen shows it | Only recorded. calc gives 1, 9, 16, 9 and 6 (U12.2 above), which is what the TI-84 Plus guidebook describes: it evaluates 1÷2X as (1÷2)X. If (1) gives 0.25 and (2) gives 1, the TI-84 does the left-out `*` first (choice B), and the rule can be changed |

Optional, like every TI-84 comparison since 2026-12-10; calc's side of it is automated (U12.2 above). It was done on an emulator on 2026-12-15, with U14.1 (see Results).

### Step 13

| ID | Purpose | Starting condition | Steps | Expected result |
|---|---|---|---|---|
| U13.2 (TI-84 part) | Whether a TI-84 closes parentheses where calc does | A TI-84 Plus CE or the TIHub online emulator; write down which. CLASSIC selected on the MODE screen if it has it: in MATHPRINT, √ may be a template with no parentheses (from memory, not checked) | The keys are from memory and have not been checked; if a key does something else, write down what it did. On the home screen, enter each of these without the closing `)` and press ENTER: (1) `2(3+4`. (2) `√(16`: √( is 2nd and x². (3) `(1/3►Frac`, with the ÷ key; ►Frac is MATH, then ENTER. Write down each result as the screen shows it | Only recorded. calc gives 14, 4 and 1/3 (U13.1 above). The TI-84 Plus guidebook says that open parentheses are closed at the end of an expression, and also before a store or display-conversion instruction; that ►Frac is one of these is a guess, which (3) checks |
| U13.3 (keys and paste) | Whether the symbols can be typed and pasted in the user's own terminal | calc built from the step 13 commit (installed again if the installed one is used); a Mac with the ABC or U.S. keyboard layout. Write down which terminal and which keyboard layout | (1) Type `2`, then Option-P (π), then Enter. (2) Option-V (√), then `(16)`, Enter. (3) `9`, Option-/ (÷), `3`, Enter. (4) Copy `2×3` from this file, paste it, Enter. (5) Copy `5→A`, paste it, Enter. Then type `2π+1` and move over the π with Left, and delete it with Backspace | 6.283185307, 4, 3, 6 and 5 (calc's side is automated: U13.3 and U13.4 above). Anything that does not work or feels wrong, tell the AI |

U13.2 is optional, like every TI-84 comparison since 2026-12-10; calc's side of it is automated (U13.1 above). It was done on an emulator on 2026-12-15, with U14.1 (see Results). U13.3 does not hold step 13 either (development plan §1): it checks how calc feels to use, like U4.7.

### Step 14

| ID | Purpose | Starting condition | Steps | Expected result |
|---|---|---|---|---|
| U14.2 | Where someone who has never used calc gets stuck | A classmate who has never used calc and agrees to take part; a Mac with the latest calc installed | As [06-classmate-trial.md](06-classmate-trial.md) says (in Chinese): the classmate does the 7 tasks of [06-trial-tasks.md](06-trial-tasks.md) in 15–20 minutes, without hints. If the classmate agrees, macOS's `script` records the keys, calc's answers and the times; the observer writes down only what the classmate says and expects | Recorded: which tasks were finished, where the classmate got stuck, and what they said, without a name. The 1–3 problems that hurt most are then fixed, each with a regression test |
| U14.4 | Someone who has only the README can build, test, install and run calc | Git, a compiler and CMake are installed; the commit to check is on GitHub; an empty folder, and another empty folder to use as `HOME` | Claude Code can do it. With `HOME` set to the empty folder, run the README's commands in order, from `git clone` to the PATH line, and nothing else. Compare the output of both examples with the README. Then, in a new interactive zsh and in another folder, run `command -v calc`, calculate `6*7`, and start calc again and type `:history` | Every command works as written; all tests pass; both examples print exactly what the README shows; `command -v calc` prints the installed calc; `:history` lists `6*7 = 42`; nothing was written in the folder that calc ran in |

U14.4 is done again after the fixes that follow the trial, and before the course submission (development plan §4).

### Step 15

| ID | Purpose | Starting condition | Steps | Expected result |
|---|---|---|---|---|
| U15.4 (TI-84 part) | Whether the functions of a TI-84 work the way calc's do | A TI-84 Plus CE or the TIHub online emulator; write down which. CLASSIC selected on the MODE screen | Press Y= and type Y₁=X²−2, Y₂=2Y₁(X), Y₃=2Y₁, Y₄=Y₄(X)+1, Y₅=1/X and Y₇=AX: X is the X,T,θ,n key, and Y₁ is VARS, right arrow, 1 (Function), 1. On the home screen, enter the lines of the [table](#functions-on-a-ti-84-u154) in order, and write down each result as the screen shows it | Only recorded. calc's side is automated (U15.4 above) |

Optional, like every TI-84 comparison since 2026-12-10. It was done on an emulator on 2026-12-15 (see Results).

### Step 16

| ID | Purpose | Starting condition | Steps | Expected result |
|---|---|---|---|---|
| U16.4 (TI-84 part) | Whether the TABLE screen of a TI-84 shows what calc's `:table` shows | A TI-84 Plus CE or the TIHub online emulator; write down which. CLASSIC selected on the MODE screen | Press Y= and type Y₁=X²−2, Y₂=1/X and Y₃=X/3. Press 2nd, WINDOW (TBLSET), set TblStart to −2 and ΔTbl to 0.5, then press 2nd, GRAPH (TABLE). Do it again with Y₃=√(X) and TblStart −0.3, ΔTbl 0.1, then with TblStart 2, ΔTbl −1, then with ΔTbl 0. Write down the tables as the screen shows them | Only recorded. calc's side is automated (U16.4 above) |

Optional, too. It was done on an emulator on 2026-12-16 (see Results).

### Step 17

| ID | Purpose | Starting condition | Steps | Expected result |
|---|---|---|---|---|
| U17.1 (in a browser) | Whether a person sees the graph, and the next one without doing anything in the browser | The calc of step 17 is installed, on a Mac with its usual browser | 1. In a new terminal window, type `calc`, then `Y1=x^2-2`, then `:graph Y1`. 2. Leave the page open, go back to the terminal, and type `Y2=1/x`, then `:graph`. Look at the page again | 1. The browser opens a page with a parabola: its lowest point at (0, −2), and through the x axis at about −1.41 and 1.41. 2. The same page shows both curves after a second or two; no second page opens |
| U17.2 (TI-84 part) | Whether a TI-84 draws the same curves in the same places | A TI-84 Plus CE or the TIHub online emulator; write down which. The window is the standard one (ZOOM, 6: ZStandard) | Press Y= and type Y₁=X²−2, then GRAPH. Do it again with Y₁=1/X, Y₁=√(X) and Y₁=tan(X). Compare each with calc's `:graph` of the same function | Only recorded. calc's side is checked by the unit tests |

U17.2 is optional, like every TI-84 comparison since 2026-12-10. It was done on an emulator on
2026-12-17 (see Results).

### Comparison with a TI-84 (U14.1)

On 2026-12-15, 116 entries that cover every feature of stage 1 were typed in calc and on an
emulator of a TI-84 Plus CE. 101 of them gave the same digits, or an error on both. The other
15 differ on purpose, for the reasons below; no bug was found. If a result of calc's changes,
change these tables too: ctest checks calc's side
([u14.1-ti84-comparison.txt](../tests/transcripts/u14.1-ti84-comparison.txt)).

The emulator is the online one at TIHub, in CLASSIC. How it was done, every entry as its
screen showed it, and the screens themselves are in the evidence
([entries](evidence/u14.1-2026-12-15.txt), [screens](evidence/u14.1-2026-12-15.png)). The keys
that the steps above describe "from memory" were used (with 1 instead of ENTER for ►Frac) and
did what is described there. For powers, a real TI-84 Plus CE gave the same results as the
emulator (U5.2 and U5.3); nothing else in the tables was checked on a real one.

**Different on purpose.** Letters such as N8 are rules in
[01-requirements.md](01-requirements.md), D18 and D19 are in
[02-architecture.md](02-architecture.md), and decision 4 is in the
[development plan](05-development-plan.md): where a TI-84 and mathematics disagree, calc
follows mathematics.

| Typed in calc | calc shows | The TI-84 shows | Why |
|---|---|---|---|
| `2^3^2` | `512` | 64; 512 in MATHPRINT (U5.2) | Powers are done from the right, as in mathematics (decision 4) |
| `0^0` | `1` | ERROR: DOMAIN | The usual convention in mathematics (N8) |
| `(-8)^(1/3)` | An error that suggests `cbrt(-8)` and `root(-8, 3)` | ⁻2 | The exponent is the double 0.3333333333333333, not 1/3, and calc does not guess the fraction that was meant (N7) |
| `root(8, 2.5)` | An error: `root(x, n)` needs a whole number n | 2.29739671, for 2.5ˣ√8 | The "2.5th root" is written `8^(1/2.5)` (N10) |
| `10^100` | `1e100` | ERROR: OVERFLOW | A double goes up to about 1.8e308, the TI-84 to just under 1ᴇ100 (N4) |
| `-2` after the result -2 | `-2` | ⁻4: the subtraction key, first on a line, gives `Ans-2`. The negation key gives ⁻2 | A keyboard has one key for both, and `-2` is read as minus 2 (S2) |
| `C`, with nothing stored in it | An error: unknown name | 0 | An error shows a mistyped name at once (R11) |
| `A2`, with 5 in A | An error that says to write `*` | 10 | In writing, A2 looks like A₂ or A² (R9, decision 4) |
| `2e` | An error that says to write `2*e` | 5.436563657 | An e right after a number starts an exponent, as in `2e3`; the TI-84 has a separate key for that (R4) |
| `1/3+100-100>Frac` | `0.3333333333` | 1/3 | The subtraction lost digits: the result is 1.4e-14 of its size away from 1/3. calc accepts at most 1e-14, so that numbers such as `sin(293)` are not shown as fractions (D19) |
| `0.0009` and `0.0002`, in NORMAL FLOAT | `0.0009` and `0.0002` | 9ᴇ⁻4 and 2ᴇ⁻4 | calc changes to scientific notation below 0.0001, the TI-84 below 0.001. calc kept the limit it had before step 10 (D18) |
| `-0.001` in FIX 2 | `0.00` | ⁻0.00 | Zero has no sign (N6) |
| `0` in SCI, with FLOAT and with FIX 2 | `0` and `0.00` | 0ᴇ0 and 0.00ᴇ0 | Zero needs no exponent (01 document §3.1) |

**The same on both.** Each entry is followed by its result, as calc writes it: the TI-84
writes the exponent as ᴇ instead of e, ►Frac, → and √( for `>Frac`, `->` and `sqrt(`, and puts
`Ans` in front of the entries that start with `*`, `->` and `>Frac`, as calc does.

| Feature | Entries |
|---|---|
| Arithmetic and powers | `1+2*3` 7, `(1+2)*3` 9, `1/3` 0.3333333333, `2/3` 0.6666666667, `10^10` 1e10, `12345678901` 1.23456789e10, `10^99` 1e99, `10^-400` 0, `-2^2` -4, `2^-3` 0.125, `(-2)^3` -8, `(-8)^(2/2)` -8; an error on both: `10^400`, `1/0`, `0^-1` |
| Functions and constants | `sqrt(16)` 4, `cbrt(-8)` -2, `root(81, 4)` 3, `abs(-3.5)` 3.5, `ln(e)` 1, `log(1000)` 3, `exp(1)` 2.718281828, `pi` 3.141592654; an error on both: `sqrt(-1)`, `ln(0)`, `log(-1)`, `root(-16, 4)` |
| Trigonometry, RADIAN | `sin(pi)` 0, `cos(pi/2)` 0, `sin(pi/6)` 0.5; an error on both: `tan(pi/2)` |
| Trigonometry, DEGREE | `sin(30)` 0.5, `cos(90)` 0, `sin(180)` 0, `tan(45)` 1, `asin(1)` 90, `asin(0.5)` 30, `acos(-1)` 180, `atan(1)` 45; an error on both: `tan(90)`, `asin(2)` |
| Ans | `Ans` 0, `3*4` 12, `*2` 24, `-2` -2, `7` 7, `Ans` 7; an error on both: `1/0` |
| Variables | `5->A` 5, `A^2` 25, `->B` 25, `A` 5; an error on both: `1/0->A` |
| Leaving out the * | `AB` 125, `2pi` 6.283185307, `2->X` 2, `1/2X` 1, `6/2(1+2)` 9, `2^3(2)` 16, `(1+2)3` 9, `X(3)` 6, `1/2pi` 1.570796327 |
| Leaving out the ) | `2(3+4` 14, `sqrt(16` 4, `(1/3>Frac` 1/3, `2(3+4->C` 14 |
| Fractions | `0.75>Frac` 3/4, `0.1234>Frac` 617/5000, `1/9973>Frac` 1/9973, `1/10007>Frac` 9.993004897e-5, `999998/7>Frac` 999998/7, `1000000/7>Frac` 142857.1429, `2>Frac` 2, `pi>Frac` 3.141592654, `0.1+0.2>Frac` 3/10, `sqrt(2)>Frac` 1.414213562, `0.75` 0.75, `>Frac` 3/4, `*4` 3 |
| Display modes | NORMAL FLOAT: `0.001` 0.001, `0.00001` 1e-5; NORMAL FIX 2: `1/3` 0.33, `2/3` 0.67, `1.005` 1.01, `0.125` 0.13, `99.996` 100.00, `0.00002` 2.00e-5, `0` 0.00, `10^10` 1.00e10, `12345.678` 12345.68; NORMAL FIX 0: `2.5` 3, `-2.5` -3, `3.5` 4; NORMAL FIX 9: `12345.678` 12345.67800, `1/3` 0.333333333; SCI FIX 2: `1234.5678` 1.23e3; SCI FLOAT: `1234.5678` 1.2345678e3; ENG FLOAT: `12345` 12.345e3, `0.00012345` 123.45e-6; ENG FIX 2: `12345` 12.35e3, `0.00012345` 123.45e-6 |

### Functions on a TI-84 (U15.4)

On 2026-12-15 the same functions were typed on the emulator's Y= screen and in calc: `Y1=X^2-2`
(typed as X² on the TI-84), `Y2=2Y1(X)`, `Y3=2Y1`, `Y4=Y4(X)+1`, `Y5=1/X` and `Y7=AX`; `Y6` was
left empty. Then 17 lines were entered in both. 16 gave the same digits, or an error on both,
and one differs on purpose; no bug was found. ctest checks calc's side
([u15.4-ti84-functions.txt](../tests/transcripts/u15.4-ti84-functions.txt)); if a result of
calc's changes, change this table too. Every entry as the emulator's screen showed it is in the
evidence ([entries](evidence/u15.4-2026-12-15.txt), [screens](evidence/u15.4-2026-12-15.png)).

| Typed in calc, in this order | calc shows | The TI-84 shows | What it checks |
|---|---|---|---|
| `Y1(2)`, `5->X`, `Y1(2)`, `X` | 2, 5, 2, 5 | 2, 5, 2, 5 | A function uses the number in its parentheses, not the variable X, and leaves X alone |
| `Y1` | An error that shows the definition and says to write `Y1(2)` | 23, which is `Y1(5)` | **Different on purpose** (choice C1): the TI-84 uses the number stored last in X, which the line does not show |
| `Y2(2)`, `Y3(2)` | 4, 4 | 4, 4 | In another function, `Y1` alone means `Y1(X)` |
| `2Y1(3`, `Y1(3)^2`, `Y1(2)Y1(3` | 14, 49, 14 | 14, 49, 14 | A function is an operand like any other: a left-out `*`, a power, a missing `)` |
| `Y4(1)` | An error: circular reference | ERROR: ILLEGAL NEST | A function that uses itself can be defined on both; using it is an error |
| `Y5(0)` | An error: division by zero | ERROR: DIVIDE BY 0 | An error inside a function |
| `Y6(2)` | An error: not defined | ERROR: INVALID | A function that is not defined |
| `3->A`, `Y7(2)`, `4->A`, `Y7(2)` | 3, 6, 4, 8 | 3, 6, 4, 8 | Another variable has the value of the moment when the function is used |

### Tables on a TI-84 (U16.4)

On 2026-12-16 three tables were made on the emulator's TABLE screen and with calc's `:table`.
All 132 cells agree: the TI-84 shows at most 6 characters in a cell (`0.6667`), and calc's
number, with up to 10 digits, rounds to the same ones, or both show ERROR. ctest checks calc's
side ([u16.4-ti84-table.txt](../tests/transcripts/u16.4-ti84-table.txt)); if a result of calc's
changes, change the evidence too. It has every cell
([cells](evidence/u16.4-2026-12-16.txt), [screens](evidence/u16.4-2026-12-16.png)).

| On the TI-84 | In calc | Result |
|---|---|---|
| Y₁=X²−2, Y₂=1/X, Y₃=X/3; TblStart=−2, ΔTbl=0.5 | `:table from -2 step .5` | The same 11 rows; ERROR for 1/0 only |
| Y₃=√(X); TblStart=−0.3, ΔTbl=0.1 | `:table from -.3 step .1` | The same. The fourth X is exactly 0 on both, so Y₂ is ERROR there |
| TblStart=2, ΔTbl=−1 | `:table from 2 step -1` | The same |
| ΔTbl=0 | `:table step 0` | An error on both (ERROR: DOMAIN) |
| Y₄=Y₄(X)+1 is there, too | The same, `:table` | **Different on purpose**: the TI-84 shows ERROR: ILLEGAL NEST and no table; calc shows the other functions, and the error below them |

### Graphs on a TI-84 (U17.2)

On 2026-12-17 four functions were drawn on the emulator and by calc, both in the window from -10
to 10. A script read the 265 x 165 pixels of the TI-84's graph and measured how far each pixel
of its curve is from calc's. The TI-84's line is 2 pixels thick, so up to about 2 pixels is the
same place ([numbers](evidence/u17.2-2026-12-17.txt), [pictures](evidence/u17.2-2026-12-17.png)).

| Function | Farthest pixel of the TI-84's curve | What is different |
|---|---|---|
| `x^2-2` | 1.63 pixels from calc's | Nothing |
| `sqrt(x)` | 1.56 | Nothing |
| `1/x` | 1.70 | Next to 0, the TI-84's curve stops at 6.6 and −6.6. calc's goes on to the edge of the window |
| `tan(x)` | 1.98 | calc draws vertical lines where `tan(x)` jumps. They do not belong there: a known limit until step 18. The TI-84 has none, because it looks for asymptotes |

## Results

Fill in one row each time a check is done by hand. Do not write a result that was not
observed.

| ID | Date | Commit | Actual result | Pass/Fail | Evidence |
|---|---|---|---|---|---|
| U1.1 | 2026-12-07 | 39b7311 | At the start: `Warning: 'build/u1dir' is a folder, not a regular file, so it cannot be the session file.` and `This program can calculate, but it will not save anything...`; `= 2`; `Error: :reset cannot be used: 'build/u1dir' is a folder, not a regular file. Nothing was renamed or saved.`; on exit `Not saved: 1 calculation from this run, because 'build/u1dir' is a folder, not a regular file.`; `ls build` printed `asan debug u1dir ubsan`, so there was no `u1dir.damaged-1` and no `u1dir.lock`. Differences from Steps: a first line `1+1、:reset、:quit` was typed by mistake and rejected; the three inputs were then pasted at once; a second calc with the same `--session` was open in another tab and calculated nothing | Pass | [Terminal output](evidence/u1.1-2026-12-07.txt) |
| U1.2 | 2026-12-08 | 7300081 | Done by Codex with its computer-use tool, not by hand. After "Developer: Reload Window", F5 built calc and started it under the debugger in VS Code's terminal panel (tab "Debug calc") about 5 seconds later; no password was typed. The panel showed calc's banner and `Calculations will be saved in 'calc-session.txt'.`; `1+2*3` gave `= 7`; after `:quit` VS Code no longer showed an active debug session. calc saved `1+2*3` in `calc-session.txt` in the repository folder | Pass | [Excerpt of Codex's session record](evidence/u1.2-2026-12-08.txt) |
| U1.3 | 2026-12-08 | 69515fd | Checked by Claude Code from the commit, its CI run and Codex's session record. Codex read `AGENTS.md` and ran `git status` first, and `git status && git log --oneline -5` before changing anything; it then changed line 5 of `CMakeLists.txt`, ran the debug configure, build and `ctest` (16 passed), staged only `CMakeLists.txt`, ran `git diff --cached --check` and the secrets check, committed, ran `git fetch origin` and `git status -sb`, and pushed. It used no path that does not exist. The commit changes only `CMakeLists.txt`, has an English message and ends with `Co-Authored-By: Codex <noreply@openai.com>`; it is on `origin/main`, and its CI run (48121022261) passed | Pass | [Commands and checks](evidence/u1.3-2026-12-08.txt) |
| U3.1 | 2026-12-08 | af34427 | Done by the user in the Terminal panel of the Claude desktop app, in the tab used for the install, not in a new Terminal window: `~/.zshrc` already put `~/.local/bin` on PATH when that tab's shell started, so no PATH line was needed. The release build was already up to date (Claude Code had built it at the same commit for a rehearsal in a temporary folder). The install printed `-- Installing:` and the path of `.local/bin/calc` in the home folder; `command -v calc` printed the same path; in `~`, calc's second line was `Calculations will be saved in '~/.local/share/calc/session.txt'.` and `6*7` gave `= 42`. The output was pasted before `:quit` was typed. Claude Code then read the new `~/.local/share/calc/session.txt`: `calc-session 2`, one `entry` line for `6*7` = 42 with the checksum `00c47042` (the same as zlib's CRC-32), and `end 1`; `session.txt.lock` is next to it | Pass | [Terminal output](evidence/u3.1-2026-12-08.txt) |
| U4.7 | 2026-12-09 | cd35cd1 | The user built and installed calc from cd35cd1 with the three commands (the install printed `-- Installing:` and the path of `.local/bin/calc` in the home folder; run a second time, the build had nothing to do and the install printed `-- Up-to-date:`), tried calc as the steps say, and replied "试过了，都正常" ("I tried it; everything is normal"), the words of a reply button Claude Code had offered. The user did not say which terminal was used, so whether Home and End reach calc in macOS's Terminal (docs/04-first-loop.md §6) is still unchecked. Claude Code did not see the calc session itself | Pass | [Commands and the user's reply](evidence/u4.7-2026-12-09.txt) |
| U5.2 | 2026-12-09 | d5323ed | Done by the user on a TI-84 Plus CE, with MATHPRINT and REAL selected on the MODE screen: `2^3^2` gave 512, `-2^2` gave -4, `2^-3` gave 0.125 and `(-2)^3` gave -8, the same as calc. In CLASSIC, `2^3^2` gave 64, worked out from the left: an intended difference (decision 4 in the development plan). The 512 in MATHPRINT agrees with a second `^` starting an exponent inside the first; the user did not describe how the screen showed it. Claude Code did not see the calculator: this record rests on the user's reply | Pass | [The user's reply](evidence/u5.2-u5.3-2026-12-09.txt) |
| U5.3 (TI-84 part) | 2026-12-09 | d5323ed | Done by the user on the same TI-84 Plus CE, in MATHPRINT with REAL: `(-8)^(1/3)` gave -2. calc reports a domain error instead, on purpose: rule N7 in docs/01-requirements.md accepts a negative base only with a whole-number exponent and does not guess a fraction from the exponent's value. Step 6 adds a hint to use `cbrt` or `root`. Claude Code did not see the calculator | Pass: recorded | [The user's reply](evidence/u5.2-u5.3-2026-12-09.txt) |
| U6.2 | 2026-12-09 | df229ab | Done by the user on the TIHub online emulator of a TI-84 Plus CE, not on a real calculator as Steps say, with MATHPRINT and REAL selected: `√(16)` gave 4, `³√(-8)` gave -2, `4 ˣ√ 81` gave 3, `abs(-3.5)` gave 3.5, `ln(e)` gave 1, `log(1000)` gave 3 and `e^(1)` gave 2.718281828, the same as calc (U6.1). The reply does not say whether the keys in Steps worked as described, so they are still unchecked; whether the emulator behaves exactly like a real TI-84 Plus CE was not checked. Claude Code did not see the emulator: this record rests on the user's reply | Pass, on an emulator | [The user's reply](evidence/u6.2-2026-12-09.txt) |
| U7.4 (TI-84 part) | 2026-12-10 | af9efc6 | Done by the user on the TIHub online emulator of a TI-84 Plus CE, which Steps allow, with MATHPRINT and REAL selected and RADIAN at the start. In RADIAN, `sin(π)` gave 0, `cos(π/2)` gave 0 and `tan(π/2)` gave `ERROR: DOMAIN`; in DEGREE, `tan(90)` and `sin⁻¹(2)` gave `ERROR: DOMAIN`. These are calc's results too: 0, 0 and three domain errors (U7.3, U7.4). The user reported that every key worked as Steps describe. Claude Code did not see the emulator: this record rests on the user's reply | Pass: recorded, on an emulator | [The user's reply](evidence/u7.4-2026-12-10.txt) |
| U11.2 (TI-84 part) | 2026-12-14 | a94482c | Reported in a message that the user pasted; it does not say who operated the emulator, by hand or with a tool. On the TIHub online emulator of a TI-84 Plus CE (OS 5.3.0.0037), which Steps allow, in MATHPRINT with NORMAL, FLOAT and AUTO on the MODE screen: `1/97►Frac`, `1/997►Frac` and `1/9973►Frac` gave the fractions 1/97, 1/997 and 1/9973 (stacked on the screen), `1/10007►Frac` gave `9.993004897ᴇ-5` and `π►Frac` gave `3.141592654`, the same as calc (U11.2 above). The report says that the keys were checked: MATH, then 1, then ENTER. So on this emulator ►Frac allows a denominator of 4 digits, as calc does (choice A1), not the 3 digits of the TI-83 Plus manual; every numerator was 1, so the numerator limit was not compared. Claude Code did not see the emulator: this record rests on the report | Pass: recorded, on an emulator | [The pasted report](evidence/u11.2-2026-12-14.txt) |
| U8.2 | 2026-12-15 | cfa0548 | Done by Claude Code with U14.1, on the TIHub online emulator of a TI-84 Plus CE (OS 5.3.0.0037), which Steps allow, in CLASSIC with REAL. `3*4` gave 12. × first on a line showed `Ans*` at once, and `Ans*2` gave 24. The negation key, then 2, gave ⁻2. The subtraction key first showed `Ans-` at once, and `Ans-2` gave ⁻4. So what was written from memory was right, and calc's `-2`, which is always minus 2, is an intended difference (rule S2) | Pass: recorded, on an emulator | [Entries](evidence/u14.1-2026-12-15.txt), [screens](evidence/u14.1-2026-12-15.png) |
| U9.4 | 2026-12-15 | cfa0548 | Done by Claude Code with U14.1, on the TIHub online emulator of a TI-84 Plus CE (OS 5.3.0.0037), which Steps allow, in CLASSIC with REAL. `5→A` gave 5 and `A²` gave 25. STO→ first on an empty line showed `Ans→`, and `Ans→B` gave 25, as in calc. Also: `C`, with nothing stored in it, gave 0, where calc reports an unknown name on purpose (rule R11); and after the error of `1/0→A`, A was still 5, as in calc | Pass: recorded, on an emulator | [Entries](evidence/u14.1-2026-12-15.txt), [screens](evidence/u14.1-2026-12-15.png) |
| U10.2 | 2026-12-15 | cfa0548 | Done by Claude Code with U14.1, on the TIHub online emulator of a TI-84 Plus CE (OS 5.3.0.0037), which Steps allow, in CLASSIC with REAL. In SCI FLOAT, `1234.5678` gave 1.2345678ᴇ3; in ENG FLOAT, `12345` gave 12.345ᴇ3; in NORMAL FIX 2, `1/3`, `2/3` and `1.005` gave 0.33, 0.67 and 1.01: the same digits as calc. In NORMAL FLOAT, `.0002` gave 2ᴇ⁻4 where calc shows `0.0002`; `.001` gave 0.001 and `.0009` gave 9ᴇ⁻4, so the TI-84 changes to scientific notation below 0.001, and calc, on purpose, below 0.0001 (D18) | Pass: recorded, on an emulator | [Entries](evidence/u14.1-2026-12-15.txt), [screens](evidence/u14.1-2026-12-15.png) |
| U12.1 (TI-84 part) | 2026-12-15 | cfa0548 | Done by Claude Code with U14.1, on the TIHub online emulator of a TI-84 Plus CE (OS 5.3.0.0037), which Steps allow, in CLASSIC with REAL. With 2 in X, `1/2X` gave 1, `6/2(1+2)` gave 9, `2^3(2)` gave 16, `(1+2)3` gave 9 and `X(3)` gave 6, the same as calc (U12.2): a left-out `*` is done at the level of × and ÷, from the left (choice A), as the guidebook says. Also: with 5 in A, `A2` gave 10, where calc reports an error on purpose (rule R9) | Pass: recorded, on an emulator | [Entries](evidence/u14.1-2026-12-15.txt), [screens](evidence/u14.1-2026-12-15.png) |
| U13.2 (TI-84 part) | 2026-12-15 | cfa0548 | Done by Claude Code with U14.1, on the TIHub online emulator of a TI-84 Plus CE (OS 5.3.0.0037), which Steps allow, in CLASSIC with REAL. `2(3+4` gave 14, `√(16` gave 4 and `(1/3►Frac` gave 1/3, the same as calc (U13.1), so the TI-84 adds the missing `)` before ►Frac too; `2(3+4→C` gave 14 | Pass: recorded, on an emulator | [Entries](evidence/u14.1-2026-12-15.txt), [screens](evidence/u14.1-2026-12-15.png) |
| U14.1 | 2026-12-15 | cfa0548 | Done by Claude Code on the same emulator. 116 entries: 101 the same, 15 different, all on purpose ([the tables](#comparison-with-a-ti-84-u141)); no bug was found. New in this comparison: after an error `Ans` keeps its value on both; a new calculator starts with `Ans` = 0, RADIAN, NORMAL and FLOAT, as calc does; `999998/7►Frac` is a fraction and `1000000/7►Frac` a decimal, so the TI-84 also stops at 6 digits in the numerator (U11.2 had not checked that). Also on that day, 20,000 random expressions were calculated by calc and by a Python program that Claude Code wrote for this: 17,953 results and 2,047 errors, and no disagreement. That program was temporary and is not in the repository | Pass, on an emulator | [Entries](evidence/u14.1-2026-12-15.txt), [screens](evidence/u14.1-2026-12-15.png) |
| U14.4 | 2026-12-15 | 2ec8dd9 | Done by Claude Code from a new clone of the GitHub repository, with an empty home folder, on a Mac that already had the compiler, CMake and Git: the README's part about getting them was not tried. All 58 tests passed; both examples printed exactly what the README shows; calc was installed in `~/.local/bin` of that home folder and found through the README's PATH line; started again in another folder, calc listed `6*7 = 42`, and nothing was written in that folder | Pass | [Commands and output](evidence/u14.4-2026-12-15.txt) |
| U15.4 (TI-84 part) | 2026-12-15 | 03b609a | Done by Claude Code on the TIHub online emulator of a TI-84 Plus CE, which Steps allow, in CLASSIC with REAL and RADIAN. 17 entries: 16 the same as in calc; `Y1` alone gave 23 with 5 in X, where calc reports an error on purpose (choice C1; [the table](#functions-on-a-ti-84-u154)). In the first run some keys were lost, which showed on the screen, and three entries were typed again | Pass: recorded, on an emulator | [Entries](evidence/u15.4-2026-12-15.txt), [screens](evidence/u15.4-2026-12-15.png) |
| U16.4 (TI-84 part) | 2026-12-16 | fc686ea | Done by Claude Code on the TIHub online emulator of a TI-84 Plus CE, which Steps allow, in CLASSIC with REAL and RADIAN. The three tables have the same numbers as calc's in all 132 cells, as far as the TI-84 shows them; a step of 0 is an error on both. With a function that uses itself, the TI-84 shows no table at all, where calc leaves out only that function, on purpose ([the comparison](#tables-on-a-ti-84-u164)). The emulator's pane closed once, and the functions were typed again | Pass: recorded, on an emulator | [Cells](evidence/u16.4-2026-12-16.txt), [screens](evidence/u16.4-2026-12-16.png) |
| U17.2 (TI-84 part) | 2026-12-17 | 0f5b28c | Done by Claude Code on the TIHub online emulator of a TI-84 Plus CE, which Steps allow. Every pixel of the TI-84's four curves is within 2 pixels of calc's. Two differences: `1/x` goes on to the edge of the window only in calc, and calc's `tan(x)` has vertical lines, a known limit until step 18 ([the comparison](#graphs-on-a-ti-84-u172)) | Pass: recorded, on an emulator | [Numbers](evidence/u17.2-2026-12-17.txt), [pictures](evidence/u17.2-2026-12-17.png) |
