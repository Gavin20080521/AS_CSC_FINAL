# Test Record

This file records the tests for the calculator, using the fields required by the course
(test ID, date, version or commit, starting data, exact steps, expected result, actual result,
pass or fail, evidence). Screenshots or recordings go in `docs/evidence/`.

**Only results that the student observed by running the program are recorded here.**
Automated test results are evidence for the developer, not a substitute for these checks.

W1–W5 are not defined yet: the draft in `docs/00-course-plan.md` still needs the teacher's
approval. The checks below cover the first runnable loop, which is the foundation for them.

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

## Results

Fill in one row each time a check is run. Do not write a result that was not observed.

| ID | Date | Commit | Actual result | Pass/Fail | Evidence |
|---|---|---|---|---|---|
| | | | | | |
