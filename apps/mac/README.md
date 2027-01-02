# Calc.app: notes for whoever works on it

For the person or AI (Claude Code, Codex or ChatGPT) who continues the Mac app. What the app
should become, and how far it is, is in [docs/07-mac-app.md](../../docs/07-mac-app.md): §2 lists
the steps, §6 says which step is being done, what is finished and what is not. What the app
does for its user is in the main [README](../../README.md#the-mac-app). The project's rules for
AI tools are in `AGENTS.md` (Codex) and `CLAUDE.md` (Claude Code).

## How it fits together

All the mathematics is in C++, in the library `calc_sheet` (`libs/sheet`): it reads the lines,
works them out, sets them as formulas and finds the points of curves. Its tests are in
`tests/sheet_tests.cpp` and beside it. Swift reaches it through the C interface
`libs/sheet/c_interface/calc_sheet.h` (module `CalcSheetC`). The Swift code in `Sources/` only
shows things and handles the keyboard, mouse and trackpad:

| File | What it does |
|---|---|
| `CalcApp.swift` | Starts `--self-test`, `--snapshot` or the app; the windows, and which of them is open (`AppDelegate`): without one, Calc is only in the menu bar. Asks before quitting when a sheet cannot be saved |
| `Menus.swift` | The menus and their shortcuts: File, Edit with the copies of the chosen line, Insert with all functions of the keypad and a line between its parts, Math, View, Window, Help. They are for the small window while that has the keyboard |
| `QuickCalc.swift` | Quick Calc, the small window that ⌃⌥C opens over any app: opening and closing it, where it was (`QuickPlace`), its sheet, ⤢ into the large window. `QuickPanel` gets the keyboard without making Calc the active app |
| `QuickCalcView.swift` | How that looks: the bar with its buttons, the lines, the keypad |
| `Borrowing.swift` | Names that only the sheet in the large window has: the button "Add h(t) = …" under a line of Quick Calc (`BorrowedRow`). Which lines it takes over is decided in C++ (`borrowed.cpp`) |
| `BeyondWindow.swift` | Lists that reach beyond the small window: each has a window of its own (`ListPanel`) |
| `MenuBarIcon.swift` | √x in the menu bar, its menu, and the message under it when the window is closed for the first time |
| `SettingsView.swift` | The window Settings: the shortcut, the icon in the menu bar, opening at login (`LoginItem`) |
| `Shortcut.swift` | The shortcut that works in every app (`HotKey`), which keys it can be (`Shortcut.typed`), and the field where one types it |
| `OneCalc.swift` | Only one Calc is open for the same sheets (`Calc.lock`): a second one shows the first and ends, and a newer one asks the older one to quit |
| `Help.swift` | What the window "What You Can Write" has: topics with examples, as they are typed (`HelpTopic.all`), and its search (`HelpState`). The formulas and results beside them are calculated |
| `HelpView.swift` | How that window looks |
| `Sheets.swift` | All sheets: which one is in the window, a new one, a copy, renaming, the Trash and back, the list with its keys (`SheetList`). Each sheet is a file and has a `SheetModel` of its own, which stays in memory once it was in the window |
| `SheetListView.swift` | How that looks: `MainView`, the outermost view of the window, the button with the name of the sheet (`SheetButton`) and the list |
| `Sheet.swift` | Swift types around the C interface: `Sheet`, `LineInfo`, `Formula`, the rows and solutions of an equation (`ResultRow`, `Solution`), what the graph needs to shade an integral (`IntegralInfo`); exact coordinates (`Sheet.exactLabel`) and exact numbers to type (`Sheet.exactInput`) |
| `SheetModel.swift` | The state of one sheet: lines, colors (of curves, equations for x and integrals), the line with the cursor (`editor`) and what each key does to the sheet, the names that are offered (`names`), what the button beside a message changes (`correct`), undo and redo, sliders, ⌘D and ⌘I (which curve, and where the new line goes; the C++ writes its text), which ends a new integral has and why (`ends`, `endsHint`), dragging the ends of integrals, radians and degrees, what the buttons of a hint do (`writeHint`, `closeHint`), saving, and why it did not work (`saveFailure`) |
| `GraphModel.swift` | What is on the graph, as an extension of `SheetModel`: the colors of lines and of columns (`assignColors`, `columnDots`), what is hidden or connected (a `Drawing` is a line or a column of a table), what the graph shows until it is moved (`standardView`, see below), Zoom to Fit, which dot was clicked |
| `Storage.swift` | The file of a sheet: where it is, its format (`SavedSheet`), what happens to one that cannot be read or that ended the app twice while it was opened, or to one that cannot even be moved aside. The sheet of Quick Calc is `Quick.json`. `Calc.json` (`SavedState`, `Remembered`) says which sheet was in the window, where the small one was, and what the settings say |
| `SheetView.swift` | The left side: rows, results and the solutions of equations one under the other (`Shown`), messages (`problem` says when) with a button that puts the line right (`correction`), hints about results that were most likely not meant (`meant`: sin(30), u · v), sliders, "Add a slider", the buttons d/dx, ∫ and table beside each curve (`CurveButtons`), the buttons Distribution, Matrix and Table above the lines (`TopBar`) |
| `SliderSpan.swift` | The ends and the step of a slider: which it has, where it stops, what it writes into the line, what of it is kept (`SliderSettings`) |
| `SliderRow.swift` | How a slider looks: ▶, the ends, the slider, its step |
| `NumberField.swift` | A number that becomes a text field when it is clicked; the names of the axes use it too |
| `Copying.swift` | What other programs get: the copies of a line (`LineCopies`) and of a table (`CopiedTable`) with their menus, ⧉ and × at the end of a row (`RowEnd`), a formula or the graph as PDF and PNG (`Picture`, `GraphPage`), Export Graph… The texts come from C++: `copied.cpp`, and `markup.cpp` for LaTeX and MathML |
| `Printing.swift` | A sheet on paper: what is on which page (`PrintedSheet`; a `Piece` is never cut in two), its tables (`PrintedTable`), what macOS asks for while it prints (`PrintedPages`), Print… and Export as PDF… |
| `TableData.swift` | Tables as Swift sees them: as typed (`TypedTable`), what the sheet found out about them (`TableInfo`, `CellInfo`, `CellDetail`), and what was pasted (`PastedColumns`) |
| `TableModel.swift` | What one can do with a table, as an extension of `SheetModel`: add one, choose cells (`ChosenCells`), type, copy and paste, change rows, columns and headings, x from … to … step … |
| `TableGrid.swift` | The cells and headings of a table: one `NSView` that draws those that can be seen, takes the keyboard and the mouse, and puts a text field over the cell in which one types; `TableLayout` says how wide the columns are |
| `TableView.swift` | What is around the cells: + and ×, "Show All 120 Rows", x from … to … step …, what there is to say about the chosen cell or a column |
| `FitModel.swift` | Fitting formulas to a table, as an extension of `SheetModel`: which column (`fittedColumn`), "Fit a Line", the list of "Fit a Curve" (`FormulaList`) with its keys and the curve that the graph shows for the one under the pointer (`preview`), and the buttons under a line that fits something |
| `FitView.swift` | How that looks: R², r and buttons under a line (`FitNote`), the two buttons under a table (`FitButtons`), the list (`FormulaListView`) |
| `Distributions.swift` | Random variables as Swift sees them: `Distribution`, `RandomVariable`, the `Event` of a P( ), what the graph needs to shade one (`ProbabilityInfo`), the nine of the list (`DistributionName`), what the C++ writes for the buttons |
| `DistributionModel.swift` | What one can do with them, as an extension of `SheetModel`: which P( ) is shaded (`shadeOne`), the list of the button Distribution with its keys, the buttons under a line, such as "Add X ~ N(0, 1)", and the keys of the keypad that type `X ~ N( )` (`typeDistribution`) |
| `DistributionView.swift` | How that looks: the button Distribution and its list, the buttons beside X ~ …, a note with its button under a line (`NoteRow`) |
| `GraphDistributions.swift` | The bars of X ~ B(10, 1/4) and of histograms (`Bars`, `BarCache`), the shaded part of a curve or of bars, and where its edges can be dragged to |
| `Statistics.swift` | What `stats(v)`, `histogram(v, 5)` and `boxplot(v)` show, as Swift sees it (`StatisticsInfo`, `HistogramInfo`, `BoxPlotInfo`), and, as an extension of `SheetModel`, what the buttons do that add such lines (`addStatistics`, `addHistogram`, `addBoxPlot`) |
| `StatisticsView.swift` | How that looks: the numbers under `stats(v)` with the buttons Histogram and Box Plot (`StatisticsNote`), the button under a table, x̄ beside a list, what is said about chosen cells (`CellsSummary`) |
| `GraphStatistics.swift` | Box plots on the graph, one under the other below the x axis (`BoxRows`, `BoxPicture`), and their cards |
| `ComplexNumbers.swift` | The button "Show 2 Complex Solutions" (`SolutionsButton`) and what it does (`showSolutions`), and how a complex number is written on the graph |
| `GraphPlaces.swift` | Where the graph goes for random variables, histograms and box plots, as an extension of `SheetModel` (`placesInView`), and when a line offers "Find on Graph" (`findLost`) |
| `Matrices.swift` | The button Matrix with the squares to choose a size from (`MatrixSizesView`; `SizeSquares`, which the keypad has too), and what a choice does (`addMatrix`). Typing in the boxes of a matrix is decided in C++, and `FormulaView.swift` draws them |
| `OpenList.swift` | What the lists that a button opens over the window have in common: their place, their keys, and what closes them. Only one is open at a time (`OpenedList`) |
| `Keypad.swift` | The keypad: which keys it has (`KeypadKey.rows`, and `KeypadKey.parts` for the list of functions, a group for each topic), where they are (`KeypadLayout`, `FunctionLayout`), which names of the sheet have a key (`definedKeys`, with Ans before them), and what they do in a line, a table or a field (`SheetModel.press`) |
| `KeypadView.swift` | How that looks: the keys (`KeyGrid`, one `NSView` that never takes the keyboard), the list of functions, the button in the lower left corner (`KeypadToggle`) |
| `LineEditor.swift` | The line with the cursor: the C++ editor (`CalcEditor`), which decides what a key does in a formula, and what is seen after it (`State`) |
| `NameList.swift` | The names offered for the letters before the cursor: what the keys do with the list (`NameList`), and how it looks (`NameListView`). Which names there are is decided in C++ (`completion.cpp`) |
| `LineField.swift` | `LineView`, the view of a line, whether it has the cursor or not: draws the formula, the cursor and what is selected; takes the keyboard, the mouse, the clipboard and the input method |
| `FormulaView.swift` | `FormulaLayout` sets a line as it is typed (`TypedRow`) or a result (`Formula`) as in a textbook, with the STIX Two fonts of macOS (the ∫ from STIX Two Math); `FormulaStyle` has its colors, and which part of a line is wrong; `Stop` is a place where the cursor can be |
| `Graph.swift` | `Plane` (the view of the graph; `Viewport.moved` says whether the user moved it), curves for the screen (`CurveCache`), the marked points and their fixed labels (`PointCache`; `Mark.coordinates` writes them exactly, as (√3, 0)), the dashed lines at solutions (`SolutionLine`), the shaded areas of integrals with their edges and handles (`ShadeCache`, `Shade`), grid steps, numbers as text |
| `AxisNames.swift` | The names of the axes: which ones fit the sheet (`fittingName`), those that the user gave (`AxisNames`), where they and the numbers go (`AxisCache`, `AxisPlace`, `AxisNumbers`), the field that a click opens |
| `GraphPoints.swift` | The points of lines and columns: where they are on the screen (`DotCache`), which one is under the pointer and what is said about it, the rings around the chosen row (`Ring`), the part of the plane that shows them all (`Extent`) |
| `CurveNames.swift` | Where the names of the curves go: beside their curves, on nothing else (`NamePlaces`) |
| `GraphView.swift` | The right side: painting curves, points, solution lines and shaded areas, mouse and trackpad (dragging along a curve or an end of an integral, clicking a point or a solution line), the card under the pointer with value, slope and tangent, the solution or the integral, the buttons that copy and zoom. `GraphPainter` draws for the screen and, with `Theme.printed`, for paper |
| `Theme.swift` | Colors for light and dark mode, and the 8 colors of curves and of their names |
| `SelfTest.swift` | `--self-test`, the checks that CTest runs as `mac_app.1` to `mac_app.9` |
| `SelfTestTables.swift` | The checks of tables, and random keys, clicks and commands (`anything`) |
| `SelfTestPoints.swift` | The checks of points and scatter plots |
| `SelfTestHelp.swift` | The checks of the window "What You Can Write": all its examples are typed key by key too |
| `SelfTestFits.swift` | The checks of fits, with clicks and keys that go through the app as real ones do (`post`) |
| `SelfTestDistributions.swift` | The checks of distributions and of counting |
| `SelfTestKeypad.swift` | The checks of the keypad, with real clicks on its keys |
| `SelfTestStatistics.swift` | The checks of lists, statistics, histograms and box plots |
| `SelfTestComplex.swift` | The checks of complex numbers |
| `SelfTestMatrices.swift` | The checks of systems of equations and of matrices |
| `SelfTestCopying.swift` | The checks of what is copied, and of the names of the axes |
| `SelfTestPrinting.swift` | The checks of printed pages: macOS prints them into a file, without its panel |
| `SelfTestSheets.swift` | The checks of several sheets and their list |
| `SelfTestApp.swift` | The checks of the whole app with its menus: a copy of the program starts as Calc does, unseen, and works through a list of steps (`AppScript`) |
| `SelfTestQuick.swift` | The checks of Quick Calc, its window far outside the screen |
| `SelfTestKeys.swift` | `--self-test-keys`, the checks of Quick Calc over other apps with real keys and clicks (`RealKeys`): only on GitHub |
| `Snapshot.swift` | `--snapshot`, a picture of the window without showing it |

## Build, look, test

Everything runs from the repository root, on a Mac with macOS 14 or newer. Xcode is not
needed: the Command Line Tools have `swiftc`, which `apps/mac/CMakeLists.txt` calls through
`xcrun` (CMake's Makefile generator cannot compile Swift itself).

```bash
cmake --preset debug
cmake --build --preset debug          # also builds build/debug/apps/mac/Calc.app
ctest --preset debug -j 14            # all tests; the app's own check is mac_app.1 to mac_app.9
ctest --preset debug -j 9 -R mac_app  # only the app, about 35 seconds
```

The executable inside the app has these modes besides the normal one:

```bash
APP=build/debug/apps/mac/Calc.app/Contents/MacOS/Calc
$APP --self-test                       # one line per check, "ok" or "FAIL"; about 5 minutes
$APP --self-test keys undo             # only these parts (`SelfTest.run` lists them)
$APP --self-test 2/9                   # the second of nine shares of the parts, as in CTest
$APP --snapshot window.png --lines lines.txt --focus 1 --hover 1.5,-1 --pin -1,2 --dark
$APP --snapshot window.png --lines lines.txt --focus 1 --type "1/2→+x"
$APP --snapshot small.png --lines lines.txt --quick small.txt --focus 0  # Quick Calc
open build/debug/apps/mac/Calc.app --args --data-folder /tmp/calc-try
```

- `--snapshot` draws the window into a PNG without showing it and without any permission.
  `--lines` takes a file with one line of the sheet on each line, or a saved sheet if its name
  ends with `.json` (without it, the first sheet of a new user), `--hide 1,3` hides lines on the graph, `--focus N` puts the cursor in line N
  (both counted from 0), `--type KEYS` then types there as the keyboard does (← → ↑ ↓ ⇥ ⌫ ⏎ are
  these keys, ⇧ is for the arrow behind it, and ⌘D ⌘I ⌘T ⌘Z are these commands), so that a list of
  names is in the picture too, `--formulas N,K` opens the list of "Fit a Curve" under the table in
  line N with the pointer on formula K, `--distributions K` the list of distributions, `--matrix`
  the squares of the button Matrix, `--keypad numbers` (or `letters`, `functions`) the keypad,
  `--hover X,Y` puts the pointer on the point (X, Y) of the graph, and `--click X,Y` clicks there,
  `--pin X,Y` fixes the label of the marked point nearest to (X, Y) as a click does, `--axes X,Y`
  names the axes, `--help-topic TOPIC` draws the window "What You Can Write" instead, with
  `--search WORDS` what is found there, `--sheets FOLDER` opens the list of the sheets that Calc saved in FOLDER (give it
  a copy), with `--rename` or `--delete` for the one in the window, `--page` draws only the graph as it is copied (into a PDF if the file ends with
  `.pdf`), `--print` writes the pages that Calc prints into a PDF, on US Letter, `--quick FILE`
  draws the small window with the lines of FILE, while those of `--lines` are in the large one, and with the lists that reach beyond it, `--settings` the window Settings,
  `--size 1180x760`, `--dark` and `--degrees` are what they say. Look at the picture after
  every change to the window.
- `--self-test-keys FOLDER` opens Calc, presses real keys while TextEdit is in front, and looks at
  what is on the screen and in the clipboard. Whoever uses the Mac could not work meanwhile, so it
  ends at once anywhere but on GitHub, where the job "Quick Calc over other apps" runs it.
- `--data-folder` keeps the sheets in another folder, so trying the app does not touch the
  user's sheets in `~/Library/Application Support/io.github.gavin20080521.calc`. Without any of
  these options, the app opens those, and saves them. An option that it does not know ends it.
  While a Calc is open for a folder, a second one for the same folder ends (`OneCalc.swift`).

At the end of each step, the release version goes into Applications for the user to try:

```bash
cmake --preset release
cmake --build --preset release
ditto build/release/apps/mac/Calc.app /Applications/Calc.app
```

## Rules for the code

- The mathematics goes into `calc_sheet`, with Catch2 tests. A rule that can be checked
  without the window is checked in C++.
- Every new behavior of the window gets a check in `SelfTest.swift`. The checks work the hidden
  window with real key, mouse and scroll events. CTest prints the app's system log too and fails
  on SwiftUI's warnings ("Cycle detected", "Publishing changes from within view updates").
- Comments in English that say why. Indent 4 spaces, lines up to 100 columns: format with
  `xcrun swift-format format -i -r apps/mac/Sources` (its settings are in `apps/mac/.swift-format`;
  the Command Line Tools have it, but not on the PATH). It does not wrap comments and strings.
- Swift 5 language mode. Types that use `SheetModel` are `@MainActor`; for work later on the
  main thread, use `onMain(after:)` in `SheetModel.swift`.
- The text of a line is what is saved, and all that `SheetModel` keeps of it. While a line is
  edited, the C++ editor changes the formula and writes the text from it, so what is seen, what
  is saved and what is calculated say the same. What a key does is decided there, never in Swift.
- Keys go to `SheetModel.editor`, not to the view that got them: it is the new line at once after
  Return, before that line has a view. Without this, keys typed fast after Return go to the old
  line.
- A row is evaluated again only if its `RowView.Row` changes (`RowView` is `Equatable`), so that
  typing stays fast in a long sheet: about 20 ms for a key with 100 lines. What `body` uses must
  be in `Row`.
- Never change what SwiftUI shows while SwiftUI is updating the window: that is where its
  warnings come from. Focus changes wait until the update is over (`LineView.take`). AppKit must not
  make them either: just before it shows a window, it gives the keyboard to the first view that can
  have it, and on macOS 26 SwiftUI is still making the window then. So lines, tables and number
  fields refuse it until their window is shown (`isInShownWindow`).
  The caches that the graph fills while it is drawn (`CurveCache`, `PointCache`,
  `ShadeCache`) publish nothing then; `PointCache.revision` changes only on a click. They are
  keyed by the sheet's version, the view and the size, so the two canvases and the mouse must
  ask with the same size: the self-test checks that a move of the pointer does not work out the
  shades again (`ShadeCache.builds`).
- The graph is two `Canvas`es. `GraphPainter` draws the grid, the curves, the points and the
  fixed labels, and is drawn again only when the sheet, the view or a label changes.
  `HoverLayer` on top draws what is under the pointer, and is drawn again at every move.
  `GraphView` keeps `Hover` in `@LocalState`, not `@StateObject`, so that it does not watch
  it; the self-test counts the paintings (`GraphPainter.paintCount`).
- Each change of a line is a step to undo that keeps a copy of its editor (`SheetModel.Step`).
  `same_step` from the C++ editor says which of them belong to one number or name and are undone
  together.
- Until the user moves it, the graph shows what `SheetModel.standardView()` says. What came first
  decides: numbers of a table fill the graph (`Viewport.data` remembers their extent), but a graph
  that already has a curve stays at −5 to 5 if that shows the numbers well (all of them, on at
  least a quarter of its width or height). Nothing moves when a curve is added to numbers, when
  the last points are hidden, or while something is dragged. Points of lines such as `(20, 30)`
  are zoomed out to; those that another line can move, `(a, f(a))`, are not.
- The points of curves are found in C++ (`calc_sheet_points`) for three times the width of the
  graph, and found again only when the sheet or the chosen line changes, the graph moves out of
  that range, or the scale changes twice or more. At each step of a slider they are found
  again: 3.3 ms for 5 curves in the release version, printed by the self-test.
- Nothing that only Xcode has: `@State` is a macro whose plugin comes with Xcode alone, so the
  code uses `@LocalState` (a typealias in `CalcApp.swift`); no `#Preview`, `@Entry` or
  `@Observable` either.

- "Fit a Curve" shows how well 11 formulas fit. They are lines of a sheet that is made only for the
  list: that of the user, with the 11 lines below the table (`TypedSheet.insert`). It is made on
  another thread, since 10000 points take 0.6 s; a `Sheet` can be, because it never changes and
  shares nothing. The thread has a stack of 8 MB, as lines can need each other one after the other.
- Only one P( ) is shaded at a time; the others are hidden (`Entry.hidden`), and get the color of
  their X. Choosing another one is no step to undo, so `hidden` can differ after an undo.
- What a button does begins with `openCell?.take()` if it reads a table: the last number can still
  be in its field, and a click on a button does not end the typing.
- A click on a small button (`Chip`) counts once, also a double click (`isSecondClick`): after the
  first click, another button can be under the pointer.
- A key of the keypad does what the keyboard does, through the first responder (`SheetModel.typist`).
  One that types a name uses `typeName`, not the letters one by one: after an a, sin( must not
  become asin(. A new name in `libs/sheet` needs a key, or the self-test fails. Only the functions of
  a TI-84 for distributions have none (`kOfDistributions` in `completion.cpp`): they are typed.
- The cells of a table are worked out in C++ when they are drawn. A column or a row that is not there
  ends the app, so all ways to them in `Sheet` look first (`has`). A key can change a table before
  the window shows it: a click can come for a column that was just deleted.

## Traps found so far

- SwiftUI brings a menu up to date when it opens, and AppKit asks for that before it looks for a
  shortcut, but only for a key of the system: after an event from `NSEvent.keyEvent`, ⌘Z found
  "Undo" as gray as it was at launch. `NSEvent(cgEvent:)` makes one that works (`AppScript.press`).
- AppKit reads the arguments of the program too: after an option without a value, it takes
  `--data-folder FOLDER` for that value and FOLDER for a document to open, and SwiftUI opens no
  window. So an option without a value comes last.
- SwiftUI cannot make a submenu gray: `.disabled(true)` makes only what is in it gray (`Submenu`).
- An open menu (`NSMenu.popUp`) waits for the user. The self-test never opens one
  (`MenuPlace.show`): it looks into it, and sends the action of an item.
- Web pages such as Google Docs take no PDF from the clipboard. So a `Picture` is always there as a
  PNG too, with 2 or 4 dots for each point.
- A view can be drawn while it is still higher than what is in it: after rows of a table are
  deleted, SwiftUI makes the view smaller a moment later. What it draws must not go by its height
  (`TableGrid.rows(in:)`).
- An `NSView` 250000 points high in SwiftUI's `ScrollView` is no problem: `draw(_:)` gets only the
  part that can be seen.
- `NSTextField.mouseDown` with the cursor in the field follows the mouse until the button is up. A
  test that calls it without a mouse-up hangs.
- `NSWindow` makes a view the first responder before it hands the click on to its `mouseDown`.
- SwiftUI's `Slider` is no `NSSlider` on macOS 27. The self-test drags it with mouse events through
  the window. On macOS 26 it is one, and follows only the pointer of the system: the self-test
  leaves two checks out there (`docs/experiments/mac_clicks.swift`).
- On the CI's macOS 26, `onTapGesture` on the empty place beside the list of "Fit a Curve" got no
  clicks. The reason was not found: each part of the list worked in a small program. `BesideList`,
  a view of AppKit, takes them now.
- The CI has an older Swift (Xcode 26.6). `let ends = x.map { ends(of: $0) }`, a variable with the
  name of the method inside a closure, compiles here and is an error there.
- macOS offers codes out of messages in a text field where one types digits. A content type of its
  own stops that (`offerNothing`).
- The `LineField` of a row must be at the same place of the view tree in every case
  (`RowView.main`). With an `if` around it, SwiftUI makes a new view when the result appears or
  goes under the line, and the cursor is gone while one types.
- The rows are in a `VStack`, not in a `LazyVStack`: that one hides the rows that are scrolled out
  of sight, AppKit takes the keyboard away from a view that is hidden, and the keys typed after
  scrolling would go nowhere.
- A hidden window does not take mouse events that go through `NSWindow.sendEvent`. For those, the
  self-test opens its window far outside the screen (`showFarAway`). It is without a title bar:
  macOS moves a window with one back onto the screen.
- A click into a view of AppKit in a row, such as the end of a slider, is one on the row for SwiftUI,
  too: `onTapGesture` of the row took the cursor away again. An empty `onTapGesture` at the view
  itself keeps the click there (`NumberField`).
- The self-test and pictures never take the keyboard, and Quick Calc is no key window there
  (`QuickPanel.canBecomeKey`). What needs the real keyboard is checked only by `--self-test-keys`.
- The button of an icon in the menu bar waits until the mouse button is let go. When its action
  opens a menu, the menu takes that event, and the app hangs until the next click: `MenuBarIcon`
  opens the menu before the button gets the click.
- For a moment there are two Calcs, when one is started while another is open. macOS 26 takes the
  second one for the one that is open: `OneCalc.show` opens the first one when the second has ended.
- A `CGEvent` without flags has those of the last shortcut that was posted: a click after
  Control-Option-C was a right click. The checks with real keys always say which flags they want.
- `NSRunningApplication.launchDate` is nil for a program that was not started by macOS's Launch
  Services: `OneCalc` asks the kernel when it was started.
- While Calc quits, its windows still report that they close. `AppDelegate.isQuitting` tells that
  from a click on the red button.
- In the list of windows, the icon in the menu bar belongs to Control Center. Accessibility finds it
  in Calc (`AXExtrasMenuBar`).
- `EventModifiers` is a name in both SwiftUI and Carbon: write `SwiftUI.EventModifiers`.
- An `NSAccessibilityElement` says where it is with y going up (`accessibilityFrameInParentSpace`),
  also in a view that is flipped: until 0.23.2, VoiceOver looked for the cells of a table upside
  down. `NSView.placeForVoiceOver` turns a place around.
- What `.contentMargins` leaves free in a `ScrollView`, for the button of the keypad, is in
  `contentInsets` of the `NSScrollView`. Its `visibleRect` still has that part, so a line behind the
  button counted as seen: `LineView.seen` takes it off.
- An event monitor (the keys in the list of "Fit a Curve"), and `NSApp.currentEvent` with its
  `clickCount`, are there only for events that come out of the app's queue: `post` in
  `SelfTestFits.swift` puts them in and takes them out. The app takes a first event before it opens a
  window (`SelfTest.run`). Without that, clicks were lost, and only in the bundle: an app that shows
  no window is hidden at its first event, together with the windows that are open.
- An `.alignmentGuide` on a view in `.overlay { if let … }` does nothing: the list of names sat on
  the corner of its row. `RowView.Floating`, a small `Layout`, puts it under the letters.
- `NSEvent.mouseEvent` cannot make a `.mouseExited` event: AppKit raises an assertion and the
  app ends. The self-test passes a `.mouseMoved` event to `mouseExited(with:)`.
- On GitHub's macOS runners, the first drawing of a row can take longer than a tenth of a second
  (the log says "unable to find air64 slice": Metal shaders are compiled then), and the cursor
  moves only after it. Once (commit 1314998) the self-test went on too early, read a line that
  was not there and ended with "Index out of range". Since then `settle()` also waits while a
  focus request is pending, checks read lines with `[safe: i]`, so that a missing line fails a
  check instead of ending the test, and each check is printed at once, so a crash still shows
  the last check in CI's log.
- While the Mac sleeps (left on battery, or with its lid closed), a test that an AI runs stops
  with it, and CTest reports `mac_app (Timeout)`: once the self-test stood still for 15 minutes,
  then passed. `pmset -g log` shows the Sleep and DarkWake lines. The self-test and `--snapshot`
  now ask macOS to stay awake for their few seconds (`Offscreen.stayAwake`; `pmset -g
  assertions` lists "Calc checks itself"), which also keeps the app from App Nap.
- `@StateObject` and `@ObservedObject` make a view watch all published properties of the
  object: any change evaluates its body again, and every `Canvas` in it is drawn again. Until
  step 19, each move of the pointer drew all the curves again.
- With `-g`, `swiftc` writes `Calc.dSYM` into `Contents/MacOS`, so the bundle is built without
  it.
- The C++ libraries are built for macOS 14 (`CMAKE_OSX_DEPLOYMENT_TARGET` in the root
  `CMakeLists.txt`); built for a newer macOS than the app, they make the linker warn.
- Synthetic `CGEvent`s take the modifier keys held on the real keyboard: clear their `flags`
  (with Shift held, a vertical scroll becomes horizontal).
- AddressSanitizer hangs before `main` on the Mac where this was written; use the `ubsan` preset
  there. The app is never built with a sanitizer. For errors with memory there is macOS's own Guard
  Malloc: `env DYLD_INSERT_LIBRARIES=/usr/lib/libgmalloc.dylib calc_tests`, which takes about 40
  seconds in ten parts (`--shard-count 10 --shard-index 0 --order decl`; without a fixed order, each
  part shuffles the tests for itself, and some are in none). In a build folder of its own, a debug
  build with `-DCMAKE_CXX_FLAGS='-D_LIBCPP_ABI_BOUNDED_ITERATORS
  -D_LIBCPP_ABI_BOUNDED_ITERATORS_IN_VECTOR'` also checks each iterator. ThreadSanitizer works too
  (`-DCMAKE_CXX_FLAGS=-fsanitize=thread`): six threads that calculated sheets at the same time, as
  "Fit a Curve" does on its own thread, shared nothing that changes.
- **Rounding on Linux.** The computers of the CI calculate a·b + c in two steps, each rounded, and
  this Mac in one, so the last digits differ. To test with their rounding here:
  `cmake -S . -B build/nofma -DCMAKE_BUILD_TYPE=Debug -DCMAKE_CXX_FLAGS='-ffp-contract=off -O1'`,
  build the target `calc_tests` there and run it. It found fits that gave numbers by chance.
- ⌘? belongs to macOS: it opens the menu Help with its search. AppKit takes it away from an item in
  that menu, without a word.
- While another window is open, macOS does not quit an app whose main window was closed. So without
  the icon in the menu bar, that one closes Help and the settings too (`largeWindowClosed`).
- `NSPrintInfo` ignores a `paperSize` that is set. It takes the paper by its name: `paperName`
  "iso-a4" or "na-letter".
- What is on glass, as the list at the left of Help, is not in a picture that `cacheDisplay` makes:
  `Snapshot.swift` draws it by itself.
- The Mac where this was written has no `timeout` command; CTest's `TIMEOUT` limits the
  self-test.
- `CGWindowListCopyWindowInfo` says that a new window is not on screen while another app is in
  full screen. That is not a bug in the app.
- STIX Two Text has no ∫; it comes from STIX Two Math (`STIXTwoMath-Regular`), whose ∫ reaches
  0.477 of the font size above and below its middle, 0.25 of the size above the baseline.
- `NSAlert.runModal()` inside a `DispatchQueue.main` block holds back all later blocks of the main
  queue until the alert is closed; only timers in the common modes still run. The question before
  quitting comes from the event loop, where that is no problem; whoever drives the app in a test
  needs timers. The self-test gives `AppDelegate.ask` an answer instead.
- In the self-test, `open(...)` makes a new window and a new model: a view found before it
  (`graphView`) belongs to the closed window, and events sent to it change nothing. Find it
  again after each `open`.
- While an end of an integral is dragged, the integral can lose its value (∫(1/x, 1, 2) dragged
  to 0). The drag must not depend on it: `SheetModel.edgeDrag` keeps the text before and after
  the number, and an integral without a value still has its ends (`CalcLine.integral`), so the
  graph shows them and they can be dragged back.
- A curve's card wins within 24 points of the curve. A thin shaded area (between x and x², at
  most 19 points high) would then never show its integral, so inside a shaded area the curve
  wins only within 8 points.
