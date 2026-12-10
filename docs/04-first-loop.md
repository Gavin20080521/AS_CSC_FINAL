# 04 · 首个闭环：设计与关键代码

> 状态：v0.17 · 2026-12-10
> 规则编号（R1–R10、S1–S7、N1–N17）见 [01 文档 §3](01-requirements.md#3-需求里没写但必须先定下来的事)；模块划分见 [02 文档 §2](02-architecture.md#2-首个闭环的模块)。
>
> **修订记录**
> - 2026-12-03 v0.1：计算部分（输入 → 求值或报错 → 继续）。
> - 2026-12-03 v0.2：加入保存与恢复（§3.4、§4.8、§4.9），更新 REPL 的行号、测试和已知限制。
> - 2026-12-03 v0.3：加入“一份存档只允许一个程序写入”（§3.5、§4.10），更新 REPL 和 Session 的说明与行号、测试和已知限制；§4.6 删去一句过时的话。
> - 2026-12-07 v0.4：§1 最后一句不再提课程检查 W1–W5（不再以课程作业为目标，见 03 文档 v0.3）。
> - 2026-12-07 v0.5：记录 CI 的实际结果：提交 a856d67 在 2026-12-04 的三个 CI 任务都通过（§6）。
> - 2026-12-07 v0.6：修复 `--session` 指向文件夹时 `:reset` 会把文件夹改名挪走的问题（05 文档第 1 步）。新增 §3.6；§1、§3.4、§3.5、§4.7、§4.9、§4.10、§5、§6 相应更新；§4.7、§4.9、§4.10 的行号按新代码重新标注。
> - 2026-12-07 v0.7：§6 的“本机 ASan”改为已解决：安装 Command Line Tools 27.2 之后，`asan` 预设的 3 个测试都通过。
> - 2026-12-08 v0.8：加入 `--echo` 选项和 transcript 测试（05 文档 v0.2）：§4.7 加一条，其后的行号按新代码重新标注；§5 加入 transcript 测试。
> - 2026-12-08 v0.9：存档格式版本 2（05 文档第 2 步）：每一行先写类型，末尾带 CRC-32 校验和，读取时不再重新计算，仍能读版本 1。§3.4 改写；§4.8 改写，加入 `crc32.cpp`，行号按新代码标注；§5、§6 相应更新。
> - 2026-12-08 v0.10：默认存档改为每个用户一份，`~/.local/share/calc/session.txt`（05 文档第 3 步）。新增 §3.7 和 §4.11；§1、§2、§5、§6 相应更新；§4.7 的行号按新代码重新标注。
> - 2026-12-08 v0.11：命令行的行编辑（05 文档第 4 步）。新增 §3.8 和 §4.12；§1、§2、§5、§6 相应更新；§4.7、§4.11 的行号按新代码重新标注。
> - 2026-12-09 v0.12：§6 Home、End 一条：U4.7 时你说都正常，但没有说明用的是哪个终端，所以仍然待核实。
> - 2026-12-09 v0.13：乘方 `^`（05 文档第 5 步）。§1、§3.1、§3.3、§4.1–§4.3、§4.5、§5、§6 相应更新；§4 里指向 `error.hpp`、`lexer.cpp`、`parser.cpp`、`evaluator.cpp`、`repl.cpp` 的行号按新代码重新标注。
> - 2026-12-09 v0.14：§6 写上 U5.2、U5.3 在 TI-84 真机上的结果。
> - 2026-12-09 v0.15：名字、内置函数和常数（05 文档第 6 步）。§1、§3.1、§3.3、§4.1–§4.5、§5、§6 相应更新；§4.2 加入内置名字的表 `builtins.cpp`，§4.3 加入名字和函数调用的解析，§4.5 加入函数的求值和整数根；§4 里指向 `error.hpp`、`lexer.cpp`、`parser.cpp`、`evaluator.cpp`、`repl.cpp` 的行号按新代码重新标注。
> - 2026-12-10 v0.16：三角函数和角度模式（05 文档第 7 步）。§1、§3.4、§4.5、§4.7–§4.9、§5、§6 相应更新；新增 §4.13，讲 `trig.cpp`；§4 里指向 `builtins.cpp`、`evaluator.cpp`、`repl.cpp`、`session_file.cpp`、`session.cpp`、`session.hpp` 的行号按新代码重新标注。
> - 2026-12-10 v0.17：`Ans`（05 文档第 8 步）。§1、§3.1、§4.3、§4.5、§4.7、§4.9、§4.12、§5、§6 相应更新；新增 §4.14，讲 `Ans` 从哪里来、一行以运算符开头时怎样补上 `Ans`；§4 里指向 `builtins.cpp`、`evaluator.cpp`、`parser.cpp`、`repl.cpp`、`session_file.cpp`、`session.cpp`、`session.hpp`、`line_editor.cpp` 的行号按新代码重新标注。

## 1. 这一部分做了什么

一条从输入到结果的路径：

1. 读入一行 ASCII 算式；数字可以用科学计数法；
2. 支持 `+ - * / ^`、括号、优先级、一元负号，内置函数 `sqrt`、`cbrt`、`root`、`abs`、`exp`、`ln`、`log` 和常数 `pi`、`e`（`^`、函数和常数都是 2026-12-09 加入的），以及三角函数 `sin`、`cos`、`tan`、`asin`、`acos`、`atan`：角度用弧度或角度制，用 `:mode` 切换，模式也保存在存档里（2026-12-10 加入，§4.13）；还有 `Ans`：上一个结果，一行以 `+ * / ^` 开头时接着它算（2026-12-10 加入，§4.14）；
3. 必须消费完整个输入；
4. 求值成功就显示结果，失败就给出明确的错误，并标出位置；
5. 出错之后继续接受下一条输入；
6. 每次计算成功后保存历史记录，下次启动时恢复；存档每个用户一份，在哪个文件夹运行都一样（2026-12-08 起）；
7. 存档损坏时不改动它，并给出两种恢复办法；
8. 同一份存档同时只允许一个程序写入，其他程序只计算、不保存，并且会得到提示；
9. 存档的位置是文件夹等不是普通文件的东西时，完全不碰它，只计算、不保存，并且会得到提示；
10. 超长输入、过深的嵌套、过长的运算链都受到限制；
11. 在终端里输入时可以修改这一行，按 ↑ 调出以前的输入（2026-12-08 起，§3.8）。

它是后面各阶段的基础（路线见 [03 文档](03-roadmap.md) §3）。

## 2. 构建、测试和运行

在仓库根目录：

```bash
cmake --preset debug
```

```bash
cmake --build --preset debug
```

```bash
ctest --preset debug
```

```bash
build/debug/apps/cli/calc
```

- 第一次配置时，CMake 会从 GitHub 下载测试框架 Catch2 v3.16.1（按 SHA-256 校验）。没有网络时，可以加 `-DBUILD_TESTING=OFF` 只构建程序。
- 在终端里运行时，每行前面有提示符 `> `，可以用方向键修改这一行，按 ↑ 调出以前的输入（按键见 01 文档 §3.8 或 `:help`）；输入来自文件或管道时不显示提示符，也没有行编辑。
- 退出：`:quit`、`:q`，或者在空行上按 Ctrl-D。Ctrl-C 只放弃正在输入的这一行，不退出。
- 历史记录默认保存在 `~/.local/share/calc/session.txt`，每个用户一份，在哪个文件夹运行都一样（§3.7）。`--session 文件名` 可以换一个文件，例如 `build/debug/apps/cli/calc --session build/my-session.txt`。VS Code 的 F5 和 Run calc 用仓库根目录下的 `calc-session.txt`；`calc-session.txt*` 已写进 `.gitignore`，不会被提交。程序运行时，存档旁边还会出现一个锁文件，例如 `session.txt.lock`（§3.5）。
- 安装到 `~/.local/bin`，之后在任何文件夹都能直接运行 `calc`：见 README 的 Install 一节（`cmake --install build/release --prefix ~/.local`）。
- 命令：`:history` 列出历史记录，`:help`，`:quit`。`:recover` 和 `:reset` 只在存档损坏时有用（§3.4）。

## 3. 设计

### 3.1 一行输入的处理流程

```
"2*(3+4)-5/2"
   │ tokenize()        lexer.cpp     文字 → 记号（数字、名字、运算符、括号、逗号）
   ▼
Number(2) Star LParen Number(3) Plus Number(4) RParen Minus Number(5) Slash Number(2) End
   │ parse()           parser.cpp    记号 → 语法树（优先级、结合性、限制）
   ▼
        (-)
       /   \
     (*)   (/)
    /  \   /  \
   2  (+)  5   2
      / \
     3   4
   │ evaluate()        evaluator.cpp 语法树 → 数值（除以零、定义域、溢出）
   ▼
 11.5 ──format_for_display()──► "= 11.5"
```

函数调用是一种操作数（2026-12-09 加入）：`2*sqrt(16)` 切成 `Number(2) Star Name(sqrt) LParen Number(16) RParen End`，解析成 `(2 * sqrt(16))`，其中 `sqrt(16)` 是一个 `Call` 节点，它的参数是 `16`；求值时先算参数，再算函数，得 8。

一行以 `+ * / ^` 开头时（2026-12-10 加入），`Session` 先在前面加上 `Ans`，`*2` 变成 `Ans*2`，再交给上面的流程；`Ans` 的值和角度模式放在一起（`Context`），由 `evaluate()` 带着往下传（§4.14）。

任何一步出错，都直接返回一个 `Error`，后面的步骤不再执行。REPL 打印错误，然后读下一行。

### 3.2 错误怎样表示

- `Error` 有三部分：种类（`ErrorKind`）、一句英文说明、位置（`Span`，输入中的字节范围 `[begin, end)`）。
- 可能失败的函数返回 `Result<T>`，也就是 `std::expected<T, Error>`：要么是一个值，要么是一个错误。调用者必须先检查（`if (!result) ...`），不能假装没出错。
- 为什么不用异常：用户输错是家常便饭，不是“异常”情况；把错误当作普通的返回值，错误路径写在明处，也更容易测试（02 文档 D3）。

### 3.3 为什么要设三个上限

| 上限 | 数值 | 防止什么 |
|---|---|---|
| 一行的长度 | 1000 字节 | 内存和计算量没有边界 |
| 括号（包括函数调用的括号）和一元负号的嵌套 | 64 层 | 解析、求值、析构都是递归的，嵌套太深会耗尽栈空间，让程序崩溃 |
| 运算符个数 | 256 个 | `1+1+…+1` 不需要括号，却会生成很深的左偏树，同样让递归变深；`2^2^…^2` 是右结合的，解析器每读一个 `^` 就多递归一层 |

测试里专门检查了“刚好在上限”和“超过上限一点”两种情况，还检查了 10 万层括号、10 万层 `sqrt(` 和 10 万个 `^` 都只报错、不崩溃。

### 3.4 保存与恢复

**存档格式**（版本 2，02 文档 D14；2026-12-08 起，05 文档第 2 步）。例如计算过 `1+2*3` 和 `(1+2)*3` 之后，文件内容是（每行里的空白都是一个制表符）：

```
calc-session 2
entry	7	1+2*3	742e6575
entry	9	(1+2)*3	8fd75cdc
end 2
```

- 第一行是格式名和版本号。最后一行 `end N`：N 是第一行和最后一行之间有几行。每一行都以换行符结尾。
- 中间每一行是“类型、内容、校验和”，用制表符分开：
  - 类型写在最前面。`entry` 是一条历史记录，内容是精确的结果、一个制表符、输入的算式。`mode` 是一项设置（2026-12-10 加入），内容是设置的名字、一个制表符、它的值；现在只有角度模式，这一行是 `mode`、`angle`、`deg` 和校验和 `22dbea6f`，用制表符分开。以后的变量、函数和绘图窗口也作为新的类型加进来，行的结构不变。
  - 角度模式是 RAD（默认）时不写 `mode` 行；是 DEG 时写在第一行后面（05 文档第 7 步的 B1）。所以只用 RAD 的存档和第 7 步以前的一模一样。
  - 校验和写在最后：这一行最后一个制表符之前的全部字节的 CRC-32，写成 8 位小写十六进制数（§4.8）。放在行末，打开文件时先看到内容；NMEA、Intel HEX 这些格式也把每行的校验和放在行末 [公认]。
- 为什么用纯文本：可以直接用文本编辑器打开检查，也方便故意改坏它来测试恢复办法。
- 结果用 `format_exact()` 写出，读回来是完全相同的 `double`（§4.6）。
- 怎样切开一行：校验和里没有制表符，所以**最后一个**制表符后面是校验和；类型里没有制表符，所以**第一个**制表符前面是类型；结果里也没有，所以剩下的部分按第一个制表符分开结果和算式。算式里可能有制表符（规则 R2），所以先切出其他部分，最后剩下的才是算式。
- 最后一行的行数用来发现被截断的文件：文件只剩前一部分时，`end` 行要么没有，要么行数对不上；如果只少了最后的换行符，换行符的检查会发现。中间丢了一行，行数也对不上。行数不分类型，所以程序还不认识的行也算在里面。

**读取时的检查**：先查第一行、换行符和最后一行的行数，再单独检查中间的每一行：

1. 校验和：按这一行的内容重新算 CRC-32，必须和行末写的完全相同。CRC-32 能发现所有不超过 32 位的连续错误，其他随机的改动只有大约 2⁻³²（约 43 亿分之一）的可能漏掉 [公认]。
2. 类型必须认识。以后的版本写的、这个程序还不认识的类型也算损坏，不跳过：跳过的话，下一次保存会把这些行丢掉。
3. 内容合法：`entry` 行的结果是合法的数字，算式不为空；`mode` 行的设置是 `angle`，值是 `rad` 或 `deg`。角度模式最多出现一次。

任何一项不符合，整个文件就算作损坏。**算式不再重新计算**：第 7 步以后，同一个算式在不同的时候可以得到不同的结果（`sin(30)` 取决于角度模式，`2*A` 取决于 A 当时的值），重新计算会把正常的存档误判为损坏（U7.5 检查了这一点：DEG 下算的 `sin(30) = 0.5`，切回 RAD 再重启，照样恢复，存档没有被判为损坏）。校验和只看文件里的字节，和计算规则无关，所以以后计算规则变了，存档也不受影响；用以后的版本才支持的写法（例如第 5 步的 `^`）保存的记录，现在的程序也能读回来。

校验和防的是意外的损坏和截断（05 文档 §2 决定 5），不防故意的修改：改了一行再重新算出它的校验和，程序认不出来 [公认]。

**版本 1**（2026-12-08 以前写的存档）仍然能读。它的第一行是 `calc-session 1`，中间每行是“结果、制表符、算式”，没有类型和校验和，所以照旧把每条算式**重新计算一遍**，结果必须和保存的完全相同。版本 1 里只有四则运算，以后的版本不改变它们的结果（01 文档 §3.1），所以这个检查一直有效。打开存档时不改文件；下一次保存（下一次成功的计算，或者 `:recover`、`:reset`）写成版本 2。版本 1 没有模式行，读进来是 RAD。第一行两种都不是时，后面的行按版本 2 检查。

**保存**：每次计算成功后，以及 `:mode` 改了角度模式时，把整个历史（DEG 时还有模式行）写进 `<存档>.tmp`，再把它改名为 `<存档>`。在 macOS 和 Linux 上，改名会一步替换掉旧文件（POSIX `rename` 的规定 [公认]），所以程序在保存中途崩溃时，留下的要么是旧文件，要么是新文件，不会是写了一半的文件。没有调用 fsync，断电时最后一次保存可能丢失（01 文档 §3.7）。

**启动时的三种情况**（存档的位置存在、但不是普通文件的情况在这之前就处理了，见 §3.6）：

```
Session::open(file)
  |- the file does not exist --> empty history; saving on (the file appears after the first calculation)
  |- every check passes -------> history restored; saving on
  '- any problem --------------> the file is not touched; saving paused; a warning names the problem
                                   | the user types :recover or :reset
                                   v
                        rename the file to <file>.damaged-N (the smallest unused N)
                        (if renaming fails: still paused, nothing has changed)
                                   v
                        write the new file; saving on again
```

- `:recover` 保留损坏文件里**单独通过检查**的记录（版本 2：校验和对、类型认识、内容合法的行；版本 1：重新计算后结果相同的行），按文件里的顺序，后面接上本次运行的记录；`:reset` 只保留本次运行的记录。
- 角度模式和历史一起恢复。存档损坏时，单独通过检查的 `mode` 行照样起作用，所以模式仍然是最后选的那个；`:recover` 和 `:reset` 写出的是当前的模式。
- 两种办法都先改名备份。`N` 从 1 开始找第一个没被占用的编号，所以已有的备份也不会被覆盖。
- 如果不选，本次运行照常计算，只是不保存；退出时会提示有几条没有保存。
- 历史最多 100 条，超出时删除最旧的一条；超过 1 MiB 的文件直接算作损坏（01 文档 §3.6）。

### 3.5 一份存档只允许一个程序写入

**问题**（2026-12-03 你用两个终端窗口发现）：

```
                                   the file afterwards    history in memory
A: opens the file, 1+1             1+1                    A: 1+1
B: opens the file, 2+2, quits      1+1, 2+2               B: 1+1, 2+2
A: 3+3, quits                      1+1, 3+3               A: 1+1, 3+3   (2+2 is gone)
```

每个程序都把完整的历史放在内存里，每次保存都把它整个写出去。A 不知道 B 保存过，所以 A 的下一次保存把 `2+2` 覆盖掉了，两个程序都没有任何提示。

**做法**（02 文档 D15）：

```
Session::open(file)
  |- (a path that is not a regular file is handled before this: §3.6)
  |- lock <file>.lock: flock, exclusive, do not wait  -- before the file is read
  |    |- taken ------> this program may write: the three cases in §3.4
  |    '- not taken --> read-only for the whole run:
  |                       the file is still read and checked; :history shows it
  |                       calculations work, but nothing is ever written
  |                       :recover and :reset are refused
  |                       a warning at the start, and "Not saved: ..." at the end
  '- the lock is released when the program ends, even when it crashes
```

用户看到的提示：

| 情况 | 启动时 | 退出时（本次运行有计算时） |
|---|---|---|
| 另一个 calc 程序正在用这份存档 | `Warning: another calc program is using the session file '…'.`，并说明可以计算、不会保存，要保存就先退出另一个，再重新启动 | `Not saved: N calculation(s) from this run, because another calc program is using '…'.` |
| 锁文件建不了（例如文件夹不存在、没有写权限） | `Warning: cannot get write access to the session file '…' (…).`，括号里是原因 | `Not saved: …, because this program has no write access to '…'.` |

几个设计上的选择：

- **为什么另建一个锁文件，而不锁存档本身**：保存是“写 `.tmp` 再改名”，每次保存之后，存档名都指向一个新文件，加在旧文件上的锁就保护不了它。`<存档>.lock` 从来不被替换，也不被删除。
- **为什么用 `flock`**：锁属于“打开的文件”，程序结束时（包括崩溃和被强制结束）由操作系统释放 [公认]，所以崩溃不会留下一份永远锁着的存档。本机用 SIGKILL 结束持有锁的程序后，另一个程序马上可以写入 [已验证，macOS]。
- **为什么先加锁再读文件**：持有锁期间，没有别的 calc 程序会写这个文件，所以读到的历史一直和文件一致。
- **为什么只读到底**：只读程序的历史是启动时读到的。如果前一个程序退出后它接着保存，就会覆盖前一个程序后来保存的记录，也就是原来的问题。所以要保存，必须重新启动，重新读一遍存档。
- **两道防线**：`calculate()` 在只读时根本不保存；就算以后有代码直接调用保存，保存和改名备份的函数自己也会先检查锁（§4.9）。

### 3.6 存档的位置不是普通文件

**问题**（2026-12-07 审查时在临时文件夹里复现 [已验证]）：`--session` 指向一个文件夹时，旧代码先在文件夹旁边建了锁文件，再把文件夹当作“读不了的存档”，也就是损坏的存档。用户照着提示输入 `:reset`，程序就把整个文件夹改名为 `<名字>.damaged-1`，再在原来的位置写一个新存档。文件夹里的东西没有丢，但整个文件夹被挪走、换了名字。

**做法**：现在 `Session::open()` 的顺序是：

```
Session::open(file)
  |- the path exists but is not a regular file (a folder, a named pipe, a device, ...)
  |     --> leave it alone: no lock file, no reading, no writing, no renaming
  |         calculations work, but nothing is saved
  |         :recover and :reset are refused
  |         a warning at the start, and "Not saved: ..." at the end
  |- lock <file>.lock (§3.5)
  '- the three cases in §3.4
```

用户看到的提示（以文件夹为例；其他情况把 `a folder` 换成 `a named pipe`、`a socket`、`a device` 或 `a special file`）：

| 时候 | 提示 |
|---|---|
| 启动时 | `Warning: '…' is a folder, not a regular file, so it cannot be the session file.`，并说明可以计算、不会保存，要保存就用 `--session` 加一个文件名重新启动 |
| 输入 `:recover` 或 `:reset` | `Error: :reset cannot be used: '…' is a folder, not a regular file. Nothing was renamed or saved.` |
| 退出时（本次运行有计算时） | `Not saved: N calculation(s) from this run, because '…' is a folder, not a regular file.` |

几个设计上的选择：

- **为什么不再当作损坏的存档**：损坏的存档是一个内容不对的文件，改名备份之后可以重新开始；文件夹根本不是存档，改名只会把你的东西挪走。
- **为什么连锁文件也不建**：这次运行不会保存，锁没有用处；也不在你的文件夹旁边留下多余的文件。
- **为什么在加锁之前检查**：加锁会建锁文件，读取会把文件夹报成损坏。先检查，后面这些步骤就都不会发生。
- **符号链接**：检查时跟随符号链接（`fs::status`），看的是它指向的东西：指向普通文件的照常使用，指向文件夹的当作文件夹。
- **查不出类型的时候**：例如没有权限查看它所在的文件夹。这时不算“不是普通文件”，照旧往下走，由读取报告原因，它算作损坏的存档，和以前一样。
- **第二道防线**：`:recover` 和 `:reset` 改名之前再查一次路径。启动时是损坏的普通文件、后来被换成文件夹的，也不会被改名（§4.9）。

### 3.7 默认存档的位置

**问题**：2026-12-08 以前，不给 `--session` 时，存档是**当前文件夹**里的 `calc-session.txt`。在桌面运行一次、在仓库里运行一次，就是两份互不相干的历史；在哪里运行过，哪里就多一个存档。

**做法**（05 文档第 3 步）：存档每个用户一份，在哪个文件夹运行都一样。

```
calc without --session
  |- XDG_DATA_HOME is an absolute path --> $XDG_DATA_HOME/calc/session.txt
  |- else HOME is an absolute path     --> $HOME/.local/share/calc/session.txt
  |- else --> "calc: HOME is not set to an absolute path, ...", exit status 2
  |- create the folder if it is missing
  |     (if that fails: "calc: cannot create the folder '...': <reason>", then go on)
  '- Session::open(file), as before (§3.4-§3.6)
```

第一次运行时的提示：`Calculations will be saved in '~/.local/share/calc/session.txt'.`。提示里的路径都把主目录写成 `~`。

几个设计上的选择（理由详见 02 文档 D16）：

- **XDG 的规则**：`XDG_DATA_HOME` 是相对路径时当作没有设置，这是 XDG Base Directory 规范的要求 [公认]。macOS 也用同一条规则，CI 在 Linux 上测的就是 Mac 上用的代码。
- **文件夹建不成时为什么还往下走**：锁文件也建不成，`Session::open()` 就像拿不到锁一样，只计算、不保存，并说明原因（§3.5）。`main.cpp` 只多打印一行文件夹建不成的原因，不另写一套处理。
- **没有 `HOME` 时不退回当前文件夹**：那样存档又会随文件夹变化。程序说明原因后退出，`--session` 仍然能用。
- **`--session` 不创建文件夹**：路径是你给的，文件夹不存在多半是写错了；锁文件建不成，程序只计算并说明原因，和以前一样。
- **什么时候写成 `~`**：只有真正在主目录里面的路径。`HOME` 是 `/Users/me` 时，`/Users/meg/x` 照原样写；`HOME` 是空的、相对路径或 `/` 时什么也不换。
- **旧存档不搬家**：旧的 `calc-session.txt` 照旧可以用 `--session calc-session.txt` 打开；README 写了新位置还没有存档时怎样把它移过去。
- **VS Code 用仓库里的 `calc-session.txt`**：正在开发的版本可能写出已安装的 `calc` 还不认识的行类型，而不认识的类型算作损坏（§3.4），所以开发时的计算不写进你自己的存档。

### 3.8 命令行的行编辑

**问题**：2026-12-08 以前，终端自己处理正在输入的一行（“规范模式”，canonical mode）：只能用 Backspace 删掉最后的字符；按 ← 只会打出 `^[[D`；也没法调出以前的输入。

**做法**（05 文档第 4 步；规则见 01 文档 §3.8，为什么自己写见 02 文档 D17）：等待输入一行时，把终端切换到原始模式（raw mode），每个键的字节直接交给 calc，由 calc 自己维护这一行、自己把它画出来。

```
bytes from the terminal --> KeyDecoder --> keys --> LineEditor --> the line and the cursor
                                                                            |
bytes to the terminal   <------------------------------ LineDisplay <-------'

line_editor.cpp: the three above, and LineReader, which joins them. No terminal in here.
terminal.cpp:    raw mode, signals, waiting for input, the window's width; TerminalLines.
```

分成这几块，是为了让大部分代码不用终端也能测试（02 文档 §1 原则 2）：`line_editor.cpp` 只做“字节进、字节出”的计算，单元测试直接喂按键的字节，再用一个模拟的终端屏幕（`tests/screen.hpp`）看显示得对不对；真正读写终端的 `terminal.cpp` 只有 150 行，由 `line_editing` 测试在伪终端里检查（§5）。

**按键送来的字节**：普通字符就是它的 UTF-8 字节；Enter 是 `\r`；Backspace 是 0x7F（有的终端发 0x08）；Ctrl 加字母是 1–26（Ctrl-A 是 1，Ctrl-C 是 3）。方向键这类键是以 ESC（0x1B）开头的一串字节：← 是 `ESC [ D`，Delete 是 `ESC [ 3 ~`，Home 在不同的终端里是 `ESC [ H`、`ESC [ 1 ~` 或 `ESC O H`。`KeyDecoder` 是一个状态机，一次收一个字节，凑齐一个键才交出去：

- 认识的序列：`ESC [` 或 `ESC O` 后面跟 `A B C D`（方向键）、`H`（Home）、`F`（End）；`ESC [ 1 ~` 和 `ESC [ 7 ~`（Home）、`ESC [ 4 ~` 和 `ESC [ 8 ~`（End）、`ESC [ 3 ~`（Delete）。
- 不认识的序列（Insert、F1、Ctrl 加方向键 `ESC [ 1 ; 5 D` 等）整个丢掉，不会把后半截当成文字打进这一行。超过 16 个字节的序列也整个丢掉。
- 单独按 Esc 键时，ESC 后面没有别的字节。所以收到 ESC 之后 100 毫秒内没有字节来，就当作按了 Esc 键，什么也不做。
- Alt 加一个字母，终端发 ESC 和这个字母：两个都丢掉。
- 不合法的 UTF-8（过长的写法、UTF-16 代理项、超过 U+10FFFF）和 C1 控制字符（U+0080–U+009F）丢掉。

**原始模式**（`terminal.cpp` 的 `RawMode`）：

| 设置 | 作用 |
|---|---|
| 去掉 `ICANON` | 每个键立刻交给程序，不等 Enter |
| 去掉 `ECHO` | 终端不自己显示打的字，由 calc 来画 |
| 去掉 `ISIG` | Ctrl-C 是一个普通的键（字节 3），不再产生 SIGINT 信号；Ctrl-Z、Ctrl-\ 同样 |
| 去掉 `IEXTEN` | Ctrl-V 不再表示“下一个字符原样输入” |
| 去掉 `ICRNL` | Enter 保持为 `\r`，不被换成 `\n` |
| 去掉 `IXON` | Ctrl-S、Ctrl-Q 不再暂停、继续输出 |
| 去掉 `BRKINT`、`INPCK`、`ISTRIP`，加上 `CS8` | 每个字节的 8 位都保留，UTF-8 需要 |
| `VMIN = 1`，`VTIME = 0` | `read()` 等到至少一个字节才返回 |

输出的设置（`OPOST`）不动，所以 `\n` 照样换到下一行的开头。

- **只在等待输入时是原始模式**。`TerminalLines::next_line()` 一开始创建一个 `RawMode` 对象，函数返回时它的析构函数恢复原来的设置（RAII）。计算和打印结果时，终端是正常模式。
- **用 `TCSADRAIN` 切换，不用 `TCSAFLUSH`**：`TCSAFLUSH` 会扔掉终端已经收到、程序还没读的输入。一次粘贴好几行时，calc 算第一行的时候，后面几行已经到了，用 `TCSAFLUSH` 它们就丢了。实验 [terminal_typeahead.cpp](experiments/terminal_typeahead.cpp)（macOS 27.0，Apple clang 21，2026-12-08）：一次送进 `x\ny\n`，程序读完 `x\n` 后切换到正常模式、再切换回原始模式，用 `TCSADRAIN` 时 `y\n` 还在，用 `TCSAFLUSH` 时什么也没有了 [已验证]。
- **信号**：calc 被信号结束时（关掉窗口是 SIGHUP，`kill` 是 SIGTERM，崩溃是 SIGSEGV、SIGABRT 等，一共 9 种），信号处理函数先恢复终端的设置，再恢复这个信号原来的处理方式，然后重新发出这个信号，让程序像没有这个处理函数一样结束，退出状态也一样。启动时已经被忽略的信号（例如 `nohup` 忽略 SIGHUP）保持忽略。SIGKILL（`kill -9`）没法捕获。
- **用 `select()` 等待输入，不用 `poll()`**：macOS 的 `poll` 手册页在 BUGS 一节说它不支持设备 [公认，手册]。（实验里 `poll` 对伪终端其实能用 [已验证]，但手册这样说，就不依赖它。）`select()` 可以带 100 毫秒的超时，用来判断单独的 Esc 键。
- **一次读到好几行**：粘贴时一次 `read()` 可能读到好几行。`LineReader::feed()` 处理到 Enter 就交出这一行，剩下的字节留给下一行，不丢掉。一批字节里的键全部处理完才画一次，粘贴时不会一个字一个字地闪。

**画这一行**（`LineDisplay::draw()`）：每次有变化，就回到提示符所在行的开头，擦掉到屏幕末尾的内容，把提示符和整行重新写一遍，再把光标移到该在的位置。要记住的只有一件事：光标现在在提示符下面的第几行。例如窗口宽 10 列，这一行是 `123456789012`，光标在 `5` 和 `6` 之间，原来在第 1 行：

```
  > 12345678       row 0
  9012             row 1

  ESC[1A \r ESC[J     up 1 row to row 0, to column 0, erase to the end of the screen
  > 123456789012      write it all: the terminal wraps it, the cursor ends after the 2 on row 1
  ESC[1A \r ESC[7C    up 1 row to row 0, to column 0, then 7 columns right: onto the 6
```

几个容易出错的地方：

- `ESC [ 0 A` 不是“不动”，而是上移 1 行：参数 0 和不写一样，都表示 1 [公认]。所以只在真要移动时才输出这样的序列。
- 一个字符写在一行的最后一列之后，终端的光标先留在这一行，等下一个字符来了才换行 [公认]。所以这一行刚好写满、光标又应该在下一行的开头时，要再输出 `\r\n`。
- 一行剩下 1 列、下一个字符是占 2 列的汉字时，终端把汉字整个放到下一行，这一行最后一列空着 [公认]。计算位置时用同样的规则：`column + width > columns` 就换行。
- 超过 1000 字节时，多出的字符不插入，只计数，并输出 `\a`，终端响一声或闪一下。

**字符的宽度**：`char_width()` 查两张表。组合用的符号（例如重音符号 U+0301）占 0 列，和它前面的字符算作一个字符，一起移动、一起删除；汉字、谚文、日文假名、全角符号和一部分 emoji 占 2 列；其他占 1 列。这是简化的表，不是完整的 Unicode 规则（§6）。

## 4. 关键代码导读

建议按这个顺序读代码。

### 4.1 错误类型：[error.hpp](../libs/expr/include/calc/expr/error.hpp)

- [error.hpp:17](../libs/expr/include/calc/expr/error.hpp#L17)：错误的种类。`Domain`（定义域：没有实数结果，例如 `(-8)^(1/3)`、`sqrt(-1)`）是第 5 步加入的，`Argument`（函数不接受这个参数值，例如 `root(8, 2.5)`）是第 6 步加入的。
- [error.hpp:36](../libs/expr/include/calc/expr/error.hpp#L36)：`Result<T>` 就是 `std::expected<T, Error>`。
- [error.hpp:39](../libs/expr/include/calc/expr/error.hpp#L39)：`fail(...)` 用来写 `return fail(ErrorKind::Syntax, "...", span);`，比每次手写 `std::unexpected(Error{...})` 短。

### 4.2 Lexer：把文字切成记号

- [lexer.cpp:107](../libs/expr/src/lexer.cpp#L107) `tokenize()`：从左到右扫描。空格和制表符跳过；数字交给 `read_number()`；字母切成名字（下一条）；`+ - * / ^ ( ) ,` 各成一个记号；其他字符都报错（连续的非 ASCII 字节一起标出）。
- [lexer.cpp:125](../libs/expr/src/lexer.cpp#L125)：**规则 R6**（第 6 步加入）。遇到字母，用 `longest_builtin_prefix()`（[builtins.cpp:51](../libs/expr/src/builtins.cpp#L51)）找从这里开始、大小写也相同的最长的内置名字；没有的话只取这一个字母。所以 `pie` 切成 `pi`、`e`，`exp` 是一个记号（`exp` 比 `e` 长），`junk` 切成 `j`、`u`、`n`、`k`。名字有没有定义，Lexer 不管，交给解析器（§4.3）。
- [lexer.cpp:46](../libs/expr/src/lexer.cpp#L46) `read_number()`：读一个数字。重点看两处：
  - [lexer.cpp:70](../libs/expr/src/lexer.cpp#L70)：**规则 R4**。数字后面紧跟的 `e` 或 `E` 一律当作指数开始，后面没有数字就报错。对所有数字一视同仁，所以 `1e` 和 `2e` 都是错误，v0.1 文档里“`2e` 合法、`1e` 报错”的矛盾不会出现。有了常数 `e` 以后，[lexer.cpp:80](../libs/expr/src/lexer.cpp#L80) 在 `2e` 这样的错误后面加上“2 乘常数 e 要写 `2*e`”（R8）。
  - [lexer.cpp:93](../libs/expr/src/lexer.cpp#L93)：**规则 N2**。数字转成 `double` 后，变成无穷大、落进次正规数范围，或者有非零数字却变成 0，都报“超出范围”。
- 数字文本怎样变成 `double`：[decimal.cpp:15](../libs/expr/src/decimal.cpp#L15) 用 `std::strtod`。它会四舍五入到最近的 `double`。它受 locale 影响，但程序从不调用 `setlocale`，所以小数点一直是 `.`（02 文档 D1 说明了为什么不用 `std::from_chars`）。
- 内置的名字都在一张表里（第 6 步加入）：[builtins.cpp:11](../libs/expr/src/builtins.cpp#L11) `kBuiltins`，每一项是名字、参数的个数（常数是 0）、一个正确用法的例子（错误信息里用，例如 `sqrt(2)`）和常数的值（`std::numbers::pi`、`std::numbers::e`）。以后加一个函数：在这张表里加一行，在 [builtins.hpp:11](../libs/expr/include/calc/expr/builtins.hpp#L11) 的 `Builtin` 里加一个种类，再在求值器的 `apply_function()` 里加一个 `case`（漏了的话，`-Wswitch` 会警告）。有一个单元测试逐个计算表里的例子，保证例子本身是对的。

### 4.3 Pratt 解析器：优先级和结合性

这是本轮最值得仔细理解的代码。

- [parser.cpp:20](../libs/expr/src/parser.cpp#L20) 和 [parser.cpp:25](../libs/expr/src/parser.cpp#L25)：每个中缀运算符有一对“绑定力”。`+ -` 是 10/11，`* /` 是 20/21，`^` 是 40/39。数字越大，运算符把两边的操作数抓得越紧。
- [parser.cpp:91](../libs/expr/src/parser.cpp#L91) `parse_expression(min_power)`：
  1. 先读一个操作数（`parse_operand()`）；
  2. 然后循环：看下一个记号是不是中缀运算符，并且它左边的绑定力不小于 `min_power`；
  3. 是的话，就用它右边的绑定力递归读右操作数，把两边组合成一个节点，继续循环；
  4. 不是的话就停下，把已经组合好的树交还给调用者。
- 用 `1+2*3` 走一遍：读到 `1`；看到 `+`（左 10 ≥ 0），用 11 去读右边；读到 `2`，看到 `*`（左 20 ≥ 11），用 21 读右边得到 `3`，组合成 `2*3`；回到外层，组合成 `1+(2*3)`。
- 再看 `1-2-3`：读到 `1`，看到 `-`，用 11 读右边；读到 `2` 后又看到 `-`，它的左绑定力 10 < 11，所以内层停下，只交回 `2`；外层先组合 `1-2`，再处理第二个 `-`，得到 `(1-2)-3`。这就是“左边 < 右边”让运算符左结合的原因。
- 最后看 `2^3^2`：读到 `2`，看到 `^`（左 40 ≥ 0），用 39 读右边；读到 `3` 后又看到 `^`，它的左绑定力 40 ≥ 39，所以内层不停，先组合 `3^2` 再交回；外层得到 `2^(3^2)` = 512。“左边 > 右边”让 `^` 右结合。
- [parser.cpp:42](../libs/expr/src/parser.cpp#L42)：一元负号用 30 读它的操作数。`*` 的左绑定力 20 < 30，所以 `-2*3` 是 `(-2)*3`；`^` 的 40 ≥ 30，所以 `-2^2` 是 `-(2^2)` = −4。`2^-3` 也能解析：`^` 右边的操作数以 `-` 开头，就是一个一元负号，得到 `2^(-3)`。
- [parser.cpp:113](../libs/expr/src/parser.cpp#L113) `parse_operand()`：处理数字、名字、一元负号、括号。括号里面用 `parse_expression(0)` 读一个完整的表达式，然后必须看到 `)`；到了输入末尾还没看到，就报错，并指向没有配对的 `(`（[parser.cpp:144](../libs/expr/src/parser.cpp#L144)）。其他记号出现在这里，说明缺了一个数字（`*2`、`^2`、`()`、`1+`、`root(,3)`）。
- 加入 `^` 时，解析器只改了三处：[parser.cpp:33](../libs/expr/src/parser.cpp#L33) 的绑定力 40/39，[parser.cpp:52](../libs/expr/src/parser.cpp#L52) 对应的节点种类 `Power`，[parser.cpp:159](../libs/expr/src/parser.cpp#L159) 开头是 `^` 时报缺少数字（`^2`）。`parse_expression()` 的循环一行没改。
- **名字和函数调用**（第 6 步加入），`parse_expression()` 的循环同样一行没改，函数调用只是一种新的操作数：
  - [parser.cpp:171](../libs/expr/src/parser.cpp#L171) `parse_name()`：名字是常数，就成为一个 `Constant` 节点；是 `Ans`，就成为一个 `Ans` 节点（[parser.cpp:176](../libs/expr/src/parser.cpp#L176)，第 8 步加入，§4.14）；是函数，就交给 `parse_call()`；没有定义，就交给 `unknown_name()` 报错。
  - [parser.cpp:183](../libs/expr/src/parser.cpp#L183) `parse_call()`：函数名后面必须是 `(`，否则报错，并给出正确用法的例子；调用的括号和普通括号一样经过 `enter_nesting()`（[parser.cpp:193](../libs/expr/src/parser.cpp#L193)），所以也受 64 层的限制；参数由 [parser.cpp:224](../libs/expr/src/parser.cpp#L224) `parse_arguments()` 读：用 `parse_expression(0)` 读一个，遇到逗号就再读一个；读完必须看到 `)`；最后检查个数：少了指向 `)`（[parser.cpp:207](../libs/expr/src/parser.cpp#L207)），多了指向多出来的参数（[parser.cpp:215](../libs/expr/src/parser.cpp#L215)）。
  - [parser.cpp:263](../libs/expr/src/parser.cpp#L263) `unknown_name()`：**规则 R7**。标出这个名字，连同紧跟在它后面的其他未定义的字母，所以 `1+2 junk` 标出整个 `junk`，而 `pijunk` 只标出 `junk`。整串字母（例如 `eXP`）或者这几个字母（例如 `piE` 里的 `E`）只差大小写就是一个内置名字时，提示正确的写法（[parser.cpp:275](../libs/expr/src/parser.cpp#L275)）。

### 4.4 完整消费输入和两个计数器

- [parser.cpp:70](../libs/expr/src/parser.cpp#L70)：**规则 S3**。解析完一个表达式后，下一个记号必须是 End，否则报错。`1 2`、`(1+2)3`、`2pi` 就是在这里被拒绝的。[parser.cpp:237](../libs/expr/src/parser.cpp#L237) `unexpected_after_operand()` 决定报哪一种错：多余的 `)`；用错地方的逗号（`1,5`）；未定义的名字（`2x`：先报 `x` 没有定义，因为即使写成 `2*x` 也算不出来）；其他情况报“缺少运算符”，提示写 `*`。
- [parser.cpp:295](../libs/expr/src/parser.cpp#L295) `count_operator()` 和 [parser.cpp:305](../libs/expr/src/parser.cpp#L305) `enter_nesting()`：每遇到一个运算符或一层嵌套就加一，超过上限就返回 `Limit` 错误。因为在递归之前检查，所以再深的输入也只会报错，不会耗尽栈空间。

### 4.5 求值器

- [evaluator.cpp:150](../libs/expr/src/evaluator.cpp#L150) `evaluate()`：对节点种类做 `switch`，递归地算左右两边。`Number` 和 `Constant` 直接返回节点里的值，`Ans` 返回 `context.ans`（[evaluator.cpp:155](../libs/expr/src/evaluator.cpp#L155)，第 8 步加入）。第二个参数 `context` 是计算环境：角度模式和 `Ans` 的值（第 7 步时这个参数只是 `angle_mode`，第 8 步改成 `Context`）。它一路往下传，角度模式交给 `apply_function()`（[evaluator.cpp:169](../libs/expr/src/evaluator.cpp#L169)）。这个参数没有默认值，所以每个调用的地方都必须写明用哪个环境，漏写会编译出错；写 `Context{}` 就是一个新会话的环境：弧度，`Ans` = 0（为什么由参数传进来，见 02 文档 §2）。
- [evaluator.cpp:195](../libs/expr/src/evaluator.cpp#L195)：除数为 0（包括 `0/0`）报错，位置指向除数。
- [evaluator.cpp:18](../libs/expr/src/evaluator.cpp#L18) `power()`：乘方先做两项检查，再交给 `std::pow`。`0` 的负数次幂报除以零（N8）；负底数配上不是整数的指数报定义域错误（N7），判断用 `std::trunc(exponent) != exponent`，只看这个 `double` 本身，所以 `1/3` 不行、`2/2` 可以。这两种情况 `std::pow` 会返回无穷大或 NaN [公认]，不先检查的话都会被当成溢出（§5 故意去掉检查时看到的）。`0^0` 由 `std::pow` 算出 1。负底数的错误信息提示改用 `cbrt(-8)` 或 `root(-8, 3)`（第 6 步加入）。
- [evaluator.cpp:200](../libs/expr/src/evaluator.cpp#L200)：乘方出错时，标出的是整个乘方（`node.span`），例如 `(-8)^(1/3)` 的全部：毛病出在底数和指数的搭配上，单看哪一边都没有错。除以零则只标出除数。
- [evaluator.cpp:162](../libs/expr/src/evaluator.cpp#L162)：函数调用（第 6 步加入）先从左到右算出各个参数，再交给 [evaluator.cpp:82](../libs/expr/src/evaluator.cpp#L82) `apply_function()`，按函数的种类 `switch`。定义域错误标出出错的参数，例如 `sqrt(-1)` 标出 `-1`；`root(-16, 4)` 标出整个调用，因为和负底数的乘方一样，错在 `x` 和 `n` 的搭配。三角函数的 `case`（[evaluator.cpp:106](../libs/expr/src/evaluator.cpp#L106) 起，第 7 步加入）只管定义域错误，计算交给 `trig.cpp`（§4.13）：`tangent()` 返回 `std::nullopt`（没有值）时报 `tan` 没有定义（[evaluator.cpp:110](../libs/expr/src/evaluator.cpp#L110)）；`asin`、`acos` 的参数不在 −1 到 1 之间时报错（[evaluator.cpp:117](../libs/expr/src/evaluator.cpp#L117)）。都标出参数。
- [evaluator.cpp:49](../libs/expr/src/evaluator.cpp#L49) `nth_root()`：`x ≥ 0` 的 n 次根（`root` 和 `cbrt` 都用它，负数的奇次根先取绝对值再加负号，见 [evaluator.cpp:65](../libs/expr/src/evaluator.cpp#L65) `root()`）。`n` 是 2、3 时用 `std::sqrt`、`std::cbrt`，其他用 `std::pow(x, 1/n)`。`1/n` 本身就有舍入误差，所以 `pow(1e6, 1.0/6)` 得 9.9999999999999982，不是 10 [已验证，本机]。因此再取最近的整数 `k`，用 [evaluator.cpp:36](../libs/expr/src/evaluator.cpp#L36) `is_exact_power()` 检查 `k` 的 `n` 次方是否恰好等于 `x`，是就返回 `k`：`root(1e6, 6)` 得到的就是 10。这个检查只做乘法：乘积一超过 `x` 就停，`k ≥ 2` 时乘积每次至少翻一倍，所以不超过 1100 次，`n` 再大也一样（`root(8, 1e300)` 也很快）。
- [evaluator.cpp:141](../libs/expr/src/evaluator.cpp#L141) `checked()`：每个运算符和函数的最后一道检查。操作数都是有限数，没有结果的几种情况（`0/0`、`0^-1`、`(-8)^0.5`、`sqrt(-1)`、`ln(0)`）也已经排除，所以结果不是有限数只能是溢出，例如 `10^400`、`exp(1000)`。结果太小时得到 0 或次正规数，不报错（N5），例如 `10^-400` 得 0。最后 `-0` 一律换成 `0`（[evaluator.cpp:145](../libs/expr/src/evaluator.cpp#L145)，规则 N6）。
- [evaluator.cpp:213](../libs/expr/src/evaluator.cpp#L213) `evaluate_text()`：检查长度 → 解析 → 求值，整条流程的入口。计算环境由调用它的 `Session` 传进来（§4.9）。一行以运算符开头时补上 `Ans` 不在这里做（§4.14），所以 `evaluate_text("*2", ...)` 仍然报缺少数字。

### 4.6 数字的两种文本形式

- [number.cpp:13](../libs/expr/src/number.cpp#L13) `format_for_display()`：给人看的，最多 10 位有效数字，`{:.10g}` 再把指数整理成 `1e20`、`1e-5` 的写法。
- [number.cpp:31](../libs/expr/src/number.cpp#L31) `format_exact()` 和 [number.cpp:41](../libs/expr/src/number.cpp#L41) `parse_exact()`：给程序存档用的。`std::to_chars` 写出能精确还原的最短文本，读回来得到完全相同的 `double`。测试覆盖了 `0.1+0.2`、`1/3`、最大值、最小值和次正规数。存档（§3.4）用的就是它们。

### 4.7 REPL

- [repl.cpp:57](../apps/cli/repl.cpp#L57) `StreamLines`：REPL 从 `LineSource` 取一行（[repl.cpp:313](../apps/cli/repl.cpp#L313)），不管这一行从哪里来。`StreamLines` 用 `read_line()` 从文件或管道读；另一个实现 `TerminalLines` 带行编辑（§4.12）。
- [repl.cpp:266](../apps/cli/repl.cpp#L266) `read_line()`：一个字符一个字符地读，最多保存 1000 字节，超出的部分只计数。这样即使有人粘贴一行几百万字符的文本，内存占用也有上限。行尾的 `\r` 会被去掉。
- [repl.cpp:318](../apps/cli/repl.cpp#L318)：带 `--echo` 运行时（`Options::echo_input`），读到一行就先在 `> ` 后面印出来，这样输入来自文件或管道时，输出读起来就和在终端里输入一样；transcript 测试靠它把输入印在读到它的位置（§5）。超长的行只印出保存下来的前 1000 字节。在终端里，终端自己会显示输入，所以 `--echo` 不起作用。
- [repl.cpp:320](../apps/cli/repl.cpp#L320)：先检查长度。超长的行没有被完整保存，所以只报告长度，不回显内容。
- [repl.cpp:333](../apps/cli/repl.cpp#L333)：算式交给 `session.calculate()`，求值、记入历史、保存都在里面完成。REPL 只负责打印：出错时（[repl.cpp:336](../apps/cli/repl.cpp#L336)）打印错误和标记，标记画在 `calculation.input` 上，也就是补上 `Ans` 以后的那一行（第 8 步起，§4.14），然后循环继续读下一行，这就是“出错后继续接受输入”；保存失败时（[repl.cpp:340](../apps/cli/repl.cpp#L340)）在结果后面加一行警告。
- [repl.cpp:286](../apps/cli/repl.cpp#L286) `error_marker()`：在错误位置下方画 `^`。前面的制表符原样复制，这样在终端里能对齐。
- [repl.cpp:95](../apps/cli/repl.cpp#L95) `print_session_status()`：启动时说明存档的情况：存档的位置不是普通文件时，只说明这一点（[repl.cpp:98](../apps/cli/repl.cpp#L98)，§3.6）；否则先说明能不能写入（不能写入时说明原因，§3.5），再说新建、恢复了几条，或者损坏的原因和两种恢复办法。路径都经过 `display_path()`，主目录写成 `~`（§4.11）。最后，角度模式是 DEG 时说一句 `Angle mode: DEG (degrees).`（[repl.cpp:139](../apps/cli/repl.cpp#L139)）；RAD 是默认的，不说。
- [repl.cpp:187](../apps/cli/repl.cpp#L187) `recover_or_reset()`：`:recover` 和 `:reset`。存档的位置不是普通文件时（[repl.cpp:189](../apps/cli/repl.cpp#L189)）、没有写权限时（[repl.cpp:196](../apps/cli/repl.cpp#L196)）和存档没有损坏时只报错，什么也不做。
- [repl.cpp:146](../apps/cli/repl.cpp#L146) `print_unsaved()`：退出时（[repl.cpp:347](../apps/cli/repl.cpp#L347)）如果本次运行有计算没有写进文件，说明有几条，以及原因：存档的位置不是普通文件、另一个程序在用、没有写权限、存档损坏，或者保存失败。第 7 步起，角度模式和存档里的不同时也算没有保存（[repl.cpp:149](../apps/cli/repl.cpp#L149)），例如 `Not saved: the angle mode (DEG) from this run, because ...`。
- [repl.cpp:247](../apps/cli/repl.cpp#L247)：命令名在第一个空格或制表符处切开，后面的部分去掉首尾的空白就是参数（第 7 步加入）。只有 `:mode` 用参数；`:modex` 仍然是不认识的命令。
- [repl.cpp:220](../apps/cli/repl.cpp#L220) `mode_command()`：`:mode` 不带参数时显示当前的模式，并说明怎样切换；`rad`、`deg` 交给 `Session::set_angle_mode()`（§4.9），它立刻保存，保存失败时在后面加一行警告（[repl.cpp:239](../apps/cli/repl.cpp#L239)）；别的参数报错，什么也不改（[repl.cpp:234](../apps/cli/repl.cpp#L234)）。

### 4.8 存档格式：[session_file.cpp](../libs/session/src/session_file.cpp) 和 [crc32.cpp](../libs/session/src/crc32.cpp)

这里只有纯函数：文字进，文字或检查结果出，不读写文件，所以测试它不需要真的文件。

- [crc32.cpp:9](../libs/session/src/crc32.cpp#L9) `crc32()`：逐位计算 CRC-32。可以把它想成“除法求余数”：把这一行的字节看成一个很长的二进制数，除以一个固定的 33 位数（多项式），余数就是校验和。[crc32.cpp:20](../libs/session/src/crc32.cpp#L20) 每次移出最低的一位，这一位是 1 就减去（异或）多项式。[crc32.cpp:12](../libs/session/src/crc32.cpp#L12) 的 `0xEDB88320` 是标准多项式 `0x04C11DB7` 倒过来写，因为这种 CRC 从每个字节的最低位算起。开始时余数是全 1（[crc32.cpp:13](../libs/session/src/crc32.cpp#L13)），最后再取反（[crc32.cpp:23](../libs/session/src/crc32.cpp#L23)），这是这种 CRC 的规定；从全 1 开始，开头多出几个 0 字节也会改变结果 [公认]。[crc32.cpp:16](../libs/session/src/crc32.cpp#L16) 先把 `char` 转成 `unsigned char`：在 `char` 有符号的平台上，0xFF 这样的字节是 −1，直接转成 32 位整数会变成 0xFFFFFFFF。测试用公认的校验值检查它：`crc32("123456789")` 是 `cbf43926`；本机 Python 的 `zlib.crc32` 对同样的输入、3 KB 和 1 MiB 的输入都给出同样的值 [已验证]。
- [session_file.cpp:28](../libs/session/src/session_file.cpp#L28) `checksum()`：把 CRC-32 写成 8 位小写十六进制数，不够 8 位在前面补 0（例如 `0010870c`）。
- [session_file.cpp:108](../libs/session/src/session_file.cpp#L108) `to_text()`：历史和角度模式 → 存档的文字。每一行先拼出“类型、结果、算式”，再在后面加上它的校验和（[session_file.cpp:113](../libs/session/src/session_file.cpp#L113)）。角度模式是 DEG 时，先在第一行后面写一行 `mode`（[session_file.cpp:116](../libs/session/src/session_file.cpp#L116)，第 7 步加入）。它总是写版本 2。
- [session_file.cpp:127](../libs/session/src/session_file.cpp#L127) `parse_text()`：存档的文字 → 记录和“第一个问题”。它**发现问题后继续检查**：只记下第一个问题（报告给用户），但把每条单独通过检查的记录都留下来，`:recover` 用的就是这些记录。
  - [session_file.cpp:154](../libs/session/src/session_file.cpp#L154)：第一行是 `calc-session 1` 就按版本 1 读；不是 `calc-session 2` 也不是 `calc-session 1`，记下问题，后面的行按版本 2 检查。
  - [session_file.cpp:160](../libs/session/src/session_file.cpp#L160)：最后一行以 `end` 开头，才把它当作行数的那一行；第一行和最后一行之间的都要单独检查（[session_file.cpp:170](../libs/session/src/session_file.cpp#L170) 按版本选检查的函数）。
  - [session_file.cpp:176](../libs/session/src/session_file.cpp#L176)：第二个通过检查的 `mode` 行也是问题，即使两行写的模式相同（第 7 步加入）。第一个的模式放进 `Parsed::angle_mode`（[session_file.cpp:178](../libs/session/src/session_file.cpp#L178)），文件有别的问题也照样放进去，`Session::open()` 会用它（§4.9）。
- [session_file.cpp:60](../libs/session/src/session_file.cpp#L60) `parse_line()`：检查版本 2 的一行。先用 `rfind` 找最后一个制表符（[session_file.cpp:62](../libs/session/src/session_file.cpp#L62)），切出校验和，和按前面的内容重新算出的比较（[session_file.cpp:65](../libs/session/src/session_file.cpp#L65)）。校验和对了，这一行就和程序写出时一模一样，再看类型和内容：`entry` 行（[session_file.cpp:72](../libs/session/src/session_file.cpp#L72)）交给 [session_file.cpp:33](../libs/session/src/session_file.cpp#L33) `parse_entry_fields()`，`mode` 行（[session_file.cpp:77](../libs/session/src/session_file.cpp#L77)，第 7 步加入）交给 [session_file.cpp:47](../libs/session/src/session_file.cpp#L47) `parse_mode_fields()`，别的类型报错（[session_file.cpp:85](../libs/session/src/session_file.cpp#L85)）。返回的 `Line`（[session_file.cpp:22](../libs/session/src/session_file.cpp#L22)）里有一条记录或者一个角度模式，两个 `std::optional` 里恰好一个有值。先查校验和，所以类型或内容坏了，报出的是“校验和不对”。
- [session_file.cpp:95](../libs/session/src/session_file.cpp#L95) `parse_version1_line()`：检查版本 1 的一行。[session_file.cpp:102](../libs/session/src/session_file.cpp#L102) 是重新计算后的**精确比较**：版本 1 保存的是精确值，差一位也说明这一行被改过。

### 4.9 Session：保存、恢复和损坏处理：[session.cpp](../libs/session/src/session.cpp)

- [session.cpp:124](../libs/session/src/session.cpp#L124) `Session::open()`：先看存档的位置是不是普通文件（[session.cpp:130](../libs/session/src/session.cpp#L130)），不是就记下它是什么，直接返回，不加锁也不读（§3.6）。然后对 `<存档>.lock` 加锁（[session.cpp:139](../libs/session/src/session.cpp#L139)），拿到就放进 `lock_`，拿不到就记下原因，这个会话从此只读。然后才看文件：文件不存在就是新的空会话（[session.cpp:146](../libs/session/src/session.cpp#L146)）；否则读入并检查，有任何问题就把 `damaged_` 设为真（[session.cpp:161](../libs/session/src/session.cpp#L161)），从此不再写这个文件。在这之前，先记下存档里的角度模式（[session.cpp:158](../libs/session/src/session.cpp#L158)，第 7 步加入），所以损坏的存档里通过检查的 `mode` 行照样起作用（§3.4）。
- [session.cpp:37](../libs/session/src/session.cpp#L37) `not_a_regular_file()`：用 `fs::status` 查路径的类型（跟随符号链接）。文件夹、命名管道、套接字、设备等返回给用户看的名字，例如 `"a folder"`；普通文件、不存在的路径和查不出类型的路径返回 `std::nullopt`，交给后面的步骤处理。
- 三个状态：`not_a_file()`（存档的位置不是普通文件，[session.hpp:84](../libs/session/include/calc/session/session.hpp#L84)）、`read_only()`（想加锁但没拿到，[session.hpp:88](../libs/session/include/calc/session/session.hpp#L88)）和 `damaged()`。`saving()` 只在持有锁、并且存档没有损坏时为真（[session.hpp:77](../libs/session/include/calc/session/session.hpp#L77)），也就是三个状态都不成立时。`read_only()` 看的是“有没有加锁失败的原因”，而不是“有没有锁”：位置不是普通文件时根本不加锁，既没有锁，也没有失败的原因，这时它不算只读。这样只要 `read_only()` 为真，`lock_problem()` 就一定有值，REPL 可以放心地读它。
- [session.cpp:171](../libs/session/src/session.cpp#L171) `calculate()`：先按 S7 补上 `Ans`（[session.cpp:172](../libs/session/src/session.cpp#L172)，第 8 步加入，§4.14）；求值失败就直接返回，什么也不记；成功就把补过的这一行记入历史（[session.cpp:177](../libs/session/src/session.cpp#L177)），删去超出 100 条的最旧记录，把“未保存”的条数加一，然后**只在 `saving()` 为真时**保存（[session.cpp:180](../libs/session/src/session.cpp#L180)）；`save()` 成功时把条数归零。求值用的计算环境由当前的角度模式和 `ans()` 组成（[session.cpp:173](../libs/session/src/session.cpp#L173)）。REPL 退出时用这个条数说明有几条没有保存。
- [session.cpp:205](../libs/session/src/session.cpp#L205) `save()`：没有锁就直接返回错误（[session.cpp:207](../libs/session/src/session.cpp#L207)），这是 §3.5 说的第二道防线；有锁才调用 [session.cpp:83](../libs/session/src/session.cpp#L83) `write_whole_file()`：先写 `.tmp`，再改名（[session.cpp:96](../libs/session/src/session.cpp#L96)）。写成功后把未保存的条数归零，并记下存档里现在的角度模式（[session.cpp:210](../libs/session/src/session.cpp#L210)）。第 7 步以前，归零分别写在 `calculate()` 和 `move_damaged_file_and_save()` 里，现在集中在这里，所以 `save()` 不再是 `const`。
- [session.cpp:188](../libs/session/src/session.cpp#L188) `set_angle_mode()`（第 7 步加入）：改模式；`saving()` 为真、而且新模式和存档里的不同时，立刻保存，返回保存失败的原因。不能保存时（只读、损坏等）只改内存里的模式，退出时 `print_unsaved()` 会说（§4.7）。`angle_mode_unsaved()`（[session.hpp:67](../libs/session/include/calc/session/session.hpp#L67)）比较当前的模式和存档里的模式。
- [session.cpp:217](../libs/session/src/session.cpp#L217) `move_damaged_file_and_save()`：`:recover` 和 `:reset` 共用的部分。存档的位置不是普通文件、没有锁、或者存档没有损坏，就直接返回错误（[session.cpp:219](../libs/session/src/session.cpp#L219)–[224](../libs/session/src/session.cpp#L224)）。改名之前再查一次路径的类型（[session.cpp:226](../libs/session/src/session.cpp#L226)），启动后被换成文件夹的不改名，这是 §3.6 说的第二道防线。然后先找一个没被占用的备份名（[session.cpp:106](../libs/session/src/session.cpp#L106)），改名（[session.cpp:234](../libs/session/src/session.cpp#L234)）成功之后才恢复保存；改名失败就返回错误，状态不变。
- 文件操作的错误没有“输入中的位置”，所以不用 `expr::Error`，而是 `std::expected<..., std::string>`：错误就是一句给用户看的英文说明。

### 4.10 存档锁：[file_lock.cpp](../libs/session/src/file_lock.cpp)

- [file_lock.cpp:18](../libs/session/src/file_lock.cpp#L18) `FileLock::acquire()`：用 `open()` 打开锁文件，没有就新建（[file_lock.cpp:20](../libs/session/src/file_lock.cpp#L20)）；再用 `flock(LOCK_EX | LOCK_NB)` 加锁（[file_lock.cpp:28](../libs/session/src/file_lock.cpp#L28)）：`LOCK_EX` 表示同时只能有一个持有者，`LOCK_NB` 表示拿不到就立即失败，不等待。失败的原因分两种（[file_lock.cpp:31](../libs/session/src/file_lock.cpp#L31)）：`EWOULDBLOCK` 说明别的程序拿着锁（`InUse`），其他都是 `Error`（例如文件夹不存在）。REPL 按这两种情况给出不同的提示。
- 持有锁，就是持有这个打开的文件。`FileLock` 只能移动、不能复制（[file_lock.hpp:14](../libs/session/include/calc/session/file_lock.hpp#L14)），所以同一把锁不会被关闭两次；析构时关闭文件，锁随之释放（[file_lock.cpp:53](../libs/session/src/file_lock.cpp#L53)）。`Session` 把它放在 `lock_` 里，整个会话期间都持有（[session.hpp:118](../libs/session/include/calc/session/session.hpp#L118)）。
- `O_CLOEXEC`：calc 以后如果启动别的程序，那个程序不会继承这把锁。
- 同一个程序里对同一个锁文件 `open()` 两次，得到的是两个独立的“打开的文件”，`flock` 同样会让第二次失败 [公认；本机单元测试已验证]。所以单元测试可以在一个进程里模拟两个程序；同时运行两个真实程序的测试是 `two_programs`（§5）。

### 4.11 默认存档的位置：[session_path.cpp](../apps/cli/session_path.cpp) 和 [main.cpp](../apps/cli/main.cpp)

- [session_path.cpp:5](../apps/cli/session_path.cpp#L5) `default_session_path()`：只用传进来的两个字符串算出路径，自己不读环境变量，所以单元测试可以直接试各种 `HOME` 和 `XDG_DATA_HOME`。先看 `XDG_DATA_HOME` 是不是绝对路径（[session_path.cpp:8](../apps/cli/session_path.cpp#L8)），再看 `HOME`（[session_path.cpp:11](../apps/cli/session_path.cpp#L11)）；都不是就返回错误信息（`std::expected`，错误即值，02 文档 D3）。
- [session_path.cpp:17](../apps/cli/session_path.cpp#L17) `display_path()`：先去掉 `HOME` 末尾的 `/`（[session_path.cpp:20](../apps/cli/session_path.cpp#L20)）；`HOME` 是空的、相对路径或 `/` 时什么也不换（[session_path.cpp:21](../apps/cli/session_path.cpp#L21)）；路径以 `HOME` 开头、而且紧接着是 `/` 时，才把这一段换成 `~`（[session_path.cpp:24](../apps/cli/session_path.cpp#L24)）。少了“紧接着是 `/`”这个条件，`HOME` 是 `/Users/me` 时，`/Users/meg/x` 会被写成 `~g/x`。
- [main.cpp:44](../apps/cli/main.cpp#L44) `environment()`：读一个环境变量，没有设置时返回空字符串。
- [main.cpp:89](../apps/cli/main.cpp#L89)：没有 `--session` 时才用默认存档；算不出来就说明原因，以状态 2 退出（[main.cpp:92](../apps/cli/main.cpp#L92)）。
- [main.cpp:101](../apps/cli/main.cpp#L101)：`create_directories` 创建存档所在的文件夹（已经存在时什么也不做），错误放进 `std::error_code`，不抛异常；失败时打印一行原因（[main.cpp:102](../apps/cli/main.cpp#L102)），然后照常打开存档，由 `Session::open()` 说明不能保存（§3.7）。
- [main.cpp:118](../apps/cli/main.cpp#L118)：把 `HOME` 交给 REPL（`Options::home`），REPL 的每条提示都用 `display_path()` 写路径。

### 4.12 行编辑：[line_editor.cpp](../apps/cli/line_editor.cpp) 和 [terminal.cpp](../apps/cli/terminal.cpp)

先看 [line_editor.hpp](../apps/cli/line_editor.hpp) 开头的图和各个类的注释，再按按键经过的顺序读。

- [main.cpp:52](../apps/cli/main.cpp#L52) `use_line_editing()`：标准输入和标准输出都是终端、`TERM` 不是 `dumb` 时才用行编辑。不用时和以前一样从 `std::cin` 读（[main.cpp:119](../apps/cli/main.cpp#L119)）；用时把恢复的算式交给 `TerminalLines`（[main.cpp:122](../apps/cli/main.cpp#L122)），所以第一次按 ↑ 出现的是最近的一条。
- [terminal.cpp:131](../apps/cli/terminal.cpp#L131) `TerminalLines::next_line()`：读一行的全过程。先把 calc 已经打印的内容送出去（[terminal.cpp:132](../apps/cli/terminal.cpp#L132)），再创建 `RawMode` 对象，切换到原始模式（[terminal.cpp:133](../apps/cli/terminal.cpp#L133)）；然后循环：把读到的字节交给 `LineReader`，把它要送给终端的字节写出去，直到这一行结束。函数无论从哪里返回，`raw_mode` 的析构函数都会恢复终端。
- [terminal.cpp:62](../apps/cli/terminal.cpp#L62) `RawMode`：构造函数切换（各个设置的作用见 §3.8 的表），用 `TCSADRAIN`（[terminal.cpp:80](../apps/cli/terminal.cpp#L80)）；析构函数恢复（[terminal.cpp:84](../apps/cli/terminal.cpp#L84)）。
- [terminal.cpp:36](../apps/cli/terminal.cpp#L36) `on_signal()`：信号处理函数里只能调用“异步信号安全”的函数，`tcsetattr`、`sigaction`、`raise` 都是 [公认，POSIX]；它读的全局变量 `raw_mode_on` 是 `volatile sig_atomic_t`（[terminal.cpp:25](../apps/cli/terminal.cpp#L25)），这是信号处理函数可以安全使用的类型。[terminal.cpp:39](../apps/cli/terminal.cpp#L39) 恢复这个信号原来的处理方式，[terminal.cpp:41](../apps/cli/terminal.cpp#L41) 重新发出它：处理函数返回后，信号按原来的方式结束程序。[terminal.cpp:51](../apps/cli/terminal.cpp#L51)：启动时已经被忽略的信号不接管。
- [terminal.cpp:100](../apps/cli/terminal.cpp#L100) `read_input()`：用 `select()` 等待输入；`briefly` 时最多等 100 毫秒（刚收到 ESC，看后面还有没有字节）。被信号打断（`EINTR`，例如窗口大小改变时的 SIGWINCH）就接着等（[terminal.cpp:108](../apps/cli/terminal.cpp#L108)）。
- [line_editor.cpp:155](../apps/cli/line_editor.cpp#L155) `KeyDecoder::add()`：一次一个字节的状态机。普通状态见 [line_editor.cpp:212](../apps/cli/line_editor.cpp#L212) `ground()`：控制字符变成键，ESC 进入 `Escape` 状态，UTF-8 字符的第一个字节进入 `Utf8` 状态。[line_editor.cpp:176](../apps/cli/line_editor.cpp#L176)：`ESC [` 之后收集参数，等到最后一个字节（0x40–0x7E），由 [line_editor.cpp:63](../apps/cli/line_editor.cpp#L63) `sequence_key()` 查出是哪个键；序列中间出现别的字节，序列丢掉，这个字节照常处理（[line_editor.cpp:190](../apps/cli/line_editor.cpp#L190)）。
- [line_editor.cpp:104](../apps/cli/line_editor.cpp#L104) `decode_utf8()`：把 1–4 个字节拼成一个码点：第一个字节给出最高的几位，后面每个字节再给 6 位（[line_editor.cpp:114](../apps/cli/line_editor.cpp#L114)）。[line_editor.cpp:118](../apps/cli/line_editor.cpp#L118) 拒绝过长的写法、代理项和超过 U+10FFFF 的码点。
- [line_editor.cpp:131](../apps/cli/line_editor.cpp#L131) `next_boundary()` 和 [line_editor.cpp:142](../apps/cli/line_editor.cpp#L142) `previous_boundary()`：光标只停在两个字符之间。往后走时跨过一个字符和跟在它后面的 0 列符号；往前走时先退到一个字符的第一个字节（[line_editor.cpp:146](../apps/cli/line_editor.cpp#L146)：UTF-8 的后续字节最高两位是 `10`），退到的是 0 列的符号就继续退。←、→、Backspace、Delete 都用这两个函数，所以不会把 `π` 拆开。
- [line_editor.cpp:270](../apps/cli/line_editor.cpp#L270) `LineEditor::press()`：一个键对这一行做什么。它只改 `text_` 和 `cursor_`，不管屏幕。
  - [line_editor.cpp:275](../apps/cli/line_editor.cpp#L275)：空行上打 `+ * / ^` 时，先插入 `Ans`（第 8 步加入，你选的 A1）。判断用的是 `calc_expr` 的 `needs_ans()`，`Session` 补 `Ans` 时用的 `with_ans()` 里面也是它（§4.14）。
  - [line_editor.cpp:324](../apps/cli/line_editor.cpp#L324) `insert()`：插入后超过 1000 字节就不插入，只把打不进去的字节数记进 `refused_`，并要求响铃。回车时 `line()` 报告的长度包括它们，所以 REPL 照旧报 `Input is too long`。
  - [line_editor.cpp:339](../apps/cli/line_editor.cpp#L339) `recall()`：↑、↓。离开一行之前，先把它现在的样子存进 `drafts_`（[line_editor.cpp:340](../apps/cli/line_editor.cpp#L340)），回到这一行时取出来。所以改了一半的旧行不会丢，以前的行本身也不变。
  - [line_editor.cpp:352](../apps/cli/line_editor.cpp#L352) `remember_line()`：回车时决定这一行记不记：空行、超长的行、和上一行相同的行不记；超过 1000 行时丢掉最旧的一行。
- [line_editor.cpp:363](../apps/cli/line_editor.cpp#L363) `LineDisplay::draw()`：§3.8 的画法。[line_editor.cpp:368](../apps/cli/line_editor.cpp#L368) 只在需要时才上移；[line_editor.cpp:381](../apps/cli/line_editor.cpp#L381) 是换行的规则，和终端的一样；[line_editor.cpp:404](../apps/cli/line_editor.cpp#L404)：光标应该在下一行的开头时，用 `\r\n` 移过去。
- [line_editor.cpp:431](../apps/cli/line_editor.cpp#L431) `LineReader::feed()`：把三块连起来。一批字节里的键一个一个交给 `LineEditor`；Ctrl-C 时在这一行后面写 `^C`，开始新的一行（[line_editor.cpp:444](../apps/cli/line_editor.cpp#L444)）；Enter 时交出这一行，剩下的字节留给下一行（[line_editor.cpp:456](../apps/cli/line_editor.cpp#L456)）；这一批处理完才画一次（[line_editor.cpp:461](../apps/cli/line_editor.cpp#L461)）。

### 4.13 三角函数和角度模式：[trig.cpp](../libs/expr/src/trig.cpp)

- 角度模式 `AngleMode`（[trig.hpp:9](../libs/expr/include/calc/expr/trig.hpp#L9)）只有 `Radians` 和 `Degrees` 两种。它由 `Session` 保管、写进存档（§4.9），计算时作为参数一路传下来（§4.5）。`calc_expr` 自己不记任何模式，所以同一个输入、同一个模式总是得到同一个结果，测试也不用先设置什么。
- **DEG：先在角度制里规约（N14）**。[trig.cpp:34](../libs/expr/src/trig.cpp#L34) `sin_cos_degrees()` 一次算出 sin 和 cos：
  1. [trig.cpp:36](../libs/expr/src/trig.cpp#L36)：去掉整圈，得到 0 ≤ r < 360。`fmod` 的结果总是精确的 [公认]。
  2. [trig.cpp:39](../libs/expr/src/trig.cpp#L39)：用比较数出 r 里有几个 90°，`d = r - 90*quarters` 也是精确的：r 不小于 `90*quarters`，也不超过它的两倍，这样的两个 `double` 相减没有舍入误差（Sterbenz 引理）[公认]。
  3. [trig.cpp:43](../libs/expr/src/trig.cpp#L43)：d 超过 45° 时改算 `90 - d`（同样精确），再交换 sin 和 cos，所以真正换算成弧度的角不超过 45°。30° 和 45° 直接用准确值（[trig.cpp:24](../libs/expr/src/trig.cpp#L24) `sin_cos_up_to_45_degrees()`）：`0.5`、`sqrt3/2`、`sqrt2/2`。
  4. [trig.cpp:51](../libs/expr/src/trig.cpp#L51)：把去掉的 90° 一个个加回来，每加一个，(sin, cos) 变成 (cos, −sin)；角度是负数时，最后给 sin 加上负号。

  换算成弧度以前的每一步都没有误差，所以 `sin(180)`、`cos(90)` 恰好是 0，`sin(30)` 恰好是 0.5，`tan(45)` 恰好是 1；直接算 `sin(180 * (pi / 180))` 得 1.2e-16 [已验证]。整数度里，sin 和 cos 是有理数的只有 30° 的倍数，tan 是有理数的只有 45° 的倍数（Niven 定理）[公认]，所以只有这些角需要准确值，上面的做法都照顾到了。
- **RAD：舍入误差以内的 π 的倍数（N15，你选的 A1）**。`pi` 这个 `double` 比真正的 π 小 1.2e-16，所以 `std::sin(pi)` 得 1.2246e-16，不是 0 [已验证]。[trig.cpp:71](../libs/expr/src/trig.cpp#L71) `snap_to_zero()`：|x| 不超过 10⁶（`kMaxSnappedRadians`，[trig.hpp:12](../libs/expr/include/calc/expr/trig.hpp#L12)），并且 |sin(x)| 小于 x 处相邻两个 `double` 的间隔（[trig.cpp:60](../libs/expr/src/trig.cpp#L60) `gap_at()`）时，就当作 0。在 π 的倍数附近，|sin(x)| 就是 x 到这个倍数的距离；距离比 x 本身的舍入误差还小，就说明 x 代表的就是这个倍数。cos 对 π/2 的奇数倍同理。
  - 为什么用一个间隔做标准：单元测试逐个检查了 10⁶ 以内所有的 `n*pi` 和 `n*pi/2`，全部当作了 0；改用半个间隔，就有 25158 个漏掉，因为 `n*pi` 本身的误差可以超过半个间隔 [已验证]。
  - 为什么只到 10⁶：间隔随 x 变大，普通的数也会开始被当作 π 的倍数。如果没有这个限制，第一个被当作 0 的整数是 80143857 [已验证]。10⁶ 以内的整数、10⁵ 以内的一位小数和 10⁴ 以内的两位小数都没有被改变 [已验证，单元测试逐个检查]。边界两边：`sin(318309*pi)`（约 999998）得 0，`sin(318310*pi)`（约 1000001）得 −8.258773996e-11 [已验证]。
  - `sin(3.14159265358979)` 不当作 0：它离 π 有 3.2e-15，比那里的间隔 4.4e-16 大得多，所以照实显示 3.231089149e-15（U7.4）。
- **tan（N16）**：[trig.cpp:113](../libs/expr/src/trig.cpp#L113) `tangent()` 在 tan 没有定义的地方返回 `std::nullopt`，由求值器报定义域错误（§4.5）。DEG 用规约后的 sin 除以 cos，cos 恰好是 0 时（90° 的奇数倍，[trig.cpp:116](../libs/expr/src/trig.cpp#L116)）没有定义；RAD 用同样的“当作 0”：cos 被当作 0 时（π/2 的奇数倍，[trig.cpp:119](../libs/expr/src/trig.cpp#L119)）没有定义，sin 被当作 0 时得 0，其他交给 `std::tan`。
- **反三角函数（N17）**：结果用当前的单位。DEG 下把弧度乘 `180/pi` 会差最后几位：`asin(0.5)` 会得 29.999999999999996 [已验证]。所以 [trig.cpp:85](../libs/expr/src/trig.cpp#L85) 起的三张表列出结果是整数度的输入（同样由 Niven 定理，只有这几个），查到就直接返回准确的度数（[trig.cpp:92](../libs/expr/src/trig.cpp#L92) `inverse_result()`）。
- 这些函数只看参数和模式，不读任何全局的东西。单元测试 [trig_tests.cpp](../tests/trig_tests.cpp) 直接调用它们，参考值用 `bc -l` 算到 50 位。

### 4.14 `Ans`：[ans.cpp](../libs/expr/src/ans.cpp)

第 8 步（2026-12-10）加入，规则见 01 文档 R10、S7。`Ans` 的值不存在表达式库里，而是由 `Session` 在每次计算时交给它。

- [evaluator.hpp:13](../libs/expr/include/calc/expr/evaluator.hpp#L13) `Context`：计算环境，装着角度模式和 `Ans` 的值。`evaluate()` 每次都要传入它，表达式库里没有全局变量，同一棵树配同一个 `Context`，结果总是一样。第 9 步的变量打算也放进这里，那时不用再改每个调用的地方。
- [builtins.cpp:14](../libs/expr/src/builtins.cpp#L14)：`Ans` 写进了内置名字表。所以按 R6，连在一起的 `A`、`n`、`s` 切成一个名字 `Ans`；按 R7，`ans`、`ANS` 自动提示 `Ans`。切名字和提示的代码都没有改。
- [parser.cpp:176](../libs/expr/src/parser.cpp#L176)：`Ans` 不做成 `Constant` 节点。常数的值在解析时就放进节点里，`Ans` 的值要到求值时才知道，所以它是单独的一种节点 `Ans`（[ast.cpp:27](../libs/expr/src/ast.cpp#L27) `make_ans()`），求值时返回 `context.ans`（[evaluator.cpp:155](../libs/expr/src/evaluator.cpp#L155)）。它是一个完整的数：`Ans` 是 −2 时，`Ans^2` 得 4，和 `(-2)^2` 一样。
- [session.hpp:58](../libs/session/include/calc/session/session.hpp#L58) `ans()`：历史记录最新一条的结果，历史是空的就是 0。`Ans` 不单独保存：重启后历史恢复了，`Ans` 也就回来了。存档里存的是完整的结果（§4.6 的 `format_exact()`），所以 `2/3` 之后即使重启，`Ans*3` 仍然正好是 2，而不是按屏幕上的 0.6666666667 算出的 2.0000000001。
- [ans.cpp:5](../libs/expr/src/ans.cpp#L5) `needs_ans()`：跳过开头的空格和制表符，看第一个字符是不是 [ans.hpp:11](../libs/expr/include/calc/expr/ans.hpp#L11) `kOperatorsAfterAns` 里的 `+ * / ^` 之一。里面没有 `-`：`-2` 是负二（S2）。[ans.cpp:10](../libs/expr/src/ans.cpp#L10) `with_ans()`：需要时在前面加上 `"Ans"`。
- 这条规则用在两个地方，判断都用 `needs_ans()`（`with_ans()` 里面也是调用它），所以两处的规则一定一样：
  1. [session.cpp:172](../libs/session/src/session.cpp#L172) `Session::calculate()`：计算以前先补上 `Ans`，所以从文件、管道读入的行也一样。补过的这一行放在 `Calculation::input`（[session.hpp:23](../libs/session/include/calc/session/session.hpp#L23)）里，记进历史；REPL 出错时也在它上面画错误标记（[repl.cpp:336](../apps/cli/repl.cpp#L336)），所以只打 `*` 时，标记指向 `Ans*` 的末尾。
  2. [line_editor.cpp:275](../apps/cli/line_editor.cpp#L275)：在终端里，空行上打这四个运算符时，先插入 `Ans`，马上就能看到要算的是什么（你选的 A1）。回车时这一行已经以 `Ans` 开头，`with_ans()` 不会再加。
- `evaluate_text()` 本身不补 `Ans`：`*2` 在表达式库里仍然是不完整的表达式（S5）。存档版本 1 靠重新计算检查（[session_file.cpp:98](../libs/session/src/session_file.cpp#L98)），它用的是 `Context{}`，也不补 `Ans`：以前的 calc 从来没有保存过以运算符开头的行。

## 5. 测试

| 测试 | 内容 |
|---|---|
| [tests/expr_tests.cpp](../tests/expr_tests.cpp) | R1–R10、S1–S7、N2–N17 的每一条规则，乘方（2026-12-09 加入）的结合性、错误、溢出和下溢也在内；名字、函数和常数（2026-12-09 加入）：字母的切法、只差大小写的提示、函数调用的各种错误和标记的位置、每个函数的值（整数的根用 `==`，`exp`、`ln`、`log` 允许最后 2 位二进制的误差）、定义域和参数的错误、名字表里的每个例子都能算；三角函数（2026-12-10 加入）：两种模式下的值、`tan`、`asin`、`acos` 的定义域错误和标记、名字表里的例子在两种模式下都能算，R6 把 `asin` 切成一个名字、把 `cosh` 切成 `cos` 和 `h`；`Ans`（2026-12-10 加入）：`Context` 里的值、和其他运算符的组合、`Ans^2` 在 `Ans` 是负数时得正数、完整的精度、`ans` 和 `ANS` 的提示，以及 S7 的 `needs_ans()`、`with_ans()`（开头有空格、`-2`、空行都不加）；三个上限的边界值，包括 `^` 的长链和嵌套的函数调用；显示格式；精确格式的往返 |
| [tests/trig_tests.cpp](../tests/trig_tests.cpp) | 三角函数本身（2026-12-10 加入，§4.13）：DEG 下 −720° 到 720° 之间每个 15° 的倍数，30° 的倍数和 45° 的奇数倍恰好等于准确值；接近 90° 时的精度；`tan` 没有定义的地方；RAD 下 10⁶ 以内所有的 `n*pi` 和 `n*pi/2` 都当作 0，10⁶ 以内的整数、10⁵ 以内的一位小数和 10⁴ 以内的两位小数都不变，以及 10⁶ 的边界；反三角函数，包括 DEG 下准确的度数。参考值用 `bc -l` 算 |
| [tests/repl_tests.cpp](../tests/repl_tests.cpp) | 出错后继续、命令、空行、超长行、`read_line` 的边界、错误标记的对齐；重启后的 `:history`、损坏存档的提示和 `:recover`、保存失败时结果后面和退出时的提示；另一个程序在用存档时的警告、被拒绝的 `:recover` 和 `:reset`、退出时的提示；拿不到写权限时的提示；`--session` 指向文件夹时的警告、被拒绝的 `:reset` 和 `:recover`、退出时的提示，以及文件夹没有被改名；启动、恢复和 `:recover` 的提示里把主目录写成 `~`；`:mode` 的显示、切换和错误，保存失败时的警告，退出时说明角度模式没有保存（2026-12-10 加入）；`Ans` 和以运算符开头的行（2026-12-10 加入）：结果、错误标记画在 `Ans*` 上、`:history` 记 `Ans*2`、重启后的 `Ans`、`:help` 里的说明，以及补上的 `Ans` 也算在 1000 字节里 |
| [tests/session_path_tests.cpp](../tests/session_path_tests.cpp) | 默认存档的位置：`HOME` 末尾有没有 `/`；`XDG_DATA_HOME` 是绝对路径（这时不需要 `HOME`）或相对路径（被忽略）；没有可用的 `HOME` 时的错误。`~` 的写法：主目录里面的路径、主目录本身、`HOME` 末尾带 `/`；不在主目录里面的 `/Users/meg`、主目录外的路径、相对路径，以及 `HOME` 为空、为 `/`、为相对路径时都照原样写 |
| [tests/session_tests.cpp](../tests/session_tests.cpp) | CRC-32 的公认校验值；存档格式（版本 2）；结果的精确往返；版本 2 不重新计算算式；版本 2 的 20 种损坏和版本 1 的 7 种损坏各自报出的问题和留下的记录数；版本 1 的存档照常恢复，下一次保存（或 `:recover`）写成版本 2；保存和重启恢复；100 条上限；损坏的文件不被改动；`:recover`、`:reset` 和备份编号；读不了的文件；保存失败；残留的 `.tmp`；锁（同时只能有一个持有者、移动后仍然持有、析构时释放、锁文件保留）；第二个会话只读，但照样读入历史；两个会话不会静默丢失记录（双窗口问题在一个进程里的版本）；只读时不能 `:recover`、`:reset`；第一个会话结束后，下一个可以保存；建不了锁文件时只读；存档的位置不是普通文件（文件夹、指向文件夹的符号链接、命名管道）时不加锁、不读写、不改名，`:recover` 和 `:reset` 被拒绝；损坏的存档在启动后被换成文件夹时，`:reset` 不改名；角度模式（2026-12-10 加入）：只有 DEG 写模式行，模式行的各种错误，损坏的存档里好的模式行照样起作用，模式立刻保存、重启后恢复，只读或保存失败时知道模式没有保存，`:recover` 写出当前的模式；`Ans`（2026-12-10 加入）：每一步之后的 `ans()`、`Calculation::input` 和错误的位置、出错时 `Ans` 不变、历史里记补过的行、重启后的 `Ans` 完全相同、存档损坏时从 0 开始和 `:recover` 以后的值 |
| [tests/line_editor_tests.cpp](../tests/line_editor_tests.cpp) | 行编辑中不用终端的部分（2026-12-08 加入）：按键的字节（方向键的各种写法、不认识的和太长的序列、单独的 Esc、Alt 加字母、残缺和不合法的 UTF-8）；字符的宽度和边界（组合符号、汉字、全角符号）；编辑时不会拆开 `π` 和汉字；Enter、Ctrl-C、Ctrl-D；↑ 能翻到的行（出错的行和命令也记；空行、Ctrl-C 放弃的行、超长的行、重复的行不记；1000 行的上限）；改了一半的旧行；1000 字节的上限和响铃。显示用模拟的终端屏幕（[tests/screen.hpp](../tests/screen.hpp)）检查：10 列窗口里的换行、汉字的换行、刚好写满一行、`^C`、一次粘贴好几行；还有一个不用终端的 U4.5（80 列，每按一次键都检查光标，并确认从不输出 `ESC [ 0`）；空行上打 `+ * / ^` 先插入 `Ans`（2026-12-10 加入）：`-` 不插入，行里有字（包括空格）或光标移到行首时不插入，删空以后又插入，回车和 ↑ 得到的是带 `Ans` 的行 |
| [tests/two_programs.cpp](../tests/two_programs.cpp) | 同时运行两个真实的 `calc`，模拟两个终端窗口：A 计算 `1+1` 后保持打开；B 打开同一份存档，计算 `2+2`，试 `:recover` 和 `:reset`，然后退出；A 计算 `3+3` 后退出。检查 `2+2` 要么还在文件里，要么 B 说了它没有保存；再检查 B 的警告和文件的内容；最后再启动一次 B，确认它恢复了 A 的记录，并且能正常保存。它用 `popen()` 让 A 一直运行，所以只能在 POSIX 系统上运行 |
| [tests/line_editing_test.cpp](../tests/line_editing_test.cpp) | 在伪终端（pty）里运行真实的 `calc`，像终端一样把按键的字节送进去，用同一个模拟的屏幕检查显示（2026-12-08 加入）：U4.1–U4.5（U4.4 还检查退出后终端的设置和启动前相同，再打 `abc` 终端会回显）；一次粘贴 70 行（341 字节，比一次读的 256 字节多），每一行都算出来；被 SIGTERM、SIGHUP 结束时终端的设置恢复，退出状态表明是同一个信号；`TERM=dumb` 时、输入来自管道时（U4.6）、输出到文件时没有行编辑，也没有控制字符；U8.5（2026-12-10 加入）：空行上打 `*` 马上显示 `Ans*`，打 `-` 仍是 `-`，↑ 调出 `Ans*2`。只能在 POSIX 系统上运行 |
| [tests/transcripts/](../tests/transcripts/) 和 [tests/transcript_test.cpp](../tests/transcript_test.cpp) | transcript 测试（2026-12-08 加入）：每个文件是一段终端记录，写着几条命令和终端会显示的全部内容；`transcript_test` 在一个空文件夹里运行这些命令（`calc` 带 `--echo`），逐字比对。首个闭环的手动检查 L1–L12、U1.1、第 2 步的 U2.1–U2.4（读版本 1 的存档、截断的存档不被改动、`:recover` 留下完整的行、改了一个数字的行被校验和发现）和第 3 步的 U3.2–U3.4（在别的文件夹运行用的是同一份存档；`--session` 仍然能换文件；旧的 `calc-session.txt` 不被搬走，按 README 的两条命令能移过去）、第 4 步的 U4.6（输入来自管道时和以前一样）、第 5 步的 U5.1、U5.3–U5.5（乘方的结合性，负底数，`0` 的负数次幂、`0^0`、溢出和下溢，重启后恢复含 `^` 的算式）第 6 步的 U6.1、U6.3–U6.5（函数和常数的值，定义域和参数的错误，名字和参数个数的错误，负底数的错误里的提示）、第 7 步的 U7.1–U7.3、U7.5 以及 U7.4 的本程序部分（默认是 RAD，DEG 下的准确值，定义域错误，π 的倍数，模式的保存和恢复）和第 8 步的 U8.1、U8.3、U8.4（`Ans` 和以运算符开头的行，重启后的 `Ans`，新会话里的 `Ans` 和 `ans` 的提示）都写成了这种测试，格式见 `docs/tests.md` |
| [tests/cli_smoke.cmake](../tests/cli_smoke.cmake) | 启动真实的 `calc` 程序：用管道输入一组算式，检查输出和退出码；检查存档的内容（版本 2，带校验和），再启动一次检查 `:history`；损坏的存档（版本 1）在运行后一字不差，`:recover` 后备份和原文件相同、新存档是版本 2，再启动时恢复；`--session` 指向文件夹时，文件夹里的文件不变，旁边没有 `.damaged-1` 和 `.lock`；默认存档在 `HOME` 下的 `.local/share/calc/session.txt`，当前文件夹里没有 `calc-session.txt`；设置了 `XDG_DATA_HOME` 时存档在它下面；没有 `HOME` 时以状态 2 退出，`--session` 照样能用；存档的文件夹建不成时说明原因，只计算、不保存 |

用到真实文件的测试，都在系统临时目录里建一个新文件夹（[tests/test_files.hpp](../tests/test_files.hpp) 的 `TempDir`），测试结束时删掉；`cli_smoke`、`two_programs` 和 `line_editing` 分别在 `build/<预设>/tests/cli_smoke/`、`build/<预设>/tests/two_programs/` 和 `build/<预设>/tests/line_editing/` 里运行，每个 transcript 测试在 `build/<预设>/tests/transcripts/<文件名>/` 里运行。transcript 测试、`cli_smoke` 和 `line_editing` 把 `HOME` 设成它们自己的文件夹，并清除 `XDG_DATA_HOME`；`two_programs` 和单元测试总是指定存档的路径。所以没有一个测试会读写你真正的存档。

CTest 里的测试：`unit_tests`（整个 Catch2 测试程序）、`two_programs`、`line_editing`、`cli_smoke`，以及每个 transcript 文件一个测试（`transcript:<文件名>`）。没有用 Catch2 的 `catch_discover_tests` 把每个测试用例单独登记，原因见 §6。

为了确认测试真的会失败，2026-12-03 临时把 `* /` 的绑定力改成和 `+ -` 一样，重新构建后有 4 个测试失败，改回后全部通过。同一天对存档做了三次同样的检查：保存时不管是否暂停；去掉重新计算后的比较；`:recover` 不先改名备份。每一次 `unit_tests` 和 `cli_smoke` 都失败，改回后全部通过。

修复双窗口问题时先写测试，再改代码。在修复前的代码（提交 268893f）上运行 `two_programs`，它失败了：B 显示恢复了 1 条记录、算出 `= 4`，没有任何警告；A 退出后，文件里只剩 `1+1` 和 `3+3`，和你报告的现象相同。修复后又做了三次故意改坏的检查：(1) 让 `read_only()` 永远为假，等于没有锁：7 个单元测试用例和 `two_programs` 失败；(2) 保存时只看存档是否损坏、不看锁：1 个单元测试用例失败，`two_programs` 仍然通过，因为 `save()` 自己还会检查锁（第二道防线）；(3) `:recover`、`:reset` 不检查锁：1 个单元测试用例失败。每次改回后全部通过。

2026-12-07 修复“存档的位置是文件夹”（§3.6）时同样先写测试。在修复前的代码上，新的 REPL 测试和 `cli_smoke` 都失败了：文件夹被改名为 `<名字>.damaged-1`，旁边还多了一个锁文件。修复后做了两次故意改坏的检查：(1) `open()` 不再识别文件夹：3 个单元测试用例和 `cli_smoke` 失败；(2) `:reset` 改名之前不再查路径：1 个单元测试用例失败。每次改回后全部通过。

2026-12-08 改用校验和（存档格式版本 2）之后，做了四次故意改坏的检查：(1) 不检查校验和：`unit_tests` 和 U2.4 的 transcript 失败；(2) 不认识版本 1：`unit_tests`、`cli_smoke` 和 6 个 transcript（L10、L11、U2.1–U2.4）失败；(3) 把 CRC-32 的多项式改掉一位：`unit_tests`、`two_programs`、`cli_smoke` 和 3 个 transcript（U2.1、U2.3、U2.4）失败；(4) 不检查类型：`unit_tests` 失败。每次改回后全部通过。

2026-12-08 改为固定的存档位置（§3.7）之后，做了三次故意改坏的检查（CTest 一共 23 个测试）：(1) 默认存档仍然放在当前文件夹：12 个失败；(2) 不创建存档的文件夹：11 个失败；(3) 提示里不把主目录写成 `~`：13 个失败，包括 `unit_tests`。每次改回后全部通过。

2026-12-08 加入行编辑（§3.8）之后，做了三次故意改坏的检查（CTest 一共 25 个测试）：(1) 信号处理函数不恢复终端：`line_editing` 的 2 项检查失败（被 SIGTERM、SIGHUP 结束后，终端的设置没有恢复）；(2) 用 `TCSAFLUSH` 代替 `TCSADRAIN`：`line_editing` 的 2 项检查失败，都在一次粘贴 70 行的那次运行里；(3) 不需要上移时也输出 `ESC [ 0 A`：`line_editing` 的 5 项检查失败（U4.1、U4.2、U4.5 里按 ← 和 Backspace 之后光标的位置），`unit_tests` 的 6270 个断言里有 91 个失败。每次改回后全部通过。

写 `line_editing` 时遇到的三件事 [已验证，macOS 27.0，2026-12-08]：

- 测试不让 `calc` 成为伪终端的控制进程（不调用 `setsid`）：在 macOS 上，控制进程一结束，这个终端就被收回，之后测试读不到它的设置。实验 [pty_session_leader.cpp](experiments/pty_session_leader.cpp)：控制进程结束后，`tcgetattr` 失败（errno 25，ENOTTY），打的字也不再回显；普通的子进程结束后一切正常。
- 从原始模式切换回正常模式时，内核在 `c_lflag` 里设置了 `PENDIN`（“有输入等待重新显示”，macOS 的 `termios.h` 把它注明为状态）。所以比较终端的设置时，不比较 `PENDIN` 和 `FLUSHO` 这两个状态位，其他设置必须和启动前完全相同。
- 测试只发 SIGTERM 和 SIGHUP，不发 SIGSEGV、SIGABRT 这类默认会生成 core 文件的信号：macOS 会为这样结束的程序在主目录的 `~/Library/Logs/DiagnosticReports` 里写一份报告，而测试不能碰真正的主目录。这 9 种信号用的是同一个处理函数。

2026-12-09 加入乘方之后，做了四次故意改坏的检查（CTest 一共 29 个测试）：(1) `^` 的绑定力改成 39/40，变成左结合：`unit_tests` 和 2 个 transcript（U5.1、U5.5）失败；(2) 一元负号的绑定力改成 50，比 `^` 结合得紧：`unit_tests` 和 U5.1 的 transcript 失败；(3) 去掉负底数的检查：`unit_tests` 和 U5.3 的 transcript 失败，`(-8)^(1/3)` 报成了溢出；(4) 去掉 `0` 的负数次幂的检查：`unit_tests` 和 U5.4 的 transcript 失败，`0^-1` 也报成了溢出。每次改回后全部通过。

2026-12-09 加入名字、函数和常数之后，做了六次故意改坏的检查（CTest 一共 33 个测试）：(1) 切名字时取最短的内置名字，不取最长的：`unit_tests` 和 U6.1 的 transcript 失败（`exp` 被切成了 `e`、`x`、`p`）；(2) 去掉整数根的修正：`unit_tests` 失败，`root(1e6, 6)` 等 4 个断言不再恰好是整数，transcript 都通过（`root(81, 4)` 用 `pow` 也恰好得 3）；(3) 去掉 `sqrt` 的定义域检查：`unit_tests` 和 U6.3 的 transcript 失败，`sqrt(-1)` 报成了溢出；(4) 去掉“负数不能开偶次根”的检查：`unit_tests` 和 U6.3 的 transcript 失败；(5) 不给大小写的提示：`unit_tests` 和 U6.4 的 transcript 失败；(6) 函数调用的括号不计入嵌套：`unit_tests` 失败（65 层的 `sqrt(` 算出了结果，没有报超出上限）。每次改回后全部通过。

2026-12-10 加入三角函数和角度模式之后，做了十一次故意改坏的检查（CTest 一共 38 个测试）：(1) DEG 不先规约，直接换算成弧度：`unit_tests` 和 2 个 transcript（U7.2、U7.5）失败；(2) 去掉 30°、45° 的准确值：`unit_tests` 和 U7.2、U7.5 失败；(3) RAD 下不当作 0：`unit_tests` 和 U7.3、U7.4 失败；(4) 去掉 10⁶ 的限制：`unit_tests` 失败；(5) 去掉反三角函数的准确度数：`unit_tests` 和 U7.2 失败；(6) 切换模式时不保存：`unit_tests` 和 U7.5 失败；(7) RAD 时也写模式行：`unit_tests`、`two_programs`、`cli_smoke` 和 6 个 transcript（U2.1–U2.4、U3.3、U7.5）失败；(8) 损坏的存档不用其中的模式：`unit_tests` 失败；(9) `calculate()` 不管模式，总用 RAD：`unit_tests` 和 U7.2、U7.3、U7.5 失败；(10) 第二个模式行不算问题：`unit_tests` 失败；(11) 退出时不说没有保存的角度模式：`unit_tests` 失败。每次改回后全部通过。

2026-12-10 加入 `Ans` 之后，做了十一次故意改坏的检查（CTest 一共 41 个测试）：(1) 开头是 `^` 时不补 `Ans`：`unit_tests` 和 U8.1 的 transcript 失败；(2) 开头是 `-` 时也补 `Ans`：`unit_tests`、`line_editing` 和 2 个 transcript（U5.1、U8.1）失败，U5.1 里一行开头的 `-2^2` 变成了 `Ans-2^2`；(3) `with_ans()` 什么也不补：`unit_tests` 和 U8.1、U8.3 失败；(4) 求值时 `Ans` 总得 0，不用 `context.ans`：`unit_tests`、`line_editing` 和 U8.1、U8.3 失败；(5) `ans()` 取最旧的一条：`unit_tests` 和 U8.1、U8.3 失败；(6) 历史里记打进来的那一行，不记补过的：`unit_tests` 和 U8.1 失败；(7) 错误标记画在打进来的那一行上：`unit_tests` 和 U8.1 失败；(8) 行编辑不插入 `Ans`：`unit_tests` 和 `line_editing` 失败；(9) 行编辑在行里任何地方打运算符都插入 `Ans`：`unit_tests` 里 9 个行编辑的测试用例失败，`line_editing` 超时（很多检查各等满 10 秒，超过了 60 秒的上限）；(10) 名字表里写成 `ans`：`unit_tests`、`line_editing` 和 U8.1、U8.3、U8.4 失败；(11) 解析时把 `Ans` 当作值为 0 的常数：`unit_tests`、`line_editing` 和 U8.1、U8.3 失败。每次改回后全部通过。

## 6. 已知限制和未验证事项

- **Linux 和 GCC 没有在本机验证**：只由 CI 验证。2026-12-04，提交 a856d67 在 Ubuntu（GCC 15.2.0）上的构建和测试、ASan + UBSan 测试都通过 [已验证，CI 日志]。
- **本机 ASan**（2026-12-07 已解决）：安装 Command Line Tools 27.2（Apple clang 21）之后，`asan` 预设从零配置、构建，3 个测试全部通过 [已验证]。以前的情况：用 `asan` 预设（Apple clang 17）构建成功；直接运行 `build/asan/tests/calc_tests`，限时 30 秒，被强制结束，没有任何输出。这和 01 文档 §1 的观察一致，原因未确定。加入存档功能后，又运行了 ASan 版的 `calc` 程序本身（输入 `1+2*3`，限时 20 秒），同样没有任何输出，被强制结束（退出码 142），所以问题不只出在 Catch2 测试程序上。最初用 `catch_discover_tests` 时，构建过程会运行这个 ASan 测试程序来列出测试用例，它同样不结束，导致构建卡住（240 秒后被强制停止）；所以改成把整个测试程序登记为一个 CTest 测试，这样构建不再运行它，`ctest` 也有 120 秒的时间限制。
- 计算结果下溢时可能得到次正规数，显示的 10 位数字可能超过它实际的精度（01 文档 N5）。
- `^`、`exp`、`ln`、`log`、结果不是整数的 `root` 和三角函数（DEG 下是规约以后的那一步）都由 C 标准库计算。C++ 标准不要求它们给出最接近真值的 `double`，所以同一个计算在 macOS 和 Linux 上的结果可能差最后一位二进制 [公认]。显示只有 10 位有效数字，一般看不出这个差别 [估计]。`root(x, n)` 只在结果恰好是整数时修正 `pow` 的误差（§4.5）。
- 和 TI-84 Plus CE 有意的不同 [已验证，U5.2、U5.3：你 2026-12-09 在真机上测的]：`2^3^2` 本程序得 512（数学惯例，05 文档决定 4），TI-84 在 Classic 模式下从左往右算，得 64（MathPrint 模式下同样的按键得 512）；`(-8)^(1/3)` 本程序报定义域错误（N7），TI-84 得 −2。
- `2exp(1)` 是错误（R4：`2e` 是不完整的指数），错误信息提示的是 `2*e`，而这里想写的是 `2*exp(1)`；提示至少说明了 `e` 被当成了指数的开始。
- 现在加入新的内置名字，不会改变任何能算出结果的输入：这样的输入里，每串连在一起的字母恰好是一个内置名字（两个名字连在一起一定报错），而切名字时取最长的，新的名字插不进去。以后有了单个字母的变量和隐式乘法（05 文档第 9、12 步），新的名字就可能改变已有输入的切法，例如假如以后加入一个叫 `ab` 的函数，`ab` 就不再是 `a*b`。到那两步时要再看这个问题。
- RAD 下“当作 π 的倍数”（N15）只到 10⁶：再大的 π 的倍数照实显示误差，例如 `sin(318310*pi)` 得 −8.258773996e-11（§4.13）。反过来，10⁶ 以内一个不是 π 的倍数的数，如果碰巧离某个倍数不到一个间隔，也会被当作 0。整数、一位和两位小数都检查过，没有这样的数 [已验证]；其他的数没有逐个查，对任何一个数，碰上的可能都不到 10⁻¹⁰ [估计：按间隔和 π 的比算]。
- DEG 下的反三角函数只有表里的输入得到准确的度数（§4.13），其他的由弧度乘 `180/pi`，最后一两位二进制可能有误差，显示的 10 位里一般看不出来 [估计]。
- 和 TI-84 有意的不同：一行开头的 `-` 是负号（S2），不补 `Ans`；据我记忆，TI-84 的减号键在空行上会补 `Ans` [待核实：U8.2 是可选的对照，还没有做]。
- 在终端里，行里只有空格、或者把光标移到行首再打运算符时，不会显示 `Ans`，但计算时照样补上（01 文档 §3.8）：屏幕上是 `*2`，`:history` 里是 `Ans*2`。
- 补上的 `Ans` 也算在 1000 字节里（01 文档 §3.6）：从文件或管道读入一行 998–1000 字节、以运算符开头的算式，报的长度是补上以后的，比读入的多 3，例如读入 1000 字节报 1003 [已验证，单元测试]。在终端里，`Ans` 插入时就算在这一行里，没有这个差别。
- `cosh(1)` 报 `Missing '(' after cos`：按 R6 它被切成 `cos` 和 `h`。`arcsin(1)` 报 `Unknown name 'arc'`。以后加入双曲函数时，`cosh` 比 `cos` 长，会自动成为一个名字。
- 存档里有 `mode` 行（用过 DEG）时，第 7 步以前的 calc 会把它当作损坏：不认识 `mode` 这个类型（见下面“以后的版本加入新的行类型”一条）。只用 RAD 的存档没有这一行，不受影响 [按提交 5cfaa9e 的代码推断，没有用旧程序试过]。用 `cmake --install` 装过旧版本的话，重新装一次就不会这样。
- 错误信息是英文的。
- “一份存档只允许一个程序写入”（§3.5）有这些限制：
  - 只支持 macOS 和 Linux：锁用的是 POSIX `flock`，在 Windows 上编译会直接报错。
  - 只能挡住其他 calc 程序：`flock` 是“建议性”的锁，文本编辑器等别的程序照样可以修改存档 [公认]。
  - 在网络文件系统（如 NFS、SMB）或某些 FUSE 文件系统上，`flock` 可能不起作用，或者只在同一台电脑上有效 [待核实，没有测试]。
  - 用符号链接或硬链接，以另一个名字打开同一份存档时，锁文件不同，两个程序都能写入。第一次保存会把这个名字换成一个独立的新文件（因为保存是改名替换），之后两个名字下的历史各自独立：不会互相覆盖，但也没有任何提示 [已验证，macOS，2026-12-03]。
  - 只读的程序在另一个程序退出后也不会开始保存，要重新启动它。
  - 锁文件 `<存档>.lock` 留在存档旁边，不会自动删除。没有 calc 程序运行时可以删除它；在有程序运行时删除，之后启动的程序会新建一个锁文件，锁就不起作用了 [公认，没有测试]。
- 没有调用 fsync：断电时最后一次保存可能丢失。
- 版本 1 的存档靠重新计算检查（§3.4）：如果以后修正了四则运算的某个错误，旧存档里受影响的记录会被判为损坏。版本 2 不重新计算，不受影响。
- 校验和只防意外的损坏，不防故意的修改：用编辑器改了一行，再按同样的方法算出新的校验和，程序认不出来。
- 以后的版本加入新的行类型之后，用旧版本的程序打开新的存档，会把它当作损坏（原文件不动）。这时在旧版本里 `:recover` 会丢掉它不认识的行，它们只留在 `.damaged-N` 备份里。
- 暂停保存期间，如果损坏的文件被删除或改名，`:recover` 和 `:reset` 会因为改名失败而报错，要重启程序才能重新开始保存。
- 存档的位置不是普通文件时（§3.6），这次运行不保存，程序也不会改用别的文件；要保存，必须用 `--session` 加一个文件名重新启动。
- 默认存档只有一份（§3.7）：在两个终端窗口里同时运行不带 `--session` 的 calc，后启动的那个只计算、不保存（§3.5）。2026-12-08 以前，在两个不同的文件夹里运行，各用各的 `calc-session.txt`，不会这样。
- `--session` 指向的文件夹不存在时，程序不创建它，这次运行只计算、不保存。
- `:recover`、`:reset` 改名之前才查路径的类型，但查和改名之间仍有极短的时间差：如果恰好在这之间把存档换成文件夹，文件夹仍会被改名 [没有测试]。
- 保存与恢复、存档锁的手动测试只在 macOS 上做过；Linux 上只有 CI 的自动测试（2026-12-04 通过）。
- 行编辑（§3.8）有这些限制：
  - 只支持 macOS 和 Linux：用的是 POSIX 的 `termios`，在 Windows 上编译 `terminal.cpp` 会直接报错。
  - `kill -9`（SIGKILL）结束 calc 时没法恢复终端，终端可能停在原始模式：打的字不显示。打 `reset` 回车可以恢复（看不见也照样打）[公认，没有测试]。
  - 窗口大小改变时不立刻重画，下一次按键时才按新的宽度重画。正在编辑一行比窗口还宽的行时改变窗口大小，旧的几行可能留在屏幕上：各个终端重新排列已经显示的行的方式不同 [没有测试]。
  - 一行比整个窗口还高时（窗口很小，这一行又很长），光标回不到提示符所在的行，画面会乱 [没有测试]。
  - 字符的宽度用简化的表：一部分 emoji 和“宽度不定”的字符（例如 `·`），在不同的终端里宽度不同，可能和 calc 算的不一样，这时光标会错位。只涉及非 ASCII 字符，计算时它们本来就报错（R1）。
  - macOS 的“终端”App 里，Home、End 可能被用来滚动窗口，不发给程序；这时用 Ctrl-A、Ctrl-E [待核实：U4.7 没有说明用的是哪个终端]。
  - 不支持 Ctrl-Z（把程序挂到后台）：原始模式里它只是一个被忽略的键。
  - `line_editing` 测试只在 macOS 上运行过；Linux 上由 CI 运行。
- 错误标记 `^` 按字节对齐（§4.7 的 `error_marker()`）：输入里有 `π`、汉字这样占几个字节的字符时，`^` 的位置不对；`Input is too long: N characters` 的 N 也是字节数。行编辑之前就是这样，第 13 步接受 `π` 等字符时一起改。
