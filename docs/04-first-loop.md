# 04 · 首个闭环：设计与关键代码

> 状态：v0.5 · 2026-12-07
> 规则编号（R1–R9、S1–S5、N1–N6）见 [01 文档 §3](01-requirements.md#3-需求里没写但必须先定下来的事)；模块划分见 [02 文档 §2](02-architecture.md#2-首个闭环的模块)。
>
> **修订记录**
> - 2026-12-03 v0.1：计算部分（输入 → 求值或报错 → 继续）。
> - 2026-12-03 v0.2：加入保存与恢复（§3.4、§4.8、§4.9），更新 REPL 的行号、测试和已知限制。
> - 2026-12-03 v0.3：加入“一份存档只允许一个程序写入”（§3.5、§4.10），更新 REPL 和 Session 的说明与行号、测试和已知限制；§4.6 删去一句过时的话。
> - 2026-12-07 v0.4：§1 最后一句不再提课程检查 W1–W5（不再以课程作业为目标，见 03 文档 v0.3）。
> - 2026-12-07 v0.5：记录 CI 的实际结果：提交 a856d67 在 2026-12-04 的三个 CI 任务都通过（§6）。

## 1. 这一部分做了什么

一条从输入到结果的路径：

1. 读入一行 ASCII 算式；数字可以用科学计数法；
2. 支持 `+ - * /`、括号、优先级、一元负号；
3. 必须消费完整个输入；
4. 求值成功就显示结果，失败就给出明确的错误，并标出位置；
5. 出错之后继续接受下一条输入；
6. 每次计算成功后保存历史记录，下次启动时恢复；
7. 存档损坏时不改动它，并给出两种恢复办法；
8. 同一份存档同时只允许一个程序写入，其他程序只计算、不保存，并且会得到提示；
9. 超长输入、过深的嵌套、过长的运算链都受到限制。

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
- 在终端里运行时，每行前面有提示符 `> `；输入来自文件或管道时不显示提示符。
- 退出：`:quit`、`:q`，或者按 Ctrl-D。
- 历史记录默认保存在**当前目录**的 `calc-session.txt`。`--session 文件名` 可以换一个文件，例如 `build/debug/apps/cli/calc --session build/my-session.txt`。仓库根目录下的 `calc-session.txt*` 已写进 `.gitignore`，不会被提交。程序运行时，存档旁边还会出现一个锁文件，例如 `calc-session.txt.lock`（§3.5）。
- 命令：`:history` 列出历史记录，`:help`，`:quit`。`:recover` 和 `:reset` 只在存档损坏时有用（§3.4）。

## 3. 设计

### 3.1 一行输入的处理流程

```
"2*(3+4)-5/2"
   │ tokenize()        lexer.cpp     文字 → 记号（数字、运算符、括号）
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
   │ evaluate()        evaluator.cpp 语法树 → 数值（除以零、溢出）
   ▼
 11.5 ──format_for_display()──► "= 11.5"
```

任何一步出错，都直接返回一个 `Error`，后面的步骤不再执行。REPL 打印错误，然后读下一行。

### 3.2 错误怎样表示

- `Error` 有三部分：种类（`ErrorKind`）、一句英文说明、位置（`Span`，输入中的字节范围 `[begin, end)`）。
- 可能失败的函数返回 `Result<T>`，也就是 `std::expected<T, Error>`：要么是一个值，要么是一个错误。调用者必须先检查（`if (!result) ...`），不能假装没出错。
- 为什么不用异常：用户输错是家常便饭，不是“异常”情况；把错误当作普通的返回值，错误路径写在明处，也更容易测试（02 文档 D3）。

### 3.3 为什么要设三个上限

| 上限 | 数值 | 防止什么 |
|---|---|---|
| 一行的长度 | 1000 字节 | 内存和计算量没有边界 |
| 括号和一元负号的嵌套 | 64 层 | 解析、求值、析构都是递归的，嵌套太深会耗尽栈空间，让程序崩溃 |
| 运算符个数 | 256 个 | `1+1+…+1` 不需要括号，却会生成很深的左偏树，同样让递归变深 |

测试里专门检查了“刚好在上限”和“超过上限一点”两种情况，还检查了 10 万层括号只报错、不崩溃。

### 3.4 保存与恢复

**存档格式**（02 文档 D14）。例如计算过 `1+2*3` 和 `(1+2)*3` 之后，文件内容是（中间两行的空白是一个制表符）：

```
calc-session 1
7	1+2*3
9	(1+2)*3
end 2
```

- 第一行是格式名和版本号；中间每行一条记录：精确的结果、一个制表符、输入的算式；最后一行是记录的条数。每一行都以换行符结尾。
- 为什么用纯文本：可以直接用文本编辑器打开检查，也方便故意改坏它来测试恢复办法。
- 结果用 `format_exact()` 写出，读回来是完全相同的 `double`（§4.6）。
- 算式里可能有制表符（规则 R2），结果里不会有，所以只按**第一个**制表符切开。
- 最后一行的条数用来发现被截断的文件：文件只剩前一部分时，`end` 行要么没有，要么条数对不上；如果只少了最后的换行符，换行符的检查会发现。

**读取时的检查**：格式、条数、换行符、每个结果是不是合法的数字，并且把每条算式**重新计算一遍**，结果必须和保存的完全相同。任何一项不符合，整个文件就算作损坏。重新计算能发现被改过的结果；代价是以后如果计算规则变了（例如修正了某个错误），旧存档里受影响的记录也会被判为损坏，到那时要提升格式的版本号，并写转换旧存档的代码。

**保存**：每次计算成功后，把整个历史写进 `<存档>.tmp`，再把它改名为 `<存档>`。在 macOS 和 Linux 上，改名会一步替换掉旧文件（POSIX `rename` 的规定 [公认]），所以程序在保存中途崩溃时，留下的要么是旧文件，要么是新文件，不会是写了一半的文件。没有调用 fsync，断电时最后一次保存可能丢失（01 文档 §3.7）。

**启动时的三种情况**：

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

- `:recover` 保留损坏文件里**单独通过检查**的记录，后面接上本次运行的记录；`:reset` 只保留本次运行的记录。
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

## 4. 关键代码导读

建议按这个顺序读代码。

### 4.1 错误类型：[error.hpp](../libs/expr/include/calc/expr/error.hpp)

- [error.hpp:34](../libs/expr/include/calc/expr/error.hpp#L34)：`Result<T>` 就是 `std::expected<T, Error>`。
- [error.hpp:37](../libs/expr/include/calc/expr/error.hpp#L37)：`fail(...)` 用来写 `return fail(ErrorKind::Syntax, "...", span);`，比每次手写 `std::unexpected(Error{...})` 短。

### 4.2 Lexer：把文字切成记号

- [lexer.cpp:96](../libs/expr/src/lexer.cpp#L96) `tokenize()`：从左到右扫描。空格和制表符跳过；数字交给 `read_number()`；`+ - * / ( )` 各成一个记号；其他字符都报错，并且标出整段相同类型的字符（例如整个单词 `junk`）。
- [lexer.cpp:40](../libs/expr/src/lexer.cpp#L40) `read_number()`：读一个数字。重点看两处：
  - [lexer.cpp:64](../libs/expr/src/lexer.cpp#L64)：**规则 R4**。数字后面紧跟的 `e` 或 `E` 一律当作指数开始，后面没有数字就报错。对所有数字一视同仁，所以 `1e` 和 `2e` 都是错误，v0.1 文档里“`2e` 合法、`1e` 报错”的矛盾不会出现。
  - [lexer.cpp:82](../libs/expr/src/lexer.cpp#L82)：**规则 N2**。数字转成 `double` 后，变成无穷大、落进次正规数范围，或者有非零数字却变成 0，都报“超出范围”。
- 数字文本怎样变成 `double`：[decimal.cpp:15](../libs/expr/src/decimal.cpp#L15) 用 `std::strtod`。它会四舍五入到最近的 `double`。它受 locale 影响，但程序从不调用 `setlocale`，所以小数点一直是 `.`（02 文档 D1 说明了为什么不用 `std::from_chars`）。

### 4.3 Pratt 解析器：优先级和结合性

这是本轮最值得仔细理解的代码。

- [parser.cpp:19](../libs/expr/src/parser.cpp#L19) 和 [parser.cpp:24](../libs/expr/src/parser.cpp#L24)：每个中缀运算符有一对“绑定力”。`+ -` 是 10/11，`* /` 是 20/21。数字越大，运算符把两边的操作数抓得越紧。
- [parser.cpp:85](../libs/expr/src/parser.cpp#L85) `parse_expression(min_power)`：
  1. 先读一个操作数（`parse_operand()`）；
  2. 然后循环：看下一个记号是不是中缀运算符，并且它左边的绑定力不小于 `min_power`；
  3. 是的话，就用它右边的绑定力递归读右操作数，把两边组合成一个节点，继续循环；
  4. 不是的话就停下，把已经组合好的树交还给调用者。
- 用 `1+2*3` 走一遍：读到 `1`；看到 `+`（左 10 ≥ 0），用 11 去读右边；读到 `2`，看到 `*`（左 20 ≥ 11），用 21 读右边得到 `3`，组合成 `2*3`；回到外层，组合成 `1+(2*3)`。
- 再看 `1-2-3`：读到 `1`，看到 `-`，用 11 读右边；读到 `2` 后又看到 `-`，它的左绑定力 10 < 11，所以内层停下，只交回 `2`；外层先组合 `1-2`，再处理第二个 `-`，得到 `(1-2)-3`。这就是“左边 < 右边”让运算符左结合的原因。
- [parser.cpp:39](../libs/expr/src/parser.cpp#L39)：一元负号用 30 读它的操作数，所以 `-2*3` 是 `(-2)*3`。以后加入 `^` 时用 40/39，`-2^2` 就会是 `-(2^2)`。
- [parser.cpp:107](../libs/expr/src/parser.cpp#L107) `parse_operand()`：处理数字、一元负号、括号。括号里面用 `parse_expression(0)` 读一个完整的表达式，然后必须看到 `)`；到了输入末尾还没看到，就报错，并指向没有配对的 `(`（[parser.cpp:136](../libs/expr/src/parser.cpp#L136)）。其他记号出现在这里，说明缺了一个数字（`*2`、`()`、`1+`）。

### 4.4 完整消费输入和两个计数器

- [parser.cpp:65](../libs/expr/src/parser.cpp#L65)：**规则 S3**。解析完一个表达式后，下一个记号必须是 End，否则报错。`1 2`、`(1+2)3` 就是在这里被拒绝的。[parser.cpp:160](../libs/expr/src/parser.cpp#L160) 决定报“多余的 `)`”还是“缺少运算符”。
- [parser.cpp:172](../libs/expr/src/parser.cpp#L172) `count_operator()` 和 [parser.cpp:182](../libs/expr/src/parser.cpp#L182) `enter_nesting()`：每遇到一个运算符或一层嵌套就加一，超过上限就返回 `Limit` 错误。因为在递归之前检查，所以再深的输入也只会报错，不会耗尽栈空间。

### 4.5 求值器

- [evaluator.cpp:11](../libs/expr/src/evaluator.cpp#L11) `evaluate()`：对节点种类做 `switch`，递归地算左右两边。
- [evaluator.cpp:41](../libs/expr/src/evaluator.cpp#L41)：除数为 0（包括 `0/0`）报错，位置指向除数。
- [evaluator.cpp:48](../libs/expr/src/evaluator.cpp#L48)：两个操作数都是有限数，`0/0` 也已经排除，所以结果不是有限数只能是溢出。
- [evaluator.cpp:52](../libs/expr/src/evaluator.cpp#L52)：`-0` 一律换成 `0`（规则 N6）。
- [evaluator.cpp:58](../libs/expr/src/evaluator.cpp#L58) `evaluate_text()`：检查长度 → 解析 → 求值，整条流程的入口。

### 4.6 数字的两种文本形式

- [number.cpp:13](../libs/expr/src/number.cpp#L13) `format_for_display()`：给人看的，最多 10 位有效数字，`{:.10g}` 再把指数整理成 `1e20`、`1e-5` 的写法。
- [number.cpp:31](../libs/expr/src/number.cpp#L31) `format_exact()` 和 [number.cpp:41](../libs/expr/src/number.cpp#L41) `parse_exact()`：给程序存档用的。`std::to_chars` 写出能精确还原的最短文本，读回来得到完全相同的 `double`。测试覆盖了 `0.1+0.2`、`1/3`、最大值、最小值和次正规数。存档（§3.4）用的就是它们。

### 4.7 REPL

- [repl.cpp:162](../apps/cli/repl.cpp#L162) `read_line()`：一个字符一个字符地读，最多保存 1000 字节，超出的部分只计数。这样即使有人粘贴一行几百万字符的文本，内存占用也有上限。行尾的 `\r` 会被去掉。
- [repl.cpp:209](../apps/cli/repl.cpp#L209)：先检查长度。超长的行没有被完整保存，所以只报告长度，不回显内容。
- [repl.cpp:221](../apps/cli/repl.cpp#L221)：算式交给 `session.calculate()`，求值、记入历史、保存都在里面完成。REPL 只负责打印：出错时（[repl.cpp:223](../apps/cli/repl.cpp#L223)）打印错误和标记，然后循环继续读下一行，这就是“出错后继续接受输入”；保存失败时（[repl.cpp:227](../apps/cli/repl.cpp#L227)）在结果后面加一行警告。
- [repl.cpp:182](../apps/cli/repl.cpp#L182) `error_marker()`：在错误位置下方画 `^`。前面的制表符原样复制，这样在终端里能对齐。
- [repl.cpp:50](../apps/cli/repl.cpp#L50) `print_session_status()`：启动时说明存档的情况：先说明能不能写入（不能写入时说明原因，§3.5），再说新建、恢复了几条，或者损坏的原因和两种恢复办法。
- [repl.cpp:120](../apps/cli/repl.cpp#L120) `recover_or_reset()`：`:recover` 和 `:reset`。没有写权限时（[repl.cpp:121](../apps/cli/repl.cpp#L121)）和存档没有损坏时只报错，什么也不做。
- [repl.cpp:87](../apps/cli/repl.cpp#L87) `print_unsaved()`：退出时（[repl.cpp:233](../apps/cli/repl.cpp#L233)）如果本次运行有计算没有写进文件，说明有几条，以及原因：另一个程序在用、没有写权限、存档损坏，或者保存失败。

### 4.8 存档格式：[session_file.cpp](../libs/session/src/session_file.cpp)

这里只有纯函数：文字进，文字或检查结果出，不读写文件，所以测试它不需要真的文件。

- [session_file.cpp:36](../libs/session/src/session_file.cpp#L36) `to_text()`：历史 → 存档的文字。
- [session_file.cpp:49](../libs/session/src/session_file.cpp#L49) `parse_text()`：存档的文字 → 记录和“第一个问题”。它**发现问题后继续检查**：只记下第一个问题（报告给用户），但把每条单独通过检查的记录都留下来，`:recover` 用的就是这些记录。
- [session_file.cpp:77](../libs/session/src/session_file.cpp#L77)：最后一行以 `end` 开头，才把它当作条数行；第一行和最后一行之间的都是记录。
- [session_file.cpp:17](../libs/session/src/session_file.cpp#L17) `parse_entry()`：检查一条记录。[session_file.cpp:30](../libs/session/src/session_file.cpp#L30) 是重新计算后的**精确比较**：存档保存的是精确值，差一位也说明这一行被改过。

### 4.9 Session：保存、恢复和损坏处理：[session.cpp](../libs/session/src/session.cpp)

- [session.cpp:96](../libs/session/src/session.cpp#L96) `Session::open()`：先对 `<存档>.lock` 加锁（[session.cpp:104](../libs/session/src/session.cpp#L104)），拿到就放进 `lock_`，拿不到就记下原因，这个会话从此只读。然后才看文件：文件不存在就是新的空会话（[session.cpp:111](../libs/session/src/session.cpp#L111)）；否则读入并检查，有任何问题就把 `damaged_` 设为真（[session.cpp:123](../libs/session/src/session.cpp#L123)），从此不再写这个文件。
- 两个状态：`read_only()`（没有锁，[session.hpp:57](../libs/session/include/calc/session/session.hpp#L57)）和 `damaged()`。`saving()` 只在两者都不成立时为真（[session.hpp:51](../libs/session/include/calc/session/session.hpp#L51)）。
- [session.cpp:133](../libs/session/src/session.cpp#L133) `calculate()`：求值失败就直接返回，什么也不记；成功就记入历史，删去超出 100 条的最旧记录，把“未保存”的条数加一，然后**只在 `saving()` 为真时**保存（[session.cpp:140](../libs/session/src/session.cpp#L140)），保存成功后条数归零。REPL 退出时用这个条数说明有几条没有保存。
- [session.cpp:160](../libs/session/src/session.cpp#L160) `save()`：没有锁就直接返回错误（[session.cpp:162](../libs/session/src/session.cpp#L162)），这是 §3.5 说的第二道防线；有锁才调用 [session.cpp:55](../libs/session/src/session.cpp#L55) `write_whole_file()`：先写 `.tmp`，再改名（[session.cpp:68](../libs/session/src/session.cpp#L68)）。
- [session.cpp:166](../libs/session/src/session.cpp#L166) `move_damaged_file_and_save()`：`:recover` 和 `:reset` 共用的部分。没有锁、或者存档没有损坏，就直接返回错误（[session.cpp:168](../libs/session/src/session.cpp#L168)）。然后先找一个没被占用的备份名（[session.cpp:78](../libs/session/src/session.cpp#L78)），改名（[session.cpp:174](../libs/session/src/session.cpp#L174)）成功之后才恢复保存；改名失败就返回错误，状态不变。
- 文件操作的错误没有“输入中的位置”，所以不用 `expr::Error`，而是 `std::expected<..., std::string>`：错误就是一句给用户看的英文说明。

### 4.10 存档锁：[file_lock.cpp](../libs/session/src/file_lock.cpp)

- [file_lock.cpp:18](../libs/session/src/file_lock.cpp#L18) `FileLock::acquire()`：用 `open()` 打开锁文件，没有就新建（[file_lock.cpp:20](../libs/session/src/file_lock.cpp#L20)）；再用 `flock(LOCK_EX | LOCK_NB)` 加锁（[file_lock.cpp:28](../libs/session/src/file_lock.cpp#L28)）：`LOCK_EX` 表示同时只能有一个持有者，`LOCK_NB` 表示拿不到就立即失败，不等待。失败的原因分两种（[file_lock.cpp:31](../libs/session/src/file_lock.cpp#L31)）：`EWOULDBLOCK` 说明别的程序拿着锁（`InUse`），其他都是 `Error`（例如文件夹不存在）。REPL 按这两种情况给出不同的提示。
- 持有锁，就是持有这个打开的文件。`FileLock` 只能移动、不能复制（[file_lock.hpp:14](../libs/session/include/calc/session/file_lock.hpp#L14)），所以同一把锁不会被关闭两次；析构时关闭文件，锁随之释放（[file_lock.cpp:53](../libs/session/src/file_lock.cpp#L53)）。`Session` 把它放在 `lock_` 里，整个会话期间都持有（[session.hpp:85](../libs/session/include/calc/session/session.hpp#L85)）。
- `O_CLOEXEC`：calc 以后如果启动别的程序，那个程序不会继承这把锁。
- 同一个程序里对同一个锁文件 `open()` 两次，得到的是两个独立的“打开的文件”，`flock` 同样会让第二次失败 [公认；本机单元测试已验证]。所以单元测试可以在一个进程里模拟两个程序；同时运行两个真实程序的测试是 `two_programs`（§5）。

## 5. 测试

| 测试 | 内容 |
|---|---|
| [tests/expr_tests.cpp](../tests/expr_tests.cpp) | R1–R5、R9、S1–S5、N2–N6 的每一条规则；三个上限的边界值；显示格式；精确格式的往返 |
| [tests/repl_tests.cpp](../tests/repl_tests.cpp) | 出错后继续、命令、空行、超长行、`read_line` 的边界、错误标记的对齐；重启后的 `:history`、损坏存档的提示和 `:recover`、保存失败时结果后面和退出时的提示；另一个程序在用存档时的警告、被拒绝的 `:recover` 和 `:reset`、退出时的提示；拿不到写权限时的提示 |
| [tests/session_tests.cpp](../tests/session_tests.cpp) | 存档格式；结果的精确往返；13 种损坏各自报出的问题和留下的记录数；保存和重启恢复；100 条上限；损坏的文件不被改动；`:recover`、`:reset` 和备份编号；读不了的文件；保存失败；残留的 `.tmp`；锁（同时只能有一个持有者、移动后仍然持有、析构时释放、锁文件保留）；第二个会话只读，但照样读入历史；两个会话不会静默丢失记录（双窗口问题在一个进程里的版本）；只读时不能 `:recover`、`:reset`；第一个会话结束后，下一个可以保存；建不了锁文件时只读 |
| [tests/two_programs.cpp](../tests/two_programs.cpp) | 同时运行两个真实的 `calc`，模拟两个终端窗口：A 计算 `1+1` 后保持打开；B 打开同一份存档，计算 `2+2`，试 `:recover` 和 `:reset`，然后退出；A 计算 `3+3` 后退出。检查 `2+2` 要么还在文件里，要么 B 说了它没有保存；再检查 B 的警告和文件的内容；最后再启动一次 B，确认它恢复了 A 的记录，并且能正常保存。它用 `popen()` 让 A 一直运行，所以只能在 POSIX 系统上运行 |
| [tests/cli_smoke.cmake](../tests/cli_smoke.cmake) | 启动真实的 `calc` 程序：用管道输入一组算式，检查输出和退出码；检查存档的内容，再启动一次检查 `:history`；损坏的存档在运行后一字不差，`:recover` 后备份和原文件相同，再启动时恢复 |

用到真实文件的测试，都在系统临时目录里建一个新文件夹（[tests/test_files.hpp](../tests/test_files.hpp) 的 `TempDir`），测试结束时删掉；`cli_smoke` 和 `two_programs` 分别在 `build/<预设>/tests/cli_smoke/` 和 `build/<预设>/tests/two_programs/` 里运行。

CTest 里一共三个测试：`unit_tests`（整个 Catch2 测试程序）、`two_programs` 和 `cli_smoke`。没有用 Catch2 的 `catch_discover_tests` 把每个测试用例单独登记，原因见 §6。

为了确认测试真的会失败，2026-12-03 临时把 `* /` 的绑定力改成和 `+ -` 一样，重新构建后有 4 个测试失败，改回后全部通过。同一天对存档做了三次同样的检查：保存时不管是否暂停；去掉重新计算后的比较；`:recover` 不先改名备份。每一次 `unit_tests` 和 `cli_smoke` 都失败，改回后全部通过。

修复双窗口问题时先写测试，再改代码。在修复前的代码（提交 268893f）上运行 `two_programs`，它失败了：B 显示恢复了 1 条记录、算出 `= 4`，没有任何警告；A 退出后，文件里只剩 `1+1` 和 `3+3`，和你报告的现象相同。修复后又做了三次故意改坏的检查：(1) 让 `read_only()` 永远为假，等于没有锁：7 个单元测试用例和 `two_programs` 失败；(2) 保存时只看存档是否损坏、不看锁：1 个单元测试用例失败，`two_programs` 仍然通过，因为 `save()` 自己还会检查锁（第二道防线）；(3) `:recover`、`:reset` 不检查锁：1 个单元测试用例失败。每次改回后全部通过。

## 6. 已知限制和未验证事项

- **Linux 和 GCC 没有在本机验证**：只由 CI 验证。2026-12-04，提交 a856d67 在 Ubuntu（GCC 15.2.0）上的构建和测试、ASan + UBSan 测试都通过 [已验证，CI 日志]。
- **本机 ASan**：用本项目的 `asan` 预设（Apple clang 17）构建成功；直接运行 `build/asan/tests/calc_tests`，限时 30 秒，被强制结束，没有任何输出。这和 01 文档 §1 的观察一致，原因未确定。加入存档功能后，又运行了 ASan 版的 `calc` 程序本身（输入 `1+2*3`，限时 20 秒），同样没有任何输出，被强制结束（退出码 142），所以问题不只出在 Catch2 测试程序上。最初用 `catch_discover_tests` 时，构建过程会运行这个 ASan 测试程序来列出测试用例，它同样不结束，导致构建卡住（240 秒后被强制停止）；所以改成把整个测试程序登记为一个 CTest 测试，这样构建不再运行它，`ctest` 也有 120 秒的时间限制。
- 计算结果下溢时可能得到次正规数，显示的 10 位数字可能超过它实际的精度（01 文档 N5）。
- 错误信息是英文的。
- “一份存档只允许一个程序写入”（§3.5）有这些限制：
  - 只支持 macOS 和 Linux：锁用的是 POSIX `flock`，在 Windows 上编译会直接报错。
  - 只能挡住其他 calc 程序：`flock` 是“建议性”的锁，文本编辑器等别的程序照样可以修改存档 [公认]。
  - 在网络文件系统（如 NFS、SMB）或某些 FUSE 文件系统上，`flock` 可能不起作用，或者只在同一台电脑上有效 [待核实，没有测试]。
  - 用符号链接或硬链接，以另一个名字打开同一份存档时，锁文件不同，两个程序都能写入。第一次保存会把这个名字换成一个独立的新文件（因为保存是改名替换），之后两个名字下的历史各自独立：不会互相覆盖，但也没有任何提示 [已验证，macOS，2026-12-03]。
  - 只读的程序在另一个程序退出后也不会开始保存，要重新启动它。
  - 锁文件 `<存档>.lock` 留在存档旁边，不会自动删除。没有 calc 程序运行时可以删除它；在有程序运行时删除，之后启动的程序会新建一个锁文件，锁就不起作用了 [公认，没有测试]。
- 没有调用 fsync：断电时最后一次保存可能丢失。
- 计算规则以后改变时，旧存档里受影响的记录会被判为损坏（§3.4）。
- 暂停保存期间，如果损坏的文件被删除或改名，`:recover` 和 `:reset` 会因为改名失败而报错，要重启程序才能重新开始保存。
- 保存与恢复、存档锁的手动测试只在 macOS 上做过；Linux 上只有 CI 的自动测试（2026-12-04 通过）。
