# AS_CSC_FINAL: Calculator

A command-line calculator written in C++23. It started as an AS Computer Science final
project in November 2026; the goal now is simply a good calculator, built in stages toward a
TI-84-style graphing calculator (see `docs/03-roadmap.md`).

**What it does now** (2027-01-02): a Mac app, [Calc.app](#the-mac-app), where you write
mathematics as on paper and the graph is drawn while you type, with tables, points,
formulas that are fitted to them, probabilities, systems of equations and matrices. Results,
formulas and graphs can be copied into homework, or the whole sheet printed. And stage 1,
a scientific calculator for the terminal, with the first parts of stage 3: functions, tables and
graphs.
The list below is the terminal program.

- Arithmetic, powers, parentheses and numbers such as `2.5e-3`, worked out in the order that
  mathematics uses: `2^3^2` is 512 and `-2^2` is -4.
- `sqrt`, `cbrt`, `root`, `abs`, `exp`, `ln`, `log`, the trigonometric functions and their
  inverses in radians or degrees, and the constants `pi` and `e`.
- `Ans`, the last result, and variables: `5->A` stores 5 in `A`.
- Functions of x, as on a TI-84's Y= screen: after `Y1=x^2-2`, `Y1(3)` is 7, and one function
  can use another. `:table` shows their values for many x, and `:graph` draws them and shows
  the picture in your browser.
- Results as decimals, in scientific or engineering notation, with a fixed number of
  decimals, or as fractions: `0.75>Frac` shows `3/4`.
- Typing as on a TI-84: `2pi` and `2(3+4)` multiply, a `)` missing at the end is added, and a
  line that starts with `*` goes on from `Ans`. The symbols `π √ × ÷ − → ►` work too.
- In a terminal, the arrow keys edit the line, and Up brings back earlier lines.
- An error says what is wrong and marks the place, and the program keeps going.
- The calculations, variables and functions are saved and come back the next time. A damaged
  save file is noticed and never overwritten.

`:help` in the program lists all of this. The results have been compared with a TI-84 Plus CE
emulator ([the comparison](docs/tests.md#comparison-with-a-ti-84-u141); the differences are
[below](#differences-from-a-ti-84)). One part of stage 1 is still to do: a trial by someone
who has never used the program. The next steps are in the Mac app
([the plan, in Chinese](docs/07-mac-app.md)); the terminal program stays as it is.

## Requirements

- macOS or Linux.
- A C++23 compiler. Tested on macOS 27 (arm64) with Apple clang 21 from Command Line Tools
  27.2, including the `asan` preset. With the older Command Line Tools 26.2 on macOS 27, the
  debugger crashed and AddressSanitizer programs hung. GitHub Actions also builds and tests
  the project on Ubuntu (GCC 15.2) and macOS (Apple clang 21), and runs AddressSanitizer and
  UBSan on Ubuntu; all three jobs passed for commit a856d67 on 2026-12-04.
- CMake 3.25 or newer.
- For the Mac app: macOS 14 or newer and `swiftc`, which comes with the Command Line Tools
  (tested with Swift 6.4.2 on macOS 27). On Linux the app is not built.
- Git, to download the code.
- A browser, for graphs. On Linux, calc opens it with `xdg-open`; that was only tested with a
  stand-in for that program.
- Network access the first time you configure: CMake downloads the Catch2 test framework
  (v3.16.1). To build only the program without network access, add `-DBUILD_TESTING=OFF` to
  the configure command.

On a Mac, `xcode-select --install` installs the compiler and Git, and CMake comes from
[cmake.org](https://cmake.org/download/) or, with Homebrew, from `brew install cmake`.

## Build, test and run

Download the code and go into its folder. Every command below is run there:

```bash
git clone https://github.com/Gavin20080521/AS_CSC_FINAL.git
cd AS_CSC_FINAL
```

Then build the program, run its tests and start it:

```bash
cmake --preset debug
cmake --build --preset debug
ctest --preset debug
build/debug/apps/cli/calc
```

The first three commands can also run as one: `cmake --workflow --preset debug`.
`cmake --workflow --preset asan` does the same with AddressSanitizer and UBSan.

Type an expression and press Enter. `:history` lists the saved calculations, `:vars` the
variables and `:funcs` the functions, `:table` shows the functions' values for many x, `:graph`
draws them, `:mode` shows the angle and display modes (`:mode deg`, `:mode sci`, `:mode fix 2`
and the like change them), `:help` lists the commands and keys, and `:quit` (or Ctrl-D on an
empty line) exits.

In a terminal, the line can be changed before you press Enter:

| Key | What it does |
|---|---|
| Left, Right | move the cursor |
| Home, End, or Ctrl-A, Ctrl-E | go to the start or the end of the line |
| Backspace, Delete | delete the character before or under the cursor |
| Up, Down | go through earlier lines: the calculations restored from the session file, then every line typed in this run, errors too |
| Ctrl-C | drop the line and start a new one; calc keeps running |
| Ctrl-D | on an empty line: exit |

If Home and End do nothing (in macOS's Terminal they may scroll the window instead), use
Ctrl-A and Ctrl-E. Input from a file or a pipe is read as before, with no prompt and no line
editing.

Example, with the input piped in from a file instead of typed:

```text
$ printf '1+2*3\n1+2 junk\n1/0\n(1+2)*3\n' | build/debug/apps/cli/calc
Calculator. Type an expression such as (1+2)*3, or :help.
Calculations will be saved in '~/.local/share/calc/session.txt'.
= 7
Error: Unknown name 'junk'
  1+2 junk
      ^^^^
Error: Division by zero
  1/0
    ^
= 9
```

The second line is different when the session file already exists: then the program says how
many calculations it restored.

With `--echo`, calc also prints each input line after a `> ` prompt, so that the output reads
like the same input typed in a terminal:

```text
$ printf '1+2*3\n1/0\n' | build/debug/apps/cli/calc --echo
Calculator. Type an expression such as (1+2)*3, or :help.
Calculations will be saved in '~/.local/share/calc/session.txt'.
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
- F5 and Run calc save in `calc-session.txt` in the repository folder (Git ignores it), not in
  your own session file: the program you are changing may save lines that the `calc` you
  installed cannot read yet.

## Install

To run `calc` in any folder, build the release version and install it in `~/.local/bin`:

```bash
cmake --preset release
cmake --build --preset release
cmake --install build/release --prefix ~/.local
```

Only the program is installed, as `~/.local/bin/calc`. After the code changes, run the three
commands again; until then `calc` is the version you installed last. To uninstall, delete
`~/.local/bin/calc`; your session file stays in `~/.local/share/calc/`.

Then open a new terminal window and run `command -v calc`. If it prints nothing, the shell
does not look in `~/.local/bin` yet. With zsh, the default shell on macOS, add this line at
the end of `~/.zshrc` (with bash, `~/.bashrc`) and open a new terminal window:

```bash
export PATH="$HOME/.local/bin:$PATH"
```

The installed `calc` and the one in `build/` use the same session file unless you give
`--session`. A build of unfinished work may save lines that the installed `calc` cannot read
yet; the installed `calc` would then treat your session file as damaged. To try such a build
in the terminal, add `--session calc-session.txt`, as F5 does.

## The Mac app

Calc.app has a sheet on the left and a graph on the right, and a small window that Control-Option-C
opens over any other app. Write mathematics as on paper, one thing on each line, and the answer
appears while you type:

```text
f(x) = x^3 - a x        drawn
a = 3                   gets a slider
f(2)                    2
sqrt(18)                3√2 ≈ 4.242640687
f'(x)                   3x^2 - a, drawn too
x^2 = a                 x = −√3 ≈ −1.732050808 and x = √3 ≈ 1.732050808, on two rows
∫(f(x), 0, 2)           −2, and the graph shades the area
radius = 3.7            gets a slider too
pi radius^2             43.00840343
y = m x + b             "m and b are not defined", with buttons that add them as sliders
```

Names can be as long as you like, the lines can come in any order, and a change to one line
changes every line that uses it.

At the top, the angles can be switched between radians and degrees; `sin(30°)` is 1/2 with
both, and Option-Shift-8 types °. In radians, `sin(30)` says "30 radians, not 30°", with a
button that writes the ° and one that switches to degrees; in degrees, `sin(pi/6)` says the
opposite. `asin(1/2)` gives π/6 ≈ 0.5235987756 = 30°. In degrees, a graph with `sin(x)` shows x
from −360 to 360 until you move it.

The button in the lower left corner, or Command-K, opens a keypad like that of Desmos: the signs
and functions one needs most, the digits, and ABC for the letters. Its key Functions lists the
others by topic, from powers and roots to matrices and vectors, below the names that your sheet
defines. The keys type where the cursor is, also in a table and at the ends of a slider, and each is
a sign or a name of its own: sin behind an a is a times sin. Normal, Binomial and the other
distributions write `X ~ N( )`, and you type the numbers.

Every line is set as in a textbook, also the one you are typing: what you see is what is
calculated. `/` opens a fraction, `^` an exponent, `sqrt` a root and `int` an integral, with an
empty box where something is missing. `+`, `-`, `=` and `,` leave them by themselves, so
`1/3+1/4` is two fractions; a space, the Right arrow or the closing `)` leaves them earlier.
Letters go where a textbook has them: `1/2x` is half of x, `(x+1)/2a` has 2a below, and
`e^2x` is e to the 2x. A `)` that you have not typed yet is gray, and need not be typed.

After two letters of a name, a list under the line offers the names that begin with them: first
those of your sheet, with their values and formulas, then the ones that every sheet knows, such as
√. Tab types the first one. The Down and Up arrows choose another, and then Return types it too;
so does a click. As long as you have chosen none, Return starts a new line as always. Esc closes
the list. `30de` and Tab give 30°.

A line without a result says why, and what is wrong in it is red: `5/(2 - 2)` has a red
denominator and says "Division by zero, because 2 − 2 is 0". Where the app can guess what you
mean, a button writes it: 1000 for `1,000`, 1/cos(x) for `sec(x)`. A line that is not finished
says nothing while the cursor is in it.

Results are exact where a textbook writes them exactly: `1/3 + 1/4` gives 7/12 ≈ 0.5833333333,
`sin(pi/4)` gives √2/2 ≈ 0.7071067812, `1/4 - 5/2` gives −9/4 = −2.25. A line with a decimal
point, such as `2.5 * 3`, or one that uses such a line, gets only the decimal, as `pi radius^2`
does above. The points on the graph are exact too, as in (√3, 0).

Command-C copies the result of the line with the cursor: 4.34932945 of `stdev(L)`, which is
√681/6 ≈ 4.34932945. The sign ⧉ at the end of the line, and a right click, have the rest: the
exact result, the number with 0 to 4 decimals, and the whole line as a picture, as an equation for
Word, or as LaTeX. The cells of a table are pasted as a table. The first button at the lower right
of the graph, or Shift-Command-C, copies the graph drawn for paper: white, and with letters that one
can read in an essay. Export Graph… in the File menu saves it as a PDF or a PNG.

Command-P prints the whole sheet: its name, each line with its result, the tables and the graph, in
black on white. Export as PDF… in the File menu puts the same pages into a file. The first time,
macOS may ask whether Calc may find devices on the local network, because its Print panel looks for
printers there. Calc itself does not use the network.

At the ends of the axes are their names: x and y, or the t of `h(t) = …`, or the headings of the
table that the graph shows, such as t (s). A click on one changes it.

A line with one `=` that is not a definition is an equation, and the sheet solves it: each
solution on a row of its own, from small to large, exact where it can be. `2x^2 + 3x - 7 = 0`
gives x = (−3 − √65)/4 ≈ −2.765564437 and x = (−3 + √65)/4 ≈ 1.265564437, and
`sin(x) = 1/2` gives x = π/6 + 2kπ and x = 5π/6 + 2kπ for every whole number k. After a comma,
a range such as `0 ≤ x ≤ 2pi` (or `0 <= x <= 2pi`) keeps the solutions in it. A polynomial has
all its real solutions. Other equations are searched from −1000 to 1000, more closely next to a
pole, a corner or an end of the curve, and farther out in larger and larger steps, so
`ln(x) = -10`, `1/(x - 500) = 1000` and `ln(x) = 20` have their solutions too. If there are too
many to list, the line asks for a range. Without x, an equation solves for the one name that has
no value (`2r + 3 = 11` gives r = 4); with nothing to solve for, it says whether it is true
(`2^10 = 1024`). The graph draws a dashed line at each solution for x, so `x = 2` is a vertical
line. The next line goes on from a solution, if there is only one: `*2` or `h(Ans)`.

Command-D (in the Math menu), or the button d/dx beside a curve, adds its derivative on
the line below, with its formula as a textbook writes it, and its curve: `f'(x)` below
`f(x) = x^2`, `h'(t)` below `h(t) = 5t`, `y'` below `y = x^2`, and `(x^2)'` below `x^2`. The line
of the curve stays as you wrote it. On `f'(x)` it adds `f''(x)`. `f'(2)` and `y'(2)` are slopes at
2, and `f'` and `y'` can be used in other lines: `y' = 0` finds where y is flat. With more than one
`y = …`, y is the nearest one above.

`∫(x^2, 0, 1)` is a definite integral, set as ∫₀¹ x² dx, with the value 1/3 ≈ 0.3333333333.
Option-B types ∫, and `int(x^2, 0, 1)` is the same; `dx` may be written after what is
integrated, or left out. Without x, it is over the one name that has no value
(`∫(4.9t^2, 0, 2)`); below `y = x^2`, `∫(y, 0, 1)` is ∫₀¹ y dx. The ends may be names, `pi` and sliders. The digits that are shown are
right: ten of them, or fewer where the parts above and below the x axis almost cancel, as for
`∫(sin(x), 0, 6.28)`. When not even those can be calculated, the line says so, and
`∫(1/x, 0, 1)` says that the integral is infinite. The graph shades the area between the curve
and the x axis, or between the two curves of `∫(f(x) - g(x), 0, 1)`, in the color of the line.
Command-I, or the button ∫ beside a curve, adds its integral between two zeros that the graph shows
next to each other, near its middle, or from 0 to 1. A line under it says where the ends come
from. The lower end is selected: type another one, then Tab, and the upper one. Or drag the edges of
the area on the graph.

A line such as `a = 3` has a slider. A click on one of the numbers at its ends changes it, and
`2pi` works there too. While the line is chosen, "step" is beside the slider: with 0.5 it stops
at every half. ▶ moves it to and fro until you click there again, type or drag.

The button Table above the lines adds a table, with the columns x and y to start with. Or copy
columns from Numbers, Excel or a web page, and paste them. The table button beside a curve makes
one with its values: x from … to … step …, which you can change. A heading can have a unit that
does not count, as `t (s)` or `v / (m/s)`; under one that is a formula, such as `v^2`, `1/u` or
`f(x)`, the whole column is calculated. A cell can be a formula too, such as `pi/6`. The graph
shows the numbers as points, in the color of the dot in their heading, and a click on that dot
hides them. `(2, 3)`, `P = (2, 3)` and `(a, f(a))` are points as well, and move with the sliders.

Under a table with the columns t and v, the line `v = u + a t` finds the u and the a with which it
fits the points best. It shows them with R², and r for a straight line, and the graph shows the
curve. Other formulas work the same way, such as `T = 2pi sqrt(L/g)` or `1/v = 1/f - 1/u`, and you
need not guess where to start. A letter that has a value keeps it: with a line `u = 0`, only a is
found. Then `v(6)`, `v'(6)` and `∫(v(t), 0, 4)` use the formula. If you do not know which one to
write, two buttons are under the table: "Fit a Line" writes that line, and "Fit a Curve" lists 11
formulas with how well they fit, and the graph shows the one under the pointer. "Copy the Formula"
copies a fit with its numbers, and "Add Residuals" adds a column with what it leaves over at each
point. `a b^x`, `a e^(k x)` and `a x^n` are fitted by the logarithm of y, as on a TI-84 and in
Excel; "Fit y Itself" is the other way. Where the points cannot decide a number, the line says why.

The button Distribution above the lines lists nine distributions, with what each is for, and the
graph shows the one under the pointer. A click adds two lines, such as `X ~ N(0, 1)` and
`P(-1 < X < 1)`; the first number is selected, and Tab goes on to the next. Or type
`X ~ N(100, 15)` yourself. The second number is the standard deviation, as on a TI-84; for books that
write the variance there, "15 Is the Variance" changes it. `P(85 < X < 115)` is 0.6826894921, and
the graph shades that part under the bell curve; its edges can be dragged. `P(X < a) = 0.95` finds
a = 124.6728044, and with `X ~ N(100, s)`, `P(X < 120) = 0.9` finds s. `X ~ B(10, 1/4)` has bars, and
`P(X = 3)` is 0.2502822876. A P( ) is a number like any other, as in `1 - P(X = 0)`, and `Z` is
N(0, 1) if no line says something else. `E(X)`, `Var(X)` and `stdev(X)` work too, and so do the
functions of a TI-84, such as `normalcdf(85, 115, 100, 15)`. `5!`, `10 nCr 3` and `10 nPr 3` count.

`L = [3, 5, 8, 13]` is a list, and `[1...10]` and `[1, 3, ..., 21]` are too. What a line does with a
list, it does with each of its numbers: `2L + 1` is [7, 11, 17, 27]. `L[2]` is the second number.
A column of a table is a list as well, so `mean(v)`, `v/2` and `sum(x*y)` work. There are `mean`,
`median`, `mode`, `sum`, `prod`, `count`, `min`, `max`, `Q1` and `Q3`; `stdev` and `var` are those of
a sample, divided by n − 1, and `stdevp` and `varp` those of a population, divided by n. A second
list says how often each number is there, as in `mean(x, f)`.

The button Statistics under a table, or x̄ beside a list, adds a line `stats(v)`, which shows all of
these numbers. Two buttons under it draw them. `histogram(v, 5)` has bars that are 5 wide: change the
5 and it is drawn again. `boxplot(v)` is below the x axis, with those of other columns under it to
compare them, and numbers far away from the box are points of their own. When some cells of a
table are chosen, their count, sum and mean are below it.

`i` is the imaginary unit, unless a line or a column has that name. `(2 + 3i)(1 - i)` is 5 + i, and
the gray line below says the same in polar form. `sqrt(-4)` is 2i, with a note that it is not a real
number. `|z|`, `arg(z)`, `conj(z)`, `re(z)` and `im(z)` work as in a textbook. A polynomial
equation without real solutions shows the complex ones: `x^2 + 2x + 5 = 0` gives x = −1 ± 2i. If it
has both, as `x^3 = 8` does, a button shows the others too. An equation about z shows all of them at
once, and the graph has a point for each, as it has for `w = 3 + 4i`.

An equation with x and y is a curve if y is in it only to the first power, as in `2x + y = 5` and
`x y = 6`. Two or more equations in one line are a system: `2x + y = 5, x - y = 1` is set as two
rows behind a brace, and gives x = 2 and y = 1. Each name without a value is an unknown, and there
can be many, each to the first power. If there is no solution, or if there are infinitely many, the
line says so, with x = 2 − y for the second.

The button Matrix above the lines opens small squares. Click on the one for 2 × 3, and there is a
line `A =` with empty boxes; Tab goes from one to the next. If you type it yourself, a comma starts
the next number and a semicolon the next row, as in `A = [2, 1; 1, -1]`; `[[2, 1][1, -1]]`, as on a
TI-84, works too. `A B`, `2A`, `A + B`, `A^2`, `A^-1`, `A^T` (or `transpose(A)`), `det(A)`, `rref(A)`
and `identity(3)` are calculated with fractions, as long as these do not get too long: `A^-1` is
[1/3, 1/3; 1/3, −2/3], and a determinant that is 0 is not 10⁻¹⁷. A list behind a matrix is a column,
so `A^-1 [5, 1]` is [2, 1]. Lists are vectors too, for `dot(u, v)`, `cross(u, v)` and `norm(u)`. If
something cannot be calculated, the line says why: "A has 3 columns, but B has 2 rows".

On a Mac, the build commands above also build the app, as `build/debug/apps/mac/Calc.app`.
To put the faster release version into Applications and open it:

```bash
cmake --preset release
cmake --build --preset release
ditto build/release/apps/mac/Calc.app /Applications/Calc.app
open /Applications/Calc.app
```

| In the sheet | What it does |
|---|---|
| Return | a new line below; at the start of a line, a new line above |
| Left, Right, or a click | one sign to the left or right, also into fractions, exponents and roots |
| Up, Down | from a denominator to its numerator and back; otherwise the line above or below |
| Tab, Shift-Tab | the next or the previous empty box, or box of a matrix, or the other end of an integral, or the next number of `X ~ N(0, 1)` or of a P( ); if there is none, the next or the previous line |
| Tab, or Down, Up and Return, in a list of names | types the first name, or the one that you choose |
| Command-C, or ⧉ | copies the result, in an empty line that of the line above; ⧉ has other forms of it, and the whole line |
| Control-Option-C, in any app | opens the small window, see below |
| Shift with the arrows, a drag, a double click, Command-A | selects; then `(`, `/`, `^` or √ takes what is selected into parentheses, above a fraction line, and so on |
| Backspace | deletes one sign; behind a fraction, the last one in it |
| Backspace at the start of a line | joins it to the line above; an empty line is deleted |
| Command-Z, Shift-Command-Z | undo and redo: a number, a name or a sign at a time, and also slider drags, deleted lines and the switch between radians and degrees |
| Command-D | the derivative of the curve on this line, on a new line below |
| Command-I | the integral of the curve on this line, between two zeros that the graph shows, on a new line below; on `X ~ N(100, 15)`, a probability |
| Command-T | a table of the curve on this line, or an empty table, below |
| Command-K, or the button in the lower left corner | opens and closes the keypad |
| Option-Up, Option-Down | on a line with a slider: one step more or less, or a hundredth of its range |
| the arrows, Tab, Return in a table | to another cell; Return in the last row adds a row |
| typing in a table | replaces the cell; a double click changes a part of it, and Backspace empties it |
| Shift with the arrows, or a drag, in a table | chooses cells; Command-C copies them so that Word, Numbers and Excel can paste them, and Command-V pastes from there. The ⧉ beside the table copies all of it |
| a right click in a table | adds and deletes rows and columns; on a heading, it also makes the column the horizontal axis or connects its points |
| a click on the colored dot, or Shift-Command-H | hides what the line draws on the graph, or shows it again; the line still counts for the others. The View menu, and a right click on the dot, also have Hide All Others and Show All on Graph |
| Esc | closes the list of names; without one, leaves the line |

| On the graph | What it does |
|---|---|
| drag beside the curves, or two fingers on a trackpad | moves the graph |
| pinch, or the mouse wheel | zooms, keeping the point under the pointer where it is |
| Command-+, Command-−, or the buttons in the corner | zoom in or out at the middle |
| Command-0 | the standard view: 0 in the middle, the same scale on both axes; or all the points of a table, if they need another |
| Option-Command-0 | fits the points and, from top to bottom, the curves |
| Shift-Command-C, or the button ⧉ in the corner | copies the graph for an essay |
| a click on the name of an axis | changes it, to `t (s)` or Height (m); Tab goes to the other one. An empty name is none |
| the pointer on a curve | shows its value and its slope there, with the tangent; a click chooses its line |
| drag on a curve | moves the point along the curve |
| the dots on the graph | zeros, maxima, minima and crossings of the chosen curve, or of all curves when no line is chosen (small dots when there are many curves); the pointer on a dot says what it is and where, a click keeps that label on the graph |
| a point of a table | the pointer on it says its coordinates and its row, and a click chooses that row |
| a point of `w = 3 + 4i`, or of a solution for z | the pointer on it shows the number |
| a dashed line | a solution of an equation; the pointer on it says which, as x = √2 ≈ 1.414214, and a click chooses its line |
| the curve or the bars of `X ~ …` | the pointer shows P(X < 110) and P(X > 110), or for a bar P(X = 3), P(X ≤ 3) and P(X ≥ 3) |
| a histogram or a box plot | the pointer on a bar shows its range and how many numbers are in it, and on a box its five numbers |
| a shaded area | an integral; the pointer in it shows the value, and the area too when a part is below the x axis, or says why there is no value. Or the P( ) of the line that was chosen last |
| drag an edge of a shaded area | moves that end of the integral to a round number, or onto a zero, maximum, minimum or crossing nearby, written exactly, as `sqrt(3)`; an end written with a name, such as `b`, is moved by its slider |
| a click beside the curves | chooses no line |

For another exercise, Command-N or the name at the upper left of the graph gives you a new sheet,
where f(x) can be something else. A click on that name opens the list of all sheets, the last one
at the top, with their first lines; the ⋯ there renames, duplicates and deletes. A deleted sheet
goes to the Trash, and until the list is closed, Undo brings it back. Each sheet has its own graph,
angle unit and undo.

Control-Option-C opens Quick Calc in any app: a small window over the others, for a number that you
need in your homework. Type `0.17*86` and press Command-C: the result is copied, the window closes,
and Command-V puts 14.62 where the cursor still is in your essay. Control-Option-C, Esc or × close
it too. After a click into your essay it stays there, to copy from it by hand. Its lines are a sheet
of their own, which is still there the next time; the trash can empties it. If a line uses a name
that only the sheet in the large window has, the button "Add h(t) = …" takes it over. ⤢ makes a
sheet of the large window out of the lines, with a graph, and the button beside the trash can opens
the keypad.

When you close the large window, Calc stays in the menu bar as √x, so that Control-Option-C goes on
working. A click on √x opens the small window, and a right click has Open Calc, Settings… and Quit
Calc; Command-Q quits, too. Settings (Command-comma) has another shortcut instead of
Control-Option-C, a switch for √x (without it, Calc quits when you close its window), and Open at
Login.

A sheet is saved by itself half a second after each change, with the view of the graph and
the angle unit: each one is a file in
`~/Library/Application Support/io.github.gavin20080521.calc`. A file that the app cannot read is
kept under another name, and the app starts with a new sheet. If the sheet cannot be saved, for example because the disk is full, a note above the
lines says why, with the buttons Try Again and Copy All Lines; it goes away when a save
works again, and until then quitting asks first. While a line has the cursor, the app types
with Latin letters, even if a Chinese input method is on, and switches back afterwards.

`Calc.app/Contents/MacOS/Calc --self-test` opens the window without showing it and checks
typing in formulas, the names that are offered, the keys, the keypad, sliders, tables, fits,
undo, exact results, equations, derivatives, integrals, probabilities, lists, complex numbers,
matrices, copying, printing, several sheets, Quick Calc, the graph's mouse and trackpad handling,
its points, the names of its axes and saving; `ctest` runs it as the tests `mac_app.1` to `mac_app.9`.
`--snapshot picture.png` draws the window into a picture.

The app is signed only on the Mac that built it. Copied to another Mac, it is blocked the
first time: open System Settings, Privacy & Security, and click Open Anyway.

To work on the app, start with [apps/mac/README.md](apps/mac/README.md): where its code is, how
to build, test and look at it, and the traps found so far.

## Saving and restoring

- After every successful calculation, and whenever a function, a mode or the window of graphs
  changes, all of these, the history and the variables are saved in your session file,
  `~/.local/share/calc/session.txt`. There is one for each user, the same whichever folder
  calc runs in, and calc creates its folder the first time. When the environment variable
  `XDG_DATA_HOME` is set to an absolute path, the file is `$XDG_DATA_HOME/calc/session.txt`
  instead. `--session FILE` chooses another file. Errors are not saved. Messages write your
  home folder as `~`.
- When neither `XDG_DATA_HOME` nor `HOME` is an absolute path, there is no default session
  file: calc stops and asks for `--session`. If the folder cannot be created, calc says why,
  then calculates without saving.
- When the program starts, it restores the history, the variables, the functions, the angle
  mode, the display mode and the window of graphs from that file; `:history`, `:vars` and
  `:funcs` list the first three.
- The file is plain text. Each line between the first and the last holds one calculation:
  the type of the line (`entry`), the result, the expression and a checksum, with a tab
  between them. In degrees, a line `mode`, `angle`, `deg` with its checksum comes first; in
  radians, the default, there is no such line. In the same way, a display mode other than
  NORMAL FLOAT adds the lines `mode`, `notation`, `sci` (or `eng`) and `mode`, `decimals`, `2`
  (for FIX 2) after it, and a window other than -10 to 10 adds the line `window`, `-5`, `5`,
  `-3`, `3`. Each variable has a line `var` with its letter and its exact value,
  after those lines and before the calculations, sorted A to Z, then a to z. Each function
  has a line `func` after those, with the digit of its name and its text as it was typed, such
  as `func`, `1`, `x^2-2`. The last line says how many lines there are between it and the
  first:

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
  unchanged, and saves nothing until you type `:recover` (keep the calculations, variables and
  functions on the lines that passed the checks, plus the new ones) or `:reset` (keep only the
  new ones). Until then, the file's variables and functions are not used: `A` is an unknown
  name. Both first rename the damaged file to `session.txt.damaged-1` (or the next unused
  number), so it is never overwritten.
- After an update of the code, install calc again ([above](#install)): a calc from before
  2026-12-15 does not know the `func` lines, and one from before 2026-12-17 not the `window`
  line. It treats a file that has one as damaged.
- The last graph is in the same folder as the default session file: `graph.svg`, the picture,
  and `graph.html` and `graph.js`, the page that shows it.
- A file in the format used before 2026-12-08 (first line `calc-session 1`, without types and
  checksums) is still read; its expressions are checked by calculating them again. The next
  save writes the new format.
- Earlier versions of calc saved in `calc-session.txt` in the folder where they ran. calc does
  not move that file. To keep using it, run calc in that folder with
  `--session calc-session.txt`. To make it your session file instead, if
  `~/.local/share/calc/session.txt` does not exist yet, quit every calc program and run these
  two commands in that folder:

  ```bash
  mkdir -p ~/.local/share/calc && mv -n calc-session.txt ~/.local/share/calc/session.txt
  rm -f calc-session.txt.lock
  ```

  `mv -n` never replaces a file: if `calc-session.txt` is still there afterwards, the new
  place already had a session file, and nothing was moved.
- If the session path is a folder, or anything else that is not a regular file, the program
  says so at the start and leaves it alone: it calculates but saves nothing, `:recover` and
  `:reset` are refused, and nothing is renamed or created next to it. To save, start the
  program again with `--session` and a file name.
- Only one calc program at a time can save to a session file. Every calc started without
  `--session` uses the same file, so this includes two terminal windows that run calc at the
  same time. The first program to open the file locks `session.txt.lock` next to it. A second
  program on the same file is warned at the start: it can still calculate, but it saves
  nothing and cannot use `:recover` or `:reset`, and on exit it says how many calculations
  were not saved. To save in it, quit the first program, then start the second one again. The lock is released when a program ends,
  even if it crashes. The `.lock` file stays; delete it only when no calc program is running.

## What the calculator accepts

- Numbers: `12`, `1.5`, `.5`, `1.`, and scientific notation such as `2.5e-3`. An `e` or `E`
  directly after a number always starts an exponent, so `2e` is an error.
- Operators `+ - * / ^`, parentheses, and unary minus (`-2`, `--2`, `2*-3`). `^` is done
  first and from the right, as in mathematics: `2^3^2` is `2^(3^2)` = 512, and `-2^2` is
  `-(2^2)` = -4. An exponent can start with a minus sign: `2^-3` = 0.125. Then `*` and `/`
  are done, then `+` and `-`.
- Each `)` missing at the end is added, as on a TI-84: `2*(3+4` is `2*(3+4)` = 14 and
  `sqrt(16` is 4, and `:history` shows the line with the `)`. They go where the expression
  ends, which is before `->` and `>Frac` when the line has them: `(1/3->A` stores 1/3. A `)`
  too many is still an error: `(1+2))`.
- Functions: `sqrt(x)`, `cbrt(x)` (the cube root), `root(x, n)` (the n-th root, for a whole
  number n of at least 1), `abs(x)`, `exp(x)`, `ln(x)` (to base e) and `log(x)` (to base 10).
  The arguments go in parentheses, separated by commas: `sqrt(2)`, `root(8, 3)`. A root that
  is a whole number is exact: `root(1e6, 6)` is 10.
- Trigonometric functions: `sin(x)`, `cos(x)`, `tan(x)` and their inverses `asin(x)`,
  `acos(x)`, `atan(x)`. Angles are in radians at first; `:mode deg` switches to degrees and
  `:mode rad` back, and the mode is saved. In degrees, whole and quarter turns are taken off
  exactly, so `sin(180)` and `cos(90)` are 0, `sin(30)` is exactly 0.5 and `tan(45)` exactly
  1. In radians, an argument within its own rounding error of a multiple of pi counts as
  that multiple (up to 10^6), so `sin(pi)` and `cos(pi/2)` are 0, although the double `pi`
  is 1.2e-16 less than π. `tan` is undefined at the odd multiples of 90 degrees or pi/2, and
  `asin` and `acos` need x from -1 to 1.
- Constants: `pi` and `e`.
- `Ans`: the last result, also after a restart; 0 before the first one. A line that starts
  with `+`, `*`, `/` or `^` goes on from it, as on a TI-84: `*2` means `Ans*2`, and
  `:history` shows `Ans*2`. In a terminal, `Ans` appears as soon as the operator is typed on
  an empty line. A line that starts with `-` does not: `-2` is minus 2. `Ans` is the full
  result, not the 10 digits shown: after `2/3`, `Ans*3` is exactly 2.
- Variables: `5->A` stores 5 in `A` and shows `= 5`; then `A` can be used like a number, as
  in `A^2`. `->` stores the value of the whole line and comes at its end: `1+2->A` stores 3,
  and `A+1->A` adds 1 to A. A variable is one letter, `A` to `Z` or `a` to `z` (`A` and `a`
  are two variables), except `e`, the constant. A line that starts with `->` stores `Ans`:
  `->B` means `Ans->B`, and in a terminal `Ans->` appears as soon as `->` is typed on an
  empty line. A variable keeps its full value, not the 10 digits shown, and is saved with
  the history. A letter that was never stored is an unknown name, and when an error stops a
  line, nothing is stored. `:vars` lists the variables. The TI-84's `→` works too:
  `5→A`.
- Functions that you define: `Y1` to `Y9` and `Y0`, the ten of a TI-84's Y= screen.
  `Y1=x^2-2` defines Y1; then `Y1(3)` is 7, and it can be used like a number, as in
  `2Y1(3)+1`. `Y1=` with nothing after it deletes Y1, and `:funcs` lists them all. In a
  function, `x` is the number in the parentheses, and every other letter is a variable, with
  the value it has when the function is used. One function can use another: in `Y2=2Y1`,
  `Y1` means `Y1(x)`. In a line to calculate, `Y1` alone is an error that shows what Y1 is:
  write `Y1(3)`. Here upper and lower case do not matter: `y1` is `Y1`, and in a function `X`
  is `x`. A definition is not a calculation, so `Ans` and `:history` stay as they were. An
  error inside a function says in which one and for which x; a function that uses itself,
  such as `Y4=Y4(x)+1`, is an error when it is used.
- Tables of function values, like a TI-84's TABLE screen: `:table Y1 Y2 from -2 to 2 step 0.5`.
  Any part can be left out: without names it has all functions, without `from` it starts at 0,
  without `step` it goes in steps of 1, and without `to` it has 11 rows. The numbers can be
  expressions, as in `from 0 to 2pi step pi/6`, and `from 2 to -2` goes down. With
  `Y1=x^2-2` and `Y2=1/x`:

  ```text
  > :table Y1 Y2 from -1 to 1 step 0.5
    x     Y1     Y2
    -1    -1     -1
    -0.5  -1.75  -2
     0    -2     ERROR
     0.5  -1.75   2
     1    -1      1
  Y2, x = 0: Division by zero
  ```

  A cell with no value shows `ERROR` and does not matter to the others. The x are the decimals
  that you expect: in steps of 0.1 from -0.3, the fourth x is exactly 0. The values are in the
  display mode, so `:mode fix 3` makes a table narrower; x is not rounded. A table wider than
  80 columns is split. It is not a calculation, so `Ans` and `:history` stay as they were.
- Graphs, like a TI-84's GRAPH screen: `:graph Y1 Y2` draws these functions, and `:graph` all
  of them. The first one opens a page in your browser. Leave it open: it shows each new graph
  by itself, within a second or two. `:open` opens it again if you have closed it. This is
  what calc draws for `Y1=x^2-2`, `Y2=1/x` and `Y3=sqrt(x)`:

  <img src="docs/graph-example.svg" width="420" alt="The graphs of x^2-2, 1/x and sqrt(x), drawn by calc">

  `:window -5 5 -3 3` shows x from -5 to 5 and y from -3 to 3. The numbers can be expressions
  without spaces in them, such as `2pi`. `:window standard` is -10 to 10 again, as on a TI-84
  that was just switched on. If a function is not in the window at all, calc says which values
  it has, and which window shows it. Where a function has no value, its curve has a gap.
  `:graph Y1 as parabola.svg` also saves the picture in the folder where calc was started, or
  in another one: `as ~/Desktop/parabola.svg`. calc never replaces a file that it did not draw.
- Display modes, as on a TI-84's MODE screen: `:mode sci` shows results in scientific
  notation (`12345.678` as `1.2345678e4`), `:mode eng` in engineering notation, with an
  exponent that is a multiple of 3 (`12.345678e3`), and `:mode normal` the usual way again.
  `:mode fix 2` shows 2 decimals (`12345.68`), `:mode fix 0` to `:mode fix 9` that many, and
  `:mode float` as many as needed. Every mode shows at most 10 significant digits. A half
  rounds away from zero, on the shortest decimal that gives back the same double (the one in
  the session file): in FIX 2, `1.005` is `1.01` and `0.125` is `0.13`. The mode changes only
  what is shown, in results, `:history` and `:vars`: `Ans`, the variables and the session
  file keep the full values. The display mode is saved, like the angle mode.
- Fractions, like the TI-84's ►Frac: `>Frac` at the end of a line shows its result as a
  fraction. `0.75>Frac` shows `3/4`, `0.1+0.2>Frac` shows `3/10` and `2>Frac` shows `2`. A
  fraction has a numerator of at most 6 digits and a denominator of at most 4, and must
  match the result to about 14 significant digits; with no such fraction, the number is
  shown as usual, so `pi>Frac` shows `3.141592654`. It changes only how this one result is
  shown: `Ans`, the variables and the session file keep the number, and `:history` shows
  the line as a fraction again. `1/3->A>Frac` stores 1/3 in `A` and shows `1/3`, and
  `>Frac` alone on a line shows `Ans` as a fraction. Type `>Frac` with no space inside and
  with a capital F, or `►Frac`, as on a TI-84.
- Names are case-sensitive, except `Y1` to `Y0` and the `x` of a function: `PI` is an error,
  and the message suggests `pi`; `ans` suggests `Ans`, and `a` suggests `A` when only `A` has a
  value. Letters written together are split into the longest built-in names, as on a TI-84:
  `pie` is `pi` and `e`, and `exp` is the function `exp`; any other letter is a variable on its
  own, so `AB` is `A` times `B`.
- The `*` can be left out, as in `2pi`, `2(3+4)`, `(1+2)(3+4)`, `(1+2)3` and `AB`, but not
  before a number that follows a number or a name: `2 3` and `A2` are errors. A left-out `*`
  is done like a written one, at the same level as `*` and `/` and from the left, as on a
  TI-84: `1/2pi` is `(1/2)*pi`, so write `1/(2pi)` for 1 over 2π. An `e` right after a number
  still starts an exponent: `2e3` is 2000, and `2e` is an error (write `2*e`).
- Besides ASCII, seven symbols, which mean what their ASCII text means: `π` (`pi`), `√`
  (`sqrt`, so `√(16)` is 4), `×` (`*`), `÷` (`/`), `−` (the minus sign U+2212, `-`), `→`
  (`->`) and `►` (as in `►Frac`). They can be typed or pasted; on a Mac with the ABC or U.S.
  layout, Option-P types π, Option-V √ and Option-/ ÷. `:history` keeps them as typed. A line
  that starts with `×`, `÷`, `→` or `►` goes on from `Ans`, as one that starts with `*` does.
  Any other character that is not ASCII is an error that names it, such as `☃`; for a
  full-width character typed with a Chinese, Japanese or Korean input method, such as `（`,
  the message says which ASCII character to write. Numbers are ASCII only: write `2e-3`, not
  `2e−3`.

## Differences from a TI-84

On purpose, calc does not copy a TI-84 everywhere: where the two disagree, mathematics comes
first, and an input that is probably a mistake is an error instead of a number.

| Input | calc | TI-84 Plus CE |
|---|---|---|
| `2^3^2` | 512, from the right as in mathematics | 64 in CLASSIC mode, 512 in MATHPRINT |
| `0^0` | 1 | an error |
| `(-8)^(1/3)` | an error that suggests `cbrt(-8)` and `root(-8, 3)` | -2 |
| `root(8, 2.5)` | an error: the root must be a whole number | 2.29739671 |
| `-2` at the start of a line | always minus 2 | `Ans-2` with the subtraction key |
| `C`, with nothing stored in it | an error, which shows a typing mistake | 0 |
| `A2` and `2e` | errors that say how to write it: `A*2`, `2*e` | `A*2`, `2*e` |
| `0.0002` | `0.0002`; scientific notation starts below 0.0001 | 2ᴇ-4; it starts below 0.001 |
| `10^100` | `1e100`; numbers go up to about 1.8e308 | an error; they go up to about 1ᴇ100 |
| `Y1` alone on a line | an error that shows the definition and says to write `Y1(2)` | its value for the number stored last in X |
| A graph | a square, so `y=x` goes up at 45° in the standard window | a wide rectangle |
| The graph of `tan(x)` | has vertical lines where `tan(x)` jumps; a later step removes them | has none |

The [whole comparison](docs/tests.md#comparison-with-a-ti-84-u141) has 116 entries, with 17
more [for functions](docs/tests.md#functions-on-a-ti-84-u154), three
[tables](docs/tests.md#tables-on-a-ti-84-u164) and four
[graphs](docs/tests.md#graphs-on-a-ti-84-u172). They say how they were done: on an emulator, not
a real calculator.

## Limits

- At most 1000 bytes in one line, counting the `Ans` that a line starting with an operator
  gets in front and the `)` added at the end. `π`, `×` and `÷` take 2 bytes each, the other
  four symbols 3; the error message still says "characters".
- At most 64 levels of parentheses (function calls included) and minus signs.
- At most 256 operators in one expression.
- At most 10 functions. One calculation can use functions at most 10000 times, counting every
  use inside other functions, and functions inside each other can have at most 1000 levels of
  operators and calls together. Without these limits, a short line could run for years, or
  crash.
- At most 1000 rows in a table, and 100000 uses of functions in all of its cells, or in one
  graph.
- A graph has 601 points for each function, joined by straight lines. So `tan(x)` gets vertical
  lines that do not belong to it, and a function that changes very fast, such as `sin(1/x)` near
  0, is not drawn correctly there.
- At most 100 calculations in the history; the oldest is dropped. A session file larger than
  1 MiB is treated as damaged.
- Up and Down reach at most 1000 earlier lines. They are kept in memory only, not saved.
- Line editing needs macOS or Linux. If calc is killed with `kill -9`, the terminal may stop
  showing what you type: type `reset` and press Enter.
- Results are IEEE 754 doubles shown with up to 10 significant digits. Division by zero
  (including `0^-1`), overflow, a negative number to a power that is not a whole number
  (`(-8)^(1/3)`: use `cbrt(-8)` or `root(-8, 3)`), the square root of a negative number,
  the logarithm of a number that is not positive (`ln(0)`), an even root of a negative
  number (`root(-16, 4)`), and numbers outside the range of a double are reported as errors.
  A result too small for a double becomes 0 (`10^-400`). `0^0` is 1.
- `^`, `exp`, `ln` and `log` are computed by the C library, which may give a result that
  differs in the last binary digit between macOS and Linux; with 10 digits shown, this is
  rarely visible.
- The save-file lock only stops other calc programs, not other programs such as text
  editors. It has not been tested on network drives. Opening the same file under another name
  (a symbolic or hard link) gets around it: the two names then become two separate files.

## Documentation

- `docs/tests.md`: how the program is checked (automated tests, including transcript tests
  that read like terminal sessions) and the record of the checks done by hand.
- `docs/01-requirements.md` to `docs/04-first-loop.md`: planning and design notes, in Chinese.
  The stages are in `docs/03-roadmap.md`.
- `docs/05-development-plan.md`: steps 1 to 17, for stages 1 and 3, each with concrete goals and
  checks, in Chinese.
- `docs/06-classmate-trial.md` and `docs/06-trial-tasks.md`: how to run a trial with someone
  who has never used calc, and the tasks, in Chinese.
- `docs/07-mac-app.md`: the plan and the rules of the Mac app, steps 18 to 25, in Chinese.
- `docs/00-course-plan.md`: the original course requirements, kept as a record. They no longer
  shape the plan.

## Repository layout

```
libs/expr/     lexer, parser, syntax tree, evaluator, built-in functions and constants,
               Ans, variables and the user's functions as the evaluator sees them, number
               formatting (library calc_expr)
libs/graph/    functions at many x: tables, the curves of a graph, and the graph as an SVG
               picture (library calc_graph)
libs/session/  history, variables, functions, modes, window, session file, file lock,
               damaged-file recovery (library calc_session)
libs/sheet/    the sheet of the Mac app: lines read the way people write mathematics, names
               that lines share, formulas set as in a textbook, curves; a C interface for
               Swift (library calc_sheet)
libs/stats/    the numbers with which a formula fits points best, probability distributions, and
               what numbers have in common, such as their mean, for the Mac app (library
               calc_stats)
apps/cli/      the read-evaluate-print loop, the commands for tables and graphs, the page that
               shows graphs, line editing in a terminal and the default session file's
               location (library calc_repl), and the calc program
apps/mac/      the Mac app, Calc.app: its window, written in Swift with SwiftUI and AppKit;
               all the mathematics comes from calc_sheet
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
