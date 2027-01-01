# 04 · 首个闭环：设计与关键代码

> 状态：v0.27 · 2026-12-17
> 规则编号（R1–R12、S1–S11、N1–N18、T1–T4、G1–G5）见 [01 文档 §3](01-requirements.md#3-需求里没写但必须先定下来的事)；模块划分见 [02 文档 §2](02-architecture.md#2-首个闭环的模块)。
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
> - 2026-12-11 v0.18：变量和存储 `->`（05 文档第 9 步）。§1、§3.1、§3.4、§4.2–§4.5、§4.7–§4.9、§4.12、§4.14、§5、§6 相应更新；新增 §4.15，讲变量从输入到存档的整条路；§4.5 的 `evaluate_text()` 改名为 `evaluate_line()`；§4 里指向 `parser.cpp`、`evaluator.cpp`、`evaluator.hpp`、`ans.cpp`、`ans.hpp`、`repl.cpp`、`session_file.cpp`、`session.cpp`、`session.hpp`、`line_editor.cpp` 的行号按新代码重新标注。
> - 2026-12-11 v0.19：显示模式（05 文档第 10 步）。显示格式从 `number.cpp` 移到新的 `display.cpp`：§4.6 只留下指向它的一句，新增 §4.16 讲显示模式和舍入。§1、§3.1、§3.4、§4.7–§4.9、§5、§6 相应更新，指向代码的行号重新对过。
> - 2026-12-12 v0.20：`>Frac`（05 文档第 11 步）。新增 §4.17，讲 `fraction.cpp` 怎样用连分数找分数，以及 `>Frac` 从输入到显示的整条路；§1、§3.1、§4.2–§4.5、§4.7、§4.9、§4.12、§4.14、§5、§6 相应更新；§4 里指向 `lexer.cpp`、`parser.cpp`、`parser.hpp`、`ans.cpp`、`ans.hpp`、`repl.cpp`、`session.hpp` 的行号按新代码重新标注；修订记录里 v0.18 和 v0.19 的次序改正。
> - 2026-12-14 v0.21：§6 写上 U11.2 的 TI-84 对照的结果（TIHub 模拟器上 5 项都和本程序相同）。
> - 2026-12-14 v0.22：隐式乘法（05 文档第 12 步）。§4.3 讲 `parse_expression()` 的循环怎样把省略的 `*` 当作写出来的 `*`；§1、§4.2、§4.4、§4.15、§5、§6 相应更新；§4 里指向 `lexer.cpp`、`parser.cpp`、`repl.cpp` 的行号按新代码重新标注。
> - 2026-12-15 v0.23：自动补括号和 Unicode 符号（05 文档第 13 步）。新增 §4.18，讲 `parentheses.cpp` 怎样补 `)`、7 个符号怎样变成记号，以及其他字符的错误；§4.12 的 `decode_utf8()` 移到了 `libs/expr` 的 `utf8.cpp`；§4.7 的错误标记改为按列对齐；§1、§3.1、§3.8、§4.2、§4.9、§4.14、§4.17、§5、§6 相应更新；§4 里指向 `lexer.cpp`、`builtins.cpp`、`parser.cpp`、`repl.cpp`、`session.cpp`、`session.hpp`、`line_editor.cpp`、`ans.cpp`、`ans.hpp`、`fraction.cpp` 的行号按新代码重新标注。
> - 2026-12-15 v0.24：阶段 1 验收（05 文档第 14 步）。§6 里和 TI-84 有关的几条按模拟器上的对照（U14.1）改写，不再有 [待核实]；§5 写上 `:help` 行宽的测试和新的两个 transcript；启动时第一行改为 `Calculator. Type an expression …`，§4 里指向 `repl.cpp` 的行号按新代码重新标注。
> - 2026-12-15 v0.25：函数 Y1–Y9、Y0（05 文档第 15 步）。新增 §4.19，讲函数从定义到使用的整条路、循环引用、函数里的错误和两个新的上限；§3.3 改名为“为什么要设上限”；求值器分成了更小的函数，§4.5 按新代码改写；§1、§2、§3.1–§3.4、§4.1–§4.3、§4.7–§4.9、§4.14、§4.15、§4.18、§5、§6 相应更新；§4 里的行号按新代码重新标注。
> - 2026-12-16 v0.26：数值表 `:table`（05 文档第 16 步）。新增 §4.20，讲一条 `:table` 命令怎样变成对齐的表格，以及 x 的值为什么不直接算；§1、§2、§3.1、§3.3、§4.7、§4.9、§4.15、§4.19、§5、§6 相应更新；§4 里的行号按新代码重新标注。
> - 2026-12-17 v0.27：图像 `:graph`、`:window`、`:open`（05 文档第 17 步）。新增 §4.21，讲一个函数怎样变成折线、折线怎样变成 SVG 图片，以及会自己更新的网页；`:table` 读命令的一部分代码移到了 `command_parts.cpp`，写整个文件的 `write_whole_file()` 移到了 `whole_file.cpp`；§1、§2、§3.1、§3.3、§3.4、§4.7–§4.9、§4.11、§4.20、§5、§6 相应更新；§4 里的行号按新代码重新标注。

## 1. 这一部分做了什么

一条从输入到结果的路径：

1. 读入一行算式，用 ASCII 写，也可以用 `π √ × ÷ − → ►` 7 个符号（2026-12-15 加入，§4.18）；数字可以用科学计数法；
2. 支持 `+ - * / ^`、括号、优先级、一元负号，内置函数 `sqrt`、`cbrt`、`root`、`abs`、`exp`、`ln`、`log` 和常数 `pi`、`e`（`^`、函数和常数都是 2026-12-09 加入的），以及三角函数 `sin`、`cos`、`tan`、`asin`、`acos`、`atan`：角度用弧度或角度制，用 `:mode` 切换，模式也保存在存档里（2026-12-10 加入，§4.13）；还有 `Ans`：上一个结果，一行以 `+ * / ^` 开头时接着它算（2026-12-10 加入，§4.14）；以及变量：`5->A` 把 5 存进 A，以后 `A` 就是 5，`:vars` 列出所有变量，变量也保存在存档里（2026-12-11 加入，§4.15）；以及显示模式：`:mode sci`、`:mode eng`、`:mode fix 2` 等改变结果的写法，只改变显示，也保存在存档里（2026-12-11 加入，§4.16）；以及分数：一行最后写 `>Frac`，结果显示成分数，`0.75>Frac` 显示 `3/4`（2026-12-12 加入，§4.17）；以及省略乘号：`2pi`、`2(3+4)`、`AB` 不写 `*` 也是乘法，和写了 `*` 一样（2026-12-14 加入，§4.3）；以及自动补括号：缺少的 `)` 补在算式结束的地方，`2*(3+4` 得 14（2026-12-15 加入，§4.18）；以及自己定义的函数：`Y1=x^2-2` 以后 `Y1(3)` 得 7，函数里还可以用别的函数和变量，`:funcs` 列出所有函数，函数也保存在存档里（2026-12-15 加入，§4.19）；以及数值表：`:table Y1 Y2 from -2 to 2 step 0.5` 列出函数在这些 x 上的值（2026-12-16 加入，§4.20）；以及图像：`:graph Y1 Y2` 把函数画成一张图，在浏览器里看，`:window` 改变图里看到的范围，这个范围也保存在存档里（2026-12-17 加入，§4.21）；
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
- 命令：`:history`、`:vars`、`:funcs` 列出历史记录、变量和函数，`:table` 列出函数在许多个 x 上的值，`:graph` 画出函数，`:window` 显示或修改图的窗口，`:open` 再打开显示图的网页，`:mode` 显示和切换模式，`:help` 显示全部用法，`:quit` 退出。`:recover` 和 `:reset` 只在存档损坏时有用（§3.4）。

## 3. 设计

### 3.1 一行输入的处理流程

```
"2*(3+4)-5/2"
   │ tokenize()        lexer.cpp     文字 → 记号（数字、名字、函数名、运算符、括号、逗号、`->`、`>Frac`）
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

一行最后可以写 `->` 和一个变量（2026-12-11 加入）：`5*2->A` 切成 `Number(5) Star Number(2) Store Name(A) End`；`parse()` 先照常解析 `5*2`，再读 `Store` 和变量名，交出语法树和“要存进 A”；算出 10 以后，`Session` 才把 10 存进 A。变量的值也放在 `Context` 里，`A` 在树里是一个 `Variable` 节点（§4.15）。

显示结果时按当前的显示模式写（2026-12-11 加入）：FIX 2 下同一个 11.5 显示 `= 11.50`，SCI 下显示 `= 1.15e1`。显示模式只在最后这一步用到，计算不用它（§4.16）。

一行最后可以写 `>Frac`（2026-12-12 加入）：`0.75>Frac` 切成 `Number(0.75) ToFraction End`；`parse()` 记下“显示成分数”，值照常算出 0.75；最后显示时找到分数 3/4，显示 `= 3/4`。找不到分数时照常按显示模式显示（§4.17）。

计算之前，`Session` 还会补上缺少的 `)`（2026-12-15 加入）：补过 `Ans` 以后，`(1+2` 变成 `(1+2)`，`(1/3->A` 变成 `(1/3)->A`，再交给上面的流程（§4.18）。`π`、`×` 这些符号由 `tokenize()` 直接变成和 `pi`、`*` 一样的记号，后面的步骤看不出区别。

定义函数的行不走这条路（2026-12-15 加入）：`Y1=x^2-2` 由 REPL 认出来，`=` 后面的文字切成记号、解析成语法树，和文字一起存进 `Session` 的函数表，这时什么也不计算。以后 `2Y1(3)` 照常走上面的流程：`Y1` 是一个 `Function` 记号，`Y1(3)` 在树里是一个 `FunctionCall` 节点；求值时先算出参数 3，再拿 `x = 3` 去算 Y1 的那棵树，得 7，所以结果是 14（§4.19）。

`:table` 是一条命令，也不走这条路（2026-12-16 加入）：它先得出每一行的 x，再对每个 x、每个函数各算一次，最后把数字对齐打印出来。算一格用的就是算 `Y1(3)` 的那段代码（§4.20）。`:graph` 也是这样，只是 x 有 601 个，算出的值不打印，而是连成曲线（2026-12-17 加入，§4.21）。

任何一步出错，都直接返回一个 `Error`，后面的步骤不再执行。REPL 打印错误，然后读下一行。

### 3.2 错误怎样表示

- `Error` 有三部分：种类（`ErrorKind`）、一句英文说明、位置（`Span`，输入中的字节范围 `[begin, end)`）。错误出在这一行用到的函数里时，还有第四部分 `in_function`：哪个函数、当时的 x（2026-12-15 加入，§4.19）；这时位置是那个函数的文字里的位置。
- 可能失败的函数返回 `Result<T>`，也就是 `std::expected<T, Error>`：要么是一个值，要么是一个错误。调用者必须先检查（`if (!result) ...`），不能假装没出错。
- 为什么不用异常：用户输错是家常便饭，不是“异常”情况；把错误当作普通的返回值，错误路径写在明处，也更容易测试（02 文档 D3）。

### 3.3 为什么要设上限

| 上限 | 数值 | 防止什么 |
|---|---|---|
| 一行的长度 | 1000 字节 | 内存和计算量没有边界 |
| 括号（包括函数调用的括号）和一元负号的嵌套 | 64 层 | 解析、求值、析构都是递归的，嵌套太深会耗尽栈空间，让程序崩溃 |
| 运算符个数 | 256 个 | `1+1+…+1` 不需要括号，却会生成很深的左偏树，同样让递归变深；`2^2^…^2` 是右结合的，解析器每读一个 `^` 就多递归一层 |
| 一次计算里用函数的次数（2026-12-15 加入） | 10000 次 | 几个函数一个用一个、每个里把上一个用很多次时，次数是相乘的，一行很短的算式可以算很多年 |
| 求值时语法树加起来的层数（2026-12-15 加入） | 1000 层 | 嵌套和运算符的上限让一棵树最多约 320 层，但函数里用函数时，几棵树的层数会加起来，求值的递归同样会耗尽栈空间 |
| 一张数值表（2026-12-16 加入）或者一张图（2026-12-17 加入） | 表 1000 行，图 601 个 x；一共用 100000 次函数 | 每一格都是一次计算，一格最多用 10000 次函数；没有整张表的上限，10000 格就可能要算几十分钟 |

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
  - 类型写在最前面。`entry` 是一条历史记录，内容是精确的结果、一个制表符、输入的算式。`mode` 是一项设置（2026-12-10 加入），内容是设置的名字、一个制表符、它的值。有三项设置：角度模式，这一行是 `mode`、`angle`、`deg` 和校验和 `22dbea6f`，用制表符分开；2026-12-11 加入的记数法（`mode`、`notation`、`sci` 或 `eng`）和小数位数（`mode`、`decimals`、`0` 到 `9`，例如 FIX 2 是 `mode`、`decimals`、`2` 和校验和 `1684620f`）。`var` 是一个变量（2026-12-11 加入），内容是变量的字母、一个制表符、它的精确的值，例如 `var`、`A`、`7` 和校验和 `3741e304`。`func` 是一个函数（2026-12-15 加入），内容是函数名里的数字、一个制表符、`=` 后面的文字，例如 `func`、`1`、`x^2-2` 和校验和 `8239759f`。以后的绘图窗口也作为新的类型加进来，行的结构不变。
  - 角度模式是 RAD（默认）时不写 `mode` 行；是 DEG 时写在第一行后面（05 文档第 7 步的 B1）。所以只用 RAD 的存档和第 7 步以前的一模一样。显示模式也一样（05 文档第 10 步）：NORMAL 和 FLOAT（默认）时不写；不是默认值时，`notation` 行和 `decimals` 行写在角度那一行之后。所以只用默认显示模式的存档和第 10 步以前的一模一样。
  - 图的窗口不是 −10 到 10 时写一行 `window`，内容是四个数（2026-12-17 加入），例如 `window`、`-5`、`5`、`-3`、`3` 和校验和 `6a65d833`。它在 `mode` 行之后。没有改过窗口的存档和第 17 步以前的一模一样。
  - 每个有值的变量写一行 `var`，按字母顺序（先大写后小写）写在 `mode` 行之后、记录之前；没有变量时不写。所以没有存过变量的存档和第 9 步以前的一模一样。
  - 每个函数写一行 `func`，按 Y1 到 Y9、Y0 的次序写在 `var` 行之后、记录之前；没有函数时不写。所以没有定义过函数的存档和第 15 步以前的一模一样。
  - 校验和写在最后：这一行最后一个制表符之前的全部字节的 CRC-32，写成 8 位小写十六进制数（§4.8）。放在行末，打开文件时先看到内容；NMEA、Intel HEX 这些格式也把每行的校验和放在行末 [公认]。
- 为什么用纯文本：可以直接用文本编辑器打开检查，也方便故意改坏它来测试恢复办法。
- 结果用 `format_exact()` 写出，读回来是完全相同的 `double`（§4.6）。
- 怎样切开一行：校验和里没有制表符，所以**最后一个**制表符后面是校验和；类型里没有制表符，所以**第一个**制表符前面是类型；结果里也没有，所以剩下的部分按第一个制表符分开结果和算式。算式里可能有制表符（规则 R2），所以先切出其他部分，最后剩下的才是算式。`func` 行里函数的文字也可能有制表符，切法一样。
- 最后一行的行数用来发现被截断的文件：文件只剩前一部分时，`end` 行要么没有，要么行数对不上；如果只少了最后的换行符，换行符的检查会发现。中间丢了一行，行数也对不上。行数不分类型，所以程序还不认识的行也算在里面。

**读取时的检查**：先查第一行、换行符和最后一行的行数，再单独检查中间的每一行：

1. 校验和：按这一行的内容重新算 CRC-32，必须和行末写的完全相同。CRC-32 能发现所有不超过 32 位的连续错误，其他随机的改动只有大约 2⁻³²（约 43 亿分之一）的可能漏掉 [公认]。
2. 类型必须认识。以后的版本写的、这个程序还不认识的类型也算损坏，不跳过：跳过的话，下一次保存会把这些行丢掉。
3. 内容合法：`entry` 行的结果是合法的数字，算式不为空；`mode` 行的设置是 `angle`（值是 `rad` 或 `deg`）、`notation`（`normal`、`sci` 或 `eng`）或 `decimals`（`float` 或 `0` 到 `9` 中的一个数字）；`window` 行正好有四个合法的数字，而且能当窗口（01 文档 G2）；`var` 行的名字是一个能当变量的字母（不是 `e`，01 文档 R11），值是合法的数字；`func` 行的名字是一个数字（`0` 到 `9`），文字能当函数（01 文档 S11）。每项设置最多出现一次，同一个字母的变量、同一个函数也最多出现一次。

任何一项不符合，整个文件就算作损坏。**算式不再重新计算**：第 7 步以后，同一个算式在不同的时候可以得到不同的结果（`sin(30)` 取决于角度模式，`2*A` 取决于 A 当时的值），重新计算会把正常的存档误判为损坏（U7.5 检查了这一点：DEG 下算的 `sin(30) = 0.5`，切回 RAD 再重启，照样恢复，存档没有被判为损坏）。校验和只看文件里的字节，和计算规则无关，所以以后计算规则变了，存档也不受影响；用以后的版本才支持的写法（例如第 5 步的 `^`）保存的记录，现在的程序也能读回来。

函数的文字不一样：读的时候要解析一遍，因为用函数时要它的语法树（§4.19）。解析只看文字本身，不看角度模式、变量和别的函数，所以和存档里别的行、和它们的先后都没有关系；解析不了的 `func` 行算作损坏。这也要求以后的版本继续接受现在能用的写法，否则以前的存档会被当作损坏（03 文档 §1 的原则：已有输入的含义不变）。

校验和防的是意外的损坏和截断（05 文档 §2 决定 5），不防故意的修改：改了一行再重新算出它的校验和，程序认不出来 [公认]。

**版本 1**（2026-12-08 以前写的存档）仍然能读。它的第一行是 `calc-session 1`，中间每行是“结果、制表符、算式”，没有类型和校验和，所以照旧把每条算式**重新计算一遍**，结果必须和保存的完全相同。版本 1 里只有四则运算，以后的版本不改变它们的结果（01 文档 §3.1），所以这个检查一直有效。打开存档时不改文件；下一次保存（下一次成功的计算，或者 `:recover`、`:reset`）写成版本 2。版本 1 没有模式行，读进来是 RAD 和 NORMAL FLOAT。第一行两种都不是时，后面的行按版本 2 检查。

**保存**：每次计算成功后，以及 `:mode` 改了角度模式或显示模式、`:window` 改了窗口、定义或删除了函数时，把整个历史（模式和窗口不是默认值时还有它们的行，有变量、函数时也有它们的行）写进 `<存档>.tmp`，再把它改名为 `<存档>`。在 macOS 和 Linux 上，改名会一步替换掉旧文件（POSIX `rename` 的规定 [公认]），所以程序在保存中途崩溃时，留下的要么是旧文件，要么是新文件，不会是写了一半的文件。没有调用 fsync，断电时最后一次保存可能丢失（01 文档 §3.7）。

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
- 角度模式和显示模式都和历史一起恢复。存档损坏时，单独通过检查的 `mode` 行照样起作用，所以模式仍然是最后选的那个；`:recover` 和 `:reset` 写出的是当前的模式。图的窗口也一样（2026-12-17 加入）。
- 变量也和历史一起恢复，但存档损坏时先不用：在 `:recover` 或 `:reset` 以前只有本次运行存的变量，打存档里的 `A` 报未定义。角度模式不一样，是因为不用它的话，用 DEG 的人会悄悄得到弧度的结果；变量不用，只会报错，不会算错。`:recover` 留下单独通过检查的 `var` 行（同一个字母取第一行），再加上本次运行存的，同一个字母以本次运行的为准；`:reset` 只留本次运行的。函数和变量一样（2026-12-15 加入）：损坏时先不用，`Y1(2)` 报没有定义；`:recover` 留下单独通过检查的 `func` 行，再加上本次运行定义的，同一个函数以本次运行的为准。
- 两种办法都先改名备份。`N` 从 1 开始找第一个没被占用的编号，所以已有的备份也不会被覆盖。
- 如果不选，本次运行照常计算，只是不保存；退出时会提示有几条计算、哪些函数没有保存。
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

**字符的宽度**：`char_width()` 查两张表。组合用的符号（例如重音符号 U+0301）占 0 列，和它前面的字符算作一个字符，一起移动、一起删除；汉字、谚文、日文假名、全角符号和一部分 emoji 占 2 列；其他占 1 列，第 13 步接受的 `π √ × ÷ − → ►` 也是 1 列。这是简化的表，不是完整的 Unicode 规则（§6）。

## 4. 关键代码导读

建议按这个顺序读代码。

### 4.1 错误类型：[error.hpp](../libs/expr/include/calc/expr/error.hpp)

- [error.hpp:25](../libs/expr/include/calc/expr/error.hpp#L25)：错误的种类。`Domain`（定义域：没有实数结果，例如 `(-8)^(1/3)`、`sqrt(-1)`）是第 5 步加入的，`Argument`（函数不接受这个参数值，例如 `root(8, 2.5)`）是第 6 步加入的，`Circular`（函数用到了自己，例如 `Y4=Y4(x)+1`）是第 15 步加入的。
- [error.hpp:42](../libs/expr/include/calc/expr/error.hpp#L42)：`in_function`（第 15 步加入）平时是空的；错误出在用到的函数里时，装着 [error.hpp:20](../libs/expr/include/calc/expr/error.hpp#L20) `FunctionCall`：函数名里的数字和当时的 x（§4.19）。它有默认值 `{}`，所以以前写 `Error{kind, message, span}` 的地方都不用改。
- [error.hpp:48](../libs/expr/include/calc/expr/error.hpp#L48)：`Result<T>` 就是 `std::expected<T, Error>`。
- [error.hpp:51](../libs/expr/include/calc/expr/error.hpp#L51)：`fail(...)` 用来写 `return fail(ErrorKind::Syntax, "...", span);`，比每次手写 `std::unexpected(Error{...})` 短。

### 4.2 Lexer：把文字切成记号

- [lexer.cpp:230](../libs/expr/src/lexer.cpp#L230) `tokenize()`：从左到右扫描。空格和制表符跳过；数字交给 `read_number()`；`Y1` 这样的函数名是一个记号（[lexer.cpp:248](../libs/expr/src/lexer.cpp#L248)，第 15 步加入，§4.19）；其他字母切成名字（下一条）；`+ - * / ^ ( ) ,` 各成一个记号，连着写的 `->` 和 `>Frac` 也各是一个（第 9 步和第 11 步加入，见下面第三条）；`π √ × ÷ − → ►` 7 个符号变成和 ASCII 写法一样的记号（第 13 步加入，§4.18）；其他字符都报错，错误标记只标出那一个字符（第 13 步以前标出连续的非 ASCII 字节，§4.18）。`=` 也是其他字符（[lexer.cpp:300](../libs/expr/src/lexer.cpp#L300)）：定义函数的行走不到 Lexer（§4.19），所以在这里看到它，一定是用错了地方，错误信息说明它只用来定义函数。
- [lexer.cpp:255](../libs/expr/src/lexer.cpp#L255)：**规则 R6**（第 6 步加入）。遇到字母，用 `longest_builtin_prefix()`（[builtins.cpp:57](../libs/expr/src/builtins.cpp#L57)）找从这里开始、大小写也相同的最长的内置名字；没有的话只取这一个字母。所以 `pie` 切成 `pi`、`e`，`exp` 是一个记号（`exp` 比 `e` 长），`junk` 切成 `j`、`u`、`n`、`k`。名字有没有定义，Lexer 不管，交给解析器（§4.3）。
- [lexer.cpp:266](../libs/expr/src/lexer.cpp#L266)：**规则 S8**（第 9 步加入）。`->` 是一个 `Store` 记号。这个检查要放在运算符的前面：否则 `-` 先被当作减号，`5->A` 就切成了 `5`、`-`、`>`、`A`。第 11 步起，连着写的 `>Frac` 也是一个记号 `ToFraction`（[lexer.cpp:271](../libs/expr/src/lexer.cpp#L271)），大小写要对。别的 `>` 不是任何记号的开头（[lexer.cpp:299](../libs/expr/src/lexer.cpp#L299)），由 [lexer.cpp:142](../libs/expr/src/lexer.cpp#L142) `unexpected_arrow()` 报错（第 13 步以前叫 `unexpected_greater_than()`，现在单独的 `►` 也用它）：后面的四个字母只差大小写就是 `Frac` 时（`>frac`），报未定义的名字，提示 `>Frac`（[lexer.cpp:147](../libs/expr/src/lexer.cpp#L147)）；否则提示 `->` 和 `>Frac` 都要连着写，例如 `5- >A`、`0.75> Frac`。
- [lexer.cpp:56](../libs/expr/src/lexer.cpp#L56) `read_number()`：读一个数字。重点看两处：
  - [lexer.cpp:80](../libs/expr/src/lexer.cpp#L80)：**规则 R4**。数字后面紧跟的 `e` 或 `E` 一律当作指数开始，后面没有数字就报错。对所有数字一视同仁，所以 `1e` 和 `2e` 都是错误，v0.1 文档里“`2e` 合法、`1e` 报错”的矛盾不会出现。[lexer.cpp:90](../libs/expr/src/lexer.cpp#L90)：`e` 后面没有正负号时，错误信息还说明怎样写乘法：`2e` 提示 `2*e`（R8），`2exp(1)` 提示 `2*exp(...)`，`2E` 提示 `2*E`（后两个第 12 步加入）。R4 比省略的 `*`（R9）优先，是因为 Lexer 在解析器之前：`2e` 读不成数字就在这里报错，解析器根本看不到 `2` 和 `e` 两个记号。第 13 步起，`e` 后面是 `−`（U+2212）时提示指数的正负号写 `+` 或 `-`（[lexer.cpp:95](../libs/expr/src/lexer.cpp#L95)）：数字只用 ASCII 写（02 文档 D22）。
  - [lexer.cpp:114](../libs/expr/src/lexer.cpp#L114)：**规则 N2**。数字转成 `double` 后，变成无穷大、落进次正规数范围，或者有非零数字却变成 0，都报“超出范围”。
- 数字文本怎样变成 `double`：[decimal.cpp:15](../libs/expr/src/decimal.cpp#L15) 用 `std::strtod`。它会四舍五入到最近的 `double`。它受 locale 影响，但程序从不调用 `setlocale`，所以小数点一直是 `.`（02 文档 D1 说明了为什么不用 `std::from_chars`）。
- 内置的名字都在一张表里（第 6 步加入）：[builtins.cpp:13](../libs/expr/src/builtins.cpp#L13) `kBuiltins`，每一项是名字、参数的个数（常数是 0）、一个正确用法的例子（错误信息里用，例如 `sqrt(2)`）和常数的值（`std::numbers::pi`、`std::numbers::e`）。以后加一个函数：在这张表里加一行，在 [builtins.hpp:11](../libs/expr/include/calc/expr/builtins.hpp#L11) 的 `Builtin` 里加一个种类，再在求值器的 `apply_function()` 里加一个 `case`（漏了的话，`-Wswitch` 会警告）。有一个单元测试逐个计算表里的例子，保证例子本身是对的。

### 4.3 Pratt 解析器：优先级和结合性

这是本轮最值得仔细理解的代码。

- [parser.cpp:21](../libs/expr/src/parser.cpp#L21) 和 [parser.cpp:26](../libs/expr/src/parser.cpp#L26)：每个中缀运算符有一对“绑定力”。`+ -` 是 10/11，`* /` 是 20/21，`^` 是 40/39。数字越大，运算符把两边的操作数抓得越紧。
- [parser.cpp:167](../libs/expr/src/parser.cpp#L167) `parse_expression(min_power)`：
  1. 先读一个操作数（`parse_operand()`）；
  2. 然后循环：看下一个记号是不是中缀运算符，并且它左边的绑定力不小于 `min_power`；
  3. 是的话，就用它右边的绑定力递归读右操作数，把两边组合成一个节点，继续循环；
  4. 不是的话就停下，把已经组合好的树交还给调用者。
- 用 `1+2*3` 走一遍：读到 `1`；看到 `+`（左 10 ≥ 0），用 11 去读右边；读到 `2`，看到 `*`（左 20 ≥ 11），用 21 读右边得到 `3`，组合成 `2*3`；回到外层，组合成 `1+(2*3)`。
- 再看 `1-2-3`：读到 `1`，看到 `-`，用 11 读右边；读到 `2` 后又看到 `-`，它的左绑定力 10 < 11，所以内层停下，只交回 `2`；外层先组合 `1-2`，再处理第二个 `-`，得到 `(1-2)-3`。这就是“左边 < 右边”让运算符左结合的原因。
- 最后看 `2^3^2`：读到 `2`，看到 `^`（左 40 ≥ 0），用 39 读右边；读到 `3` 后又看到 `^`，它的左绑定力 40 ≥ 39，所以内层不停，先组合 `3^2` 再交回；外层得到 `2^(3^2)` = 512。“左边 > 右边”让 `^` 右结合。
- [parser.cpp:43](../libs/expr/src/parser.cpp#L43)：一元负号用 30 读它的操作数。`*` 的左绑定力 20 < 30，所以 `-2*3` 是 `(-2)*3`；`^` 的 40 ≥ 30，所以 `-2^2` 是 `-(2^2)` = −4。`2^-3` 也能解析：`^` 右边的操作数以 `-` 开头，就是一个一元负号，得到 `2^(-3)`。
- [parser.cpp:213](../libs/expr/src/parser.cpp#L213) `parse_operand()`：处理数字、名字、一元负号、括号。括号里面用 `parse_expression(0)` 读一个完整的表达式，然后必须看到 `)`；到了输入末尾还没看到，就报错，并指向没有配对的 `(`（[parser.cpp:246](../libs/expr/src/parser.cpp#L246)）。其他记号出现在这里，说明缺了一个数字（`*2`、`^2`、`()`、`1+`、`root(,3)`、`1+->A`、`1+>Frac`）。
- 加入 `^` 时，解析器只改了三处：[parser.cpp:34](../libs/expr/src/parser.cpp#L34) 的绑定力 40/39，[parser.cpp:53](../libs/expr/src/parser.cpp#L53) 对应的节点种类 `Power`，[parser.cpp:261](../libs/expr/src/parser.cpp#L261) 开头是 `^` 时报缺少数字（`^2`）。`parse_expression()` 的循环一行没改。
- **名字和函数调用**（第 6 步加入），`parse_expression()` 的循环同样一行没改，函数调用只是一种新的操作数。这里说的是普通的一行；函数 `Y1=…` 的文字里，名字的规则有几处不同（第 15 步加入，§4.19）：
  - [parser.cpp:277](../libs/expr/src/parser.cpp#L277) `parse_name()`：不是内置名字、但是有值的变量，就成为一个 `Variable` 节点（[parser.cpp:290](../libs/expr/src/parser.cpp#L290)，第 9 步加入，§4.15）；是常数，就成为一个 `Constant` 节点；是 `Ans`，就成为一个 `Ans` 节点（[parser.cpp:293](../libs/expr/src/parser.cpp#L293)，第 8 步加入，§4.14）；是函数，后面必须是 `(`，否则报错，并给出正确用法的例子（[parser.cpp:295](../libs/expr/src/parser.cpp#L295)），有 `(` 就交给 `parse_call()`；都不是，就交给 `unknown_name()` 报错。
  - [parser.cpp:346](../libs/expr/src/parser.cpp#L346) `parse_call()`：读函数名后面的括号和参数；内置函数和 `Y1(2)` 都用它（第 15 步起），函数的名字、参数的个数和例子由 [parser.cpp:74](../libs/expr/src/parser.cpp#L74) `Callee` 传进来。调用的括号和普通括号一样经过 `enter_nesting()`（[parser.cpp:349](../libs/expr/src/parser.cpp#L349)），所以也受 64 层的限制；参数由 [parser.cpp:380](../libs/expr/src/parser.cpp#L380) `parse_arguments()` 读：用 `parse_expression(0)` 读一个，遇到逗号就再读一个；读完必须看到 `)`；最后检查个数：少了指向 `)`（[parser.cpp:363](../libs/expr/src/parser.cpp#L363)），多了指向多出来的参数（[parser.cpp:371](../libs/expr/src/parser.cpp#L371)）。
  - [parser.cpp:474](../libs/expr/src/parser.cpp#L474) `unknown_name()`：**规则 R7**。标出这个名字，连同紧跟在它后面的其他未定义的字母，所以 `1+2 junk` 标出整个 `junk`，而 `pijunk` 只标出 `junk`。整串字母（例如 `eXP`）或者这几个字母（例如 `piE` 里的 `E`）只差大小写就是一个内置名字时，提示正确的写法（[parser.cpp:502](../libs/expr/src/parser.cpp#L502) `name_in_other_case()`）。第 9 步起，有值的变量也算定义了，标记到它前面为止（[parser.cpp:528](../libs/expr/src/parser.cpp#L528) `is_known()`）；没有这种提示、而未定义的是一个字母时，如果大小写相反的那个字母是有值的变量，就提示它（[parser.cpp:481](../libs/expr/src/parser.cpp#L481)，信息由 [variables.cpp:32](../libs/expr/src/variables.cpp#L32) `unknown_variable_message()` 写），例如 `A` 有值时打 `a`。内置名字的提示优先：`I` 有值时，`PI` 仍然提示 `pi`。

- **省略的 `*`**（第 12 步加入，01 文档 R9），`parse_expression()` 的循环里加了几行：
  - [parser.cpp:174](../libs/expr/src/parser.cpp#L174)：先用 [parser.cpp:198](../libs/expr/src/parser.cpp#L198) `multiplies_implicitly()` 看下一个记号：是名字、函数名（`2Y1(3)`，第 15 步加入）或 `(` 时，总是省略了 `*`；是数字时，只有前一个记号是 `)` 才是（`(1+2)3`）。数字后面的数字（`2 3`）和名字后面的数字（`A2`）不是，仍然报错（§4.4）。
  - 是省略的 `*` 时，就用 `*` 的绑定力 20/21（[parser.cpp:176](../libs/expr/src/parser.cpp#L176)），所以它和写出来的 `*`、`/` 一样，从左往右组合（05 文档决定 6，和 TI-84 一样）。它没有自己的记号，所以不调用 `advance()`（[parser.cpp:180](../libs/expr/src/parser.cpp#L180)）；它照样经过 `count_operator()`（[parser.cpp:183](../libs/expr/src/parser.cpp#L183)），超过上限时错误标在它后面的操作数上；组合成的是普通的 `Multiply` 节点（[parser.cpp:188](../libs/expr/src/parser.cpp#L188)），求值器不知道 `*` 是省略的。
  - 用 `1/2X` 走一遍：读到 `1`；看到 `/`（左 20 ≥ 0），用 21 读右边；读到 `2` 后，下一个是名字 `X`，算作 `*`，它的左绑定力 20 < 21，所以内层停下，只交回 `2`；外层先组合 `1/2`，再看到 `X`，还是省略的 `*`，左 20 ≥ 0，组合成 `(1/2)*X` = 1（`X` 是 2 时）。`2A^2` 里 `^` 的 40 比 21 大，所以是 `2*(A^2)`。
  - 第 12 步以前，两个操作数挨着写一定报错，所以以前能算出结果的输入，意思都没有变（01 文档 §3.1）。

### 4.4 完整消费输入和两个计数器

- [parser.cpp:119](../libs/expr/src/parser.cpp#L119)：**规则 S3**。解析完一个表达式（和后面可能有的 `-> 变量`、`>Frac`，§4.15、§4.17）后，下一个记号必须是 End，否则报错。`1 2`、`A2` 就是在这里被拒绝的（第 12 步以前还有 `(1+2)3`、`2pi`，现在它们是乘法，§4.3）。[parser.cpp:436](../libs/expr/src/parser.cpp#L436) `unexpected_after_operand()` 决定报哪一种错：多余的 `)`；用错地方的逗号（`1,5`）；括号或参数里的 `->`（`(1->A)`，第 9 步加入）和 `>Frac`（`(0.75>Frac)`，[parser.cpp:453](../libs/expr/src/parser.cpp#L453)，第 11 步加入）；其他情况只剩数字跟在数字或名字后面（`1 2`、`A2`，[parser.cpp:459](../libs/expr/src/parser.cpp#L459)），报“缺少运算符”，提示写 `*`。第 12 步起，操作数后面的名字和 `(` 都算省略了 `*`，不会到这里；所以 `2x` 在 `x` 没有值时由 `parse_name()` 报 `x` 没有定义，有值时是 `2*x`。
- [parser.cpp:543](../libs/expr/src/parser.cpp#L543) `count_operator()` 和 [parser.cpp:553](../libs/expr/src/parser.cpp#L553) `enter_nesting()`：每遇到一个运算符或一层嵌套就加一，超过上限就返回 `Limit` 错误。因为在递归之前检查，所以再深的输入也只会报错，不会耗尽栈空间。

### 4.5 求值器

- [evaluator.cpp:330](../libs/expr/src/evaluator.cpp#L330) `evaluate()`：建一个 `Evaluator`（[evaluator.cpp:174](../libs/expr/src/evaluator.cpp#L174)，第 15 步加入），由它来算。`Evaluator` 记着这一次计算用的环境和两个计数（§4.19 的两个上限）。
- [evaluator.cpp:180](../libs/expr/src/evaluator.cpp#L180) `value_of()` 和 [evaluator.cpp:199](../libs/expr/src/evaluator.cpp#L199) `calculate()`：递归地算一棵树。`value_of()` 只数层数，`calculate()` 按节点种类做 `switch`；运算符的两边、负号后面的操作数、函数的参数又交给 `value_of()`，一层一层往下。`Number` 和 `Constant` 直接返回节点里的值，`Ans` 返回 `context_.ans`（[evaluator.cpp:204](../libs/expr/src/evaluator.cpp#L204)，第 8 步加入），`Variable` 从 `context_.variables` 里取（[evaluator.cpp:236](../libs/expr/src/evaluator.cpp#L236) `value_of_variable()`，第 9 步加入，§4.15），`Argument` 和 `FunctionCall` 见 §4.19（第 15 步加入）。第二个参数 `frame` 说明这棵树是哪个函数的，一行算式自己的树是 `nullptr`。
- `evaluate()` 的第二个参数 `context` 是计算环境：角度模式、`Ans` 的值、变量和函数（第 7 步时这个参数只是 `angle_mode`，第 8 步改成 `Context`，第 9 步加入变量，第 15 步加入函数）。角度模式由 `call_builtin()` 交给 `apply_function()`（[evaluator.cpp:253](../libs/expr/src/evaluator.cpp#L253)）。这个参数没有默认值，所以每个调用的地方都必须写明用哪个环境，漏写会编译出错；写 `Context{}` 就是一个新会话的环境：弧度，`Ans` = 0，没有变量和函数（为什么由参数传进来，见 02 文档 §2）。
- [evaluator.cpp:295](../libs/expr/src/evaluator.cpp#L295) `combine()`：两边都算出来以后，按运算符算出结果。除数为 0（包括 `0/0`）报错，位置指向除数（[evaluator.cpp:308](../libs/expr/src/evaluator.cpp#L308)）。
- [evaluator.cpp:20](../libs/expr/src/evaluator.cpp#L20) `power()`：乘方先做两项检查，再交给 `std::pow`。`0` 的负数次幂报除以零（N8）；负底数配上不是整数的指数报定义域错误（N7），判断用 `std::trunc(exponent) != exponent`，只看这个 `double` 本身，所以 `1/3` 不行、`2/2` 可以。这两种情况 `std::pow` 会返回无穷大或 NaN [公认]，不先检查的话都会被当成溢出（§5 故意去掉检查时看到的）。`0^0` 由 `std::pow` 算出 1。负底数的错误信息提示改用 `cbrt(-8)` 或 `root(-8, 3)`（第 6 步加入）。
- [evaluator.cpp:313](../libs/expr/src/evaluator.cpp#L313)：乘方出错时，标出的是整个乘方（`node.span`），例如 `(-8)^(1/3)` 的全部：毛病出在底数和指数的搭配上，单看哪一边都没有错。除以零则只标出除数。
- [evaluator.cpp:246](../libs/expr/src/evaluator.cpp#L246) `call_builtin()`：内置函数的调用（第 6 步加入）先从左到右算出各个参数，再交给 [evaluator.cpp:84](../libs/expr/src/evaluator.cpp#L84) `apply_function()`，按函数的种类 `switch`。定义域错误标出出错的参数，例如 `sqrt(-1)` 标出 `-1`；`root(-16, 4)` 标出整个调用，因为和负底数的乘方一样，错在 `x` 和 `n` 的搭配。三角函数的 `case`（[evaluator.cpp:108](../libs/expr/src/evaluator.cpp#L108) 起，第 7 步加入）只管定义域错误，计算交给 `trig.cpp`（§4.13）：`tangent()` 返回 `std::nullopt`（没有值）时报 `tan` 没有定义（[evaluator.cpp:112](../libs/expr/src/evaluator.cpp#L112)）；`asin`、`acos` 的参数不在 −1 到 1 之间时报错（[evaluator.cpp:119](../libs/expr/src/evaluator.cpp#L119)）。都标出参数。
- [evaluator.cpp:51](../libs/expr/src/evaluator.cpp#L51) `nth_root()`：`x ≥ 0` 的 n 次根（`root` 和 `cbrt` 都用它，负数的奇次根先取绝对值再加负号，见 [evaluator.cpp:67](../libs/expr/src/evaluator.cpp#L67) `root()`）。`n` 是 2、3 时用 `std::sqrt`、`std::cbrt`，其他用 `std::pow(x, 1/n)`。`1/n` 本身就有舍入误差，所以 `pow(1e6, 1.0/6)` 得 9.9999999999999982，不是 10 [已验证，本机]。因此再取最近的整数 `k`，用 [evaluator.cpp:38](../libs/expr/src/evaluator.cpp#L38) `is_exact_power()` 检查 `k` 的 `n` 次方是否恰好等于 `x`，是就返回 `k`：`root(1e6, 6)` 得到的就是 10。这个检查只做乘法：乘积一超过 `x` 就停，`k ≥ 2` 时乘积每次至少翻一倍，所以不超过 1100 次，`n` 再大也一样（`root(8, 1e300)` 也很快）。
- [evaluator.cpp:143](../libs/expr/src/evaluator.cpp#L143) `checked()`：每个运算符和函数的最后一道检查。操作数都是有限数，没有结果的几种情况（`0/0`、`0^-1`、`(-8)^0.5`、`sqrt(-1)`、`ln(0)`）也已经排除，所以结果不是有限数只能是溢出，例如 `10^400`、`exp(1000)`。结果太小时得到 0 或次正规数，不报错（N5），例如 `10^-400` 得 0。最后 `-0` 一律换成 `0`（[evaluator.cpp:147](../libs/expr/src/evaluator.cpp#L147)，规则 N6）。
- [evaluator.cpp:343](../libs/expr/src/evaluator.cpp#L343) `evaluate_line()`：检查长度 → 解析 → 求值，整条流程的入口。它返回 `LineValue`：这一行的值，要存进的变量（没有 `->` 时是空的），以及要不要显示成分数（第 11 步加入，§4.17）；它自己不存，由 `Session` 存（§4.15）。第 9 步以前它叫 `evaluate_text()`，只返回值。计算环境由调用它的 `Session` 传进来（§4.9）。一行以运算符开头时补上 `Ans` 不在这里做（§4.14），所以 `evaluate_line("*2", ...)` 仍然报缺少数字。

### 4.6 数字的两种文本形式

- [display.cpp:176](../libs/expr/src/display.cpp#L176) `format_for_display()`：给人看的，按显示模式写，最多 10 位有效数字（§4.16）。第 10 步以前它在 `number.cpp`，只有一种写法：`{:.10g}` 再把指数整理成 `1e20`、`1e-5` 的写法。
- [number.cpp:12](../libs/expr/src/number.cpp#L12) `format_exact()` 和 [number.cpp:22](../libs/expr/src/number.cpp#L22) `parse_exact()`：给程序存档用的。`std::to_chars` 写出能精确还原的最短文本，读回来得到完全相同的 `double`。测试覆盖了 `0.1+0.2`、`1/3`、最大值、最小值和次正规数。存档（§3.4）用的就是它们。

### 4.7 REPL

- [repl.cpp:106](../apps/cli/repl.cpp#L106) `StreamLines`：REPL 从 `LineSource` 取一行（[repl.cpp:599](../apps/cli/repl.cpp#L599)），不管这一行从哪里来。`StreamLines` 用 `read_line()` 从文件或管道读；另一个实现 `TerminalLines` 带行编辑（§4.12）。
- [repl.cpp:514](../apps/cli/repl.cpp#L514) `read_line()`：一个字符一个字符地读，最多保存 1000 字节，超出的部分只计数。这样即使有人粘贴一行几百万字符的文本，内存占用也有上限。行尾的 `\r` 会被去掉。
- [repl.cpp:604](../apps/cli/repl.cpp#L604)：带 `--echo` 运行时（`Options::echo_input`），读到一行就先在 `> ` 后面印出来，这样输入来自文件或管道时，输出读起来就和在终端里输入一样；transcript 测试靠它把输入印在读到它的位置（§5）。超长的行只印出保存下来的前 1000 字节。在终端里，终端自己会显示输入，所以 `--echo` 不起作用。
- [repl.cpp:606](../apps/cli/repl.cpp#L606)：先检查长度。超长的行没有被完整保存，所以只报告长度，不回显内容。
- [repl.cpp:617](../apps/cli/repl.cpp#L617)：定义函数的行（`Y1=…`）交给 `define_or_delete()`（第 15 步加入，§4.19），它不是计算。
- [repl.cpp:623](../apps/cli/repl.cpp#L623)：算式交给 `session.calculate()`，求值、记入历史、保存都在里面完成。REPL 只负责打印：出错时（[repl.cpp:624](../apps/cli/repl.cpp#L624)）由 [repl.cpp:559](../apps/cli/repl.cpp#L559) `print_error()` 打印错误和标记（第 16 步起写在 `repl.hpp` 里，`:table` 也用它），错误出在用到的函数里时标记画在函数的定义上（§4.19），平时画在 `calculation.input` 上，也就是补上 `Ans` 和 `)` 以后的那一行（第 8 步和第 13 步起，§4.14、§4.18），然后循环继续读下一行，这就是“出错后继续接受输入”；保存失败时（[repl.cpp:630](../apps/cli/repl.cpp#L630)）在结果后面加一行警告。结果由 [repl.cpp:296](../apps/cli/repl.cpp#L296) `result_text()` 写出（[repl.cpp:629](../apps/cli/repl.cpp#L629)）：这一行以 `>Frac` 结尾时显示成分数（§4.17），否则按显示模式。
- [repl.cpp:534](../apps/cli/repl.cpp#L534) `error_marker()`：在错误位置下方画 `^`。第 13 步起按列对齐，不再按字节：用 `decode_utf8()` 一个一个地读字符（[repl.cpp:544](../apps/cli/repl.cpp#L544)），错误前面的每个字符换成和它一样宽的空格（`char_width()`，§3.8），制表符原样复制，这样在终端里能对齐；错误范围里的字符有几列就画几个 `^`，至少一个。所以 `π+☃` 的 `^` 在第 3 列，`（` 下面是 `^^`。
- [repl.cpp:193](../apps/cli/repl.cpp#L193) `print_session_status()`：启动时说明存档的情况：存档的位置不是普通文件时，只说明这一点（[repl.cpp:196](../apps/cli/repl.cpp#L196)，§3.6）；否则先说明能不能写入（不能写入时说明原因，§3.5），再说新建、恢复了几条计算，或者损坏的原因和两种恢复办法。第 9 步起还有变量，第 15 步起还有函数：数目由 [repl.cpp:146](../apps/cli/repl.cpp#L146) `contents_text()` 说，例如 `3 calculations, 2 variables and 1 function`，是 0 的不说；后面的括号里由 [repl.cpp:156](../apps/cli/repl.cpp#L156) `commands_that_list()` 说明用哪些命令列出它们。路径都经过 `display_path()`，主目录写成 `~`（§4.11）。最后，角度模式是 DEG 时说一句 `Angle mode: DEG (degrees).`（[repl.cpp:243](../apps/cli/repl.cpp#L243)）；RAD 是默认的，不说。显示模式不是 NORMAL FLOAT 时，再说一句 `Display mode: SCI FIX 2 (12345.678 is shown as 1.23e4).`（[repl.cpp:246](../apps/cli/repl.cpp#L246)，第 10 步加入）。
- [repl.cpp:339](../apps/cli/repl.cpp#L339) `recover_or_reset()`：`:recover` 和 `:reset`。存档的位置不是普通文件时（[repl.cpp:341](../apps/cli/repl.cpp#L341)）、没有写权限时（[repl.cpp:348](../apps/cli/repl.cpp#L348)）和存档没有损坏时只报错，什么也不做。
- [repl.cpp:303](../apps/cli/repl.cpp#L303) `print_variables()`：`:vars`（第 9 步加入）。变量表是 `std::map`，按字母的编码排好序：`A`–`Z` 是 65–90，`a`–`z` 是 97–122，所以先大写后小写，不用另外排。值和计算结果一样用 `format_for_display()` 按当前的显示模式显示（第 10 步起），存的仍是完整的值。[repl.cpp:325](../apps/cli/repl.cpp#L325) `print_history()`（`:history`）也一样；第 11 步起，以 `>Frac` 结尾的行再显示成分数（[repl.cpp:332](../apps/cli/repl.cpp#L332)，§4.17）。`:vars` 总是显示小数：变量里存的是数，不记得是怎样显示的。[repl.cpp:315](../apps/cli/repl.cpp#L315) `print_functions()`（`:funcs`，第 15 步加入）列出函数的定义。
- [repl.cpp:253](../apps/cli/repl.cpp#L253) `print_unsaved()`：退出时（[repl.cpp:637](../apps/cli/repl.cpp#L637)）如果本次运行有计算没有写进文件，说明有几条，以及原因：存档的位置不是普通文件、另一个程序在用、没有写权限、存档损坏，或者保存失败。第 7 步起，角度模式和存档里的不同时也算没有保存（[repl.cpp:263](../apps/cli/repl.cpp#L263)），例如 `Not saved: the angle mode (DEG) from this run, because ...`。第 10 步起显示模式也一样（[repl.cpp:267](../apps/cli/repl.cpp#L267)）。第 17 步起图的窗口也一样，写成 `the window`。第 15 步起，和存档里不同的函数也一个一个说明（[repl.cpp:258](../apps/cli/repl.cpp#L258)）：新定义的和改了的是 `the function Y3`，删除的是 `the deletion of Y1`。几样都没存下时由 [repl.cpp:123](../apps/cli/repl.cpp#L123) `join_with_and()` 连起来，例如 `Not saved: 1 calculation, the angle mode (DEG) and the display mode (NORMAL FIX 3) from this run, because ...`。
- [repl.cpp:483](../apps/cli/repl.cpp#L483)：命令名在第一个空格或制表符处切开，后面的部分去掉首尾的空白就是参数（第 7 步加入）。只有 `:mode`、`:table`（§4.20，第 16 步加入）、`:graph` 和 `:window`（§4.21，第 17 步加入）用参数；`:modex` 仍然是不认识的命令。
- [repl.cpp:412](../apps/cli/repl.cpp#L412) `mode_command()`：`:mode` 不带参数时由 [repl.cpp:374](../apps/cli/repl.cpp#L374) `print_modes()` 显示两种模式，并说明怎样切换；`rad`、`deg` 交给 `Session::set_angle_mode()`（§4.9）；显示模式的参数先由 [repl.cpp:387](../apps/cli/repl.cpp#L387) `changed_display_mode()` 算出新的 `DisplayMode`（`normal`、`sci`、`eng` 只改记数法，`float`、`fix 0` 到 `fix 9` 只改小数位数，第 10 步加入），再交给 `Session::set_display_mode()`，然后显示 `Display mode: ...` 这一行：[repl.cpp:176](../apps/cli/repl.cpp#L176) `display_mode_name()` 写出 `SCI FIX 2` 这样的名字，[repl.cpp:186](../apps/cli/repl.cpp#L186) `display_mode_line()` 再加上 12345.678 在这个模式下的样子。两种模式都立刻保存，保存失败时在后面加一行警告（[repl.cpp:434](../apps/cli/repl.cpp#L434)）。以 `fix` 开头、却不是 `fix`、空白和一个数字的参数，报出 `:mode fix` 的写法（[repl.cpp:428](../apps/cli/repl.cpp#L428)）；别的参数报错，提示输入 `:mode` 看全部模式（[repl.cpp:431](../apps/cli/repl.cpp#L431)）；出错时什么也不改。

### 4.8 存档格式：[session_file.cpp](../libs/session/src/session_file.cpp) 和 [crc32.cpp](../libs/session/src/crc32.cpp)

这里只有纯函数：文字进，文字或检查结果出，不读写文件，所以测试它不需要真的文件。

- [crc32.cpp:9](../libs/session/src/crc32.cpp#L9) `crc32()`：逐位计算 CRC-32。可以把它想成“除法求余数”：把这一行的字节看成一个很长的二进制数，除以一个固定的 33 位数（多项式），余数就是校验和。[crc32.cpp:20](../libs/session/src/crc32.cpp#L20) 每次移出最低的一位，这一位是 1 就减去（异或）多项式。[crc32.cpp:12](../libs/session/src/crc32.cpp#L12) 的 `0xEDB88320` 是标准多项式 `0x04C11DB7` 倒过来写，因为这种 CRC 从每个字节的最低位算起。开始时余数是全 1（[crc32.cpp:13](../libs/session/src/crc32.cpp#L13)），最后再取反（[crc32.cpp:23](../libs/session/src/crc32.cpp#L23)），这是这种 CRC 的规定；从全 1 开始，开头多出几个 0 字节也会改变结果 [公认]。[crc32.cpp:16](../libs/session/src/crc32.cpp#L16) 先把 `char` 转成 `unsigned char`：在 `char` 有符号的平台上，0xFF 这样的字节是 −1，直接转成 32 位整数会变成 0xFFFFFFFF。测试用公认的校验值检查它：`crc32("123456789")` 是 `cbf43926`；本机 Python 的 `zlib.crc32` 对同样的输入、3 KB 和 1 MiB 的输入都给出同样的值 [已验证]。
- [session_file.cpp:52](../libs/session/src/session_file.cpp#L52) `checksum()`：把 CRC-32 写成 8 位小写十六进制数，不够 8 位在前面补 0（例如 `0010870c`）。
- [session_file.cpp:263](../libs/session/src/session_file.cpp#L263) `to_text()`：历史、两种模式、窗口、变量和函数 → 存档的文字。每一行先拼出“类型、结果、算式”，再在后面加上它的校验和（[session_file.cpp:270](../libs/session/src/session_file.cpp#L270)）。角度模式是 DEG 时，先在第一行后面写一行 `mode`（[session_file.cpp:274](../libs/session/src/session_file.cpp#L274)，第 7 步加入）；记数法不是 NORMAL、小数位数不是 FLOAT 时，再各写一行 `mode`（[session_file.cpp:277](../libs/session/src/session_file.cpp#L277)、[session_file.cpp:281](../libs/session/src/session_file.cpp#L281)，第 10 步加入）；窗口不是默认的时写一行 `window`（[session_file.cpp:284](../libs/session/src/session_file.cpp#L284)，第 17 步加入）；然后每个变量一行 `var`（[session_file.cpp:289](../libs/session/src/session_file.cpp#L289)，第 9 步加入），每个函数一行 `func`（[session_file.cpp:292](../libs/session/src/session_file.cpp#L292)，第 15 步加入）。它总是写版本 2。最后一个参数（函数）没有默认值：漏写的话，存档里会悄悄少掉全部函数，现在漏写会编译出错。
- [session_file.cpp:303](../libs/session/src/session_file.cpp#L303) `parse_text()`：存档的文字 → 记录和“第一个问题”。它**发现问题后继续检查**：只记下第一个问题（报告给用户），但把每条单独通过检查的记录都留下来，`:recover` 用的就是这些记录。
  - [session_file.cpp:330](../libs/session/src/session_file.cpp#L330)：第一行是 `calc-session 1` 就按版本 1 读；不是 `calc-session 2` 也不是 `calc-session 1`，记下问题，后面的行按版本 2 检查。
  - [session_file.cpp:336](../libs/session/src/session_file.cpp#L336)：最后一行以 `end` 开头，才把它当作行数的那一行；第一行和最后一行之间的都要单独检查（[session_file.cpp:347](../libs/session/src/session_file.cpp#L347) 按版本选检查的函数）。
  - [session_file.cpp:378](../libs/session/src/session_file.cpp#L378)：同一项设置的第二个通过检查的 `mode` 行也是问题，即使两行写的值相同（第 7 步加入；第 10 步起三项设置分开记，`has_setting` 记下哪一项已经出现过）。第一个的值由 [session_file.cpp:106](../libs/session/src/session_file.cpp#L106) `use_mode_line()`（[session_file.cpp:382](../libs/session/src/session_file.cpp#L382)）放进 `Parsed::angle_mode` 或 `Parsed::display_mode`，文件有别的问题也照样放进去，`Session::open()` 会用它们（§4.9）。`var` 行也只能有一行（[session_file.cpp:359](../libs/session/src/session_file.cpp#L359)，第 9 步加入）：同一个字母的第二行是问题，`Parsed::variables` 里留第一行的值，`:recover` 用的就是它。第二个 `window` 行也一样（[session_file.cpp:353](../libs/session/src/session_file.cpp#L353)，第 17 步加入）。同一个函数的第二个 `func` 行也一样（[session_file.cpp:368](../libs/session/src/session_file.cpp#L368)，第 15 步加入）。
- [session_file.cpp:191](../libs/session/src/session_file.cpp#L191) `parse_line()`：检查版本 2 的一行。先用 `rfind` 找最后一个制表符（[session_file.cpp:193](../libs/session/src/session_file.cpp#L193)），切出校验和，和按前面的内容重新算出的比较（[session_file.cpp:196](../libs/session/src/session_file.cpp#L196)）。校验和对了，这一行就和程序写出时一模一样，再看类型和内容：`entry` 行（[session_file.cpp:203](../libs/session/src/session_file.cpp#L203)）交给 [session_file.cpp:57](../libs/session/src/session_file.cpp#L57) `parse_entry_fields()`，`mode` 行（[session_file.cpp:208](../libs/session/src/session_file.cpp#L208)，第 7 步加入）交给 [session_file.cpp:72](../libs/session/src/session_file.cpp#L72) `parse_mode_fields()`（设置是 `angle`、`notation` 或 `decimals`，后两种是第 10 步加入的；值不认识就报错，例如 `unknown number of decimals '10'`），`window` 行（[session_file.cpp:213](../libs/session/src/session_file.cpp#L213)，第 17 步加入）交给 [session_file.cpp:134](../libs/session/src/session_file.cpp#L134) `parse_window_fields()`：正好四个数，再用 `window_problem()` 检查（§4.21），`var` 行（[session_file.cpp:218](../libs/session/src/session_file.cpp#L218)，第 9 步加入）交给 [session_file.cpp:155](../libs/session/src/session_file.cpp#L155) `parse_variable_fields()`：名字必须是 `is_variable_name()` 认可的一个字母（§4.15），值用 `parse_exact()` 读；`func` 行（[session_file.cpp:224](../libs/session/src/session_file.cpp#L224)，第 15 步加入）交给 [session_file.cpp:171](../libs/session/src/session_file.cpp#L171) `parse_function_fields()`：名字必须是一个数字，文字用 `make_function()` 解析（§4.19），解析不了就报出原因，例如 `the function is not valid: Missing a number before '^'`；别的类型报错（[session_file.cpp:233](../libs/session/src/session_file.cpp#L233)）。返回的 `Line`（[session_file.cpp:43](../libs/session/src/session_file.cpp#L43)）里有一条记录、一个窗口、一项设置（[session_file.cpp:34](../libs/session/src/session_file.cpp#L34) `ModeLine`）、一个变量或者一个函数，五个 `std::optional` 里恰好一个有值。先查校验和，所以类型或内容坏了，报出的是“校验和不对”。
- [session_file.cpp:244](../libs/session/src/session_file.cpp#L244) `parse_version1_line()`：检查版本 1 的一行。它用 `evaluate_line()` 重新计算（[session_file.cpp:247](../libs/session/src/session_file.cpp#L247)），算出的这一行有 `->` 就报错（[session_file.cpp:252](../libs/session/src/session_file.cpp#L252)）：写版本 1 的 calc 还没有存储。[session_file.cpp:255](../libs/session/src/session_file.cpp#L255) 是重新计算后的**精确比较**：版本 1 保存的是精确值，差一位也说明这一行被改过。

### 4.9 Session：保存、恢复和损坏处理：[session.cpp](../libs/session/src/session.cpp)

- [session.cpp:101](../libs/session/src/session.cpp#L101) `Session::open()`：先看存档的位置是不是普通文件（[session.cpp:107](../libs/session/src/session.cpp#L107)），不是就记下它是什么，直接返回，不加锁也不读（§3.6）。然后对 `<存档>.lock` 加锁（[session.cpp:116](../libs/session/src/session.cpp#L116)），拿到就放进 `lock_`，拿不到就记下原因，这个会话从此只读。然后才看文件：文件不存在就是新的空会话（[session.cpp:123](../libs/session/src/session.cpp#L123)）；否则读入并检查，有任何问题就把 `damaged_` 设为真（[session.cpp:143](../libs/session/src/session.cpp#L143)），从此不再写这个文件。在这之前，先记下存档里的角度模式（[session.cpp:136](../libs/session/src/session.cpp#L136)，第 7 步加入）和显示模式（[session.cpp:138](../libs/session/src/session.cpp#L138)，第 10 步加入），所以损坏的存档里通过检查的 `mode` 行照样起作用（§3.4）；窗口也在这里取（[session.cpp:140](../libs/session/src/session.cpp#L140)，第 17 步加入）。变量不一样（第 9 步加入）：存档损坏时它们放进 `recoverable_variables_`（[session.cpp:146](../libs/session/src/session.cpp#L146)），等 `:recover`；没有损坏才放进 `variables_`（[session.cpp:151](../libs/session/src/session.cpp#L151)）。函数和变量一样（[session.cpp:147](../libs/session/src/session.cpp#L147)、[session.cpp:152](../libs/session/src/session.cpp#L152)，第 15 步加入）。
- [session.cpp:39](../libs/session/src/session.cpp#L39) `not_a_regular_file()`：用 `fs::status` 查路径的类型（跟随符号链接）。文件夹、命名管道、套接字、设备等返回给用户看的名字，例如 `"a folder"`；普通文件、不存在的路径和查不出类型的路径返回 `std::nullopt`，交给后面的步骤处理。
- 三个状态：`not_a_file()`（存档的位置不是普通文件，[session.hpp:136](../libs/session/include/calc/session/session.hpp#L136)）、`read_only()`（想加锁但没拿到，[session.hpp:140](../libs/session/include/calc/session/session.hpp#L140)）和 `damaged()`。`saving()` 只在持有锁、并且存档没有损坏时为真（[session.hpp:129](../libs/session/include/calc/session/session.hpp#L129)），也就是三个状态都不成立时。`read_only()` 看的是“有没有加锁失败的原因”，而不是“有没有锁”：位置不是普通文件时根本不加锁，既没有锁，也没有失败的原因，这时它不算只读。这样只要 `read_only()` 为真，`lock_problem()` 就一定有值，REPL 可以放心地读它。
- [session.cpp:163](../libs/session/src/session.cpp#L163) `calculate()`：先按 S7 补上 `Ans`，再按 S4 补上缺少的 `)`（[session.cpp:165](../libs/session/src/session.cpp#L165)，第 8 步和第 13 步加入，§4.14、§4.18）；求值失败就直接返回，什么也不记；成功时，这一行有 `->` 就先把值存进变量（[session.cpp:172](../libs/session/src/session.cpp#L172)，第 9 步加入，§4.15），再把补过的这一行记入历史（[session.cpp:173](../libs/session/src/session.cpp#L173)），删去超出 100 条的最旧记录，把“未保存”的条数加一，然后**只在 `saving()` 为真时**保存（[session.cpp:177](../libs/session/src/session.cpp#L177)）；返回的 `Calculation` 还带着 `LineValue` 里的“显示成分数”（[session.cpp:176](../libs/session/src/session.cpp#L176)，第 11 步加入，§4.17）；`save()` 成功时把条数归零。求值用的计算环境由 [session.cpp:158](../libs/session/src/session.cpp#L158) `context()` 给出：当前的角度模式、`ans()`、变量和函数。第 16 步以前这几行写在 `calculate()` 里，分出来以后 `:table` 也用它，所以表格和普通的一行总是用同样的值。REPL 退出时用这个条数说明有几条没有保存。
- [session.cpp:248](../libs/session/src/session.cpp#L248) `save()`：没有锁就直接返回错误（[session.cpp:250](../libs/session/src/session.cpp#L250)），这是 §3.5 说的第二道防线；有锁才调用 [whole_file.cpp:12](../libs/session/src/whole_file.cpp#L12) `write_whole_file()`：先写 `.tmp`，再改名（[whole_file.cpp:25](../libs/session/src/whole_file.cpp#L25)）。第 17 步以前它就写在 `session.cpp` 里，画图也要这样写文件，所以分了出来。写成功后把未保存的条数归零，并记下存档里现在的两种模式、窗口和函数（[session.cpp:253](../libs/session/src/session.cpp#L253)）。第 7 步以前，归零分别写在 `calculate()` 和 `move_damaged_file_and_save()` 里，现在集中在这里，所以 `save()` 不再是 `const`。
- [session.cpp:185](../libs/session/src/session.cpp#L185) `set_angle_mode()`（第 7 步加入）：改模式；`saving()` 为真、而且新模式和存档里的不同时，立刻保存，返回保存失败的原因。不能保存时（只读、损坏等）只改内存里的模式，退出时 `print_unsaved()` 会说（§4.7）。`angle_mode_unsaved()`（[session.hpp:83](../libs/session/include/calc/session/session.hpp#L83)）比较当前的模式和存档里的模式。第 10 步加入的 [session.cpp:190](../libs/session/src/session.cpp#L190) `set_display_mode()` 也一样；两个都调用 [session.cpp:225](../libs/session/src/session.cpp#L225) `save_changes()`，它在 `saving()` 为真、而且任一种模式、窗口或者任一个函数和存档里的不同时保存（第 15 步以前叫 `save_modes()`，只看模式）。第 17 步加入的 [session.cpp:195](../libs/session/src/session.cpp#L195) `set_window()` 也是这样。`display_mode_unsaved()`（[session.hpp:93](../libs/session/include/calc/session/session.hpp#L93)）比较当前的显示模式和存档里的。
- [session.cpp:200](../libs/session/src/session.cpp#L200) `set_function()` 和 [session.cpp:205](../libs/session/src/session.cpp#L205) `delete_function()`（第 15 步加入）：改函数表，再调用 `save_changes()`，所以定义和删除都立刻保存。[session.cpp:210](../libs/session/src/session.cpp#L210) `unsaved_functions()` 逐个比较十个函数的文字和存档里的（`saved_functions_`），返回不同的那些，退出时 `print_unsaved()` 用它（§4.7）。改了又改回来的函数，文字和存档里的相同，就不算没有保存。
- [session.cpp:263](../libs/session/src/session.cpp#L263) `move_damaged_file_and_save()`：`:recover` 和 `:reset` 共用的部分。存档的位置不是普通文件、没有锁、或者存档没有损坏，就直接返回错误（[session.cpp:265](../libs/session/src/session.cpp#L265)–[270](../libs/session/src/session.cpp#L270)）。改名之前再查一次路径的类型（[session.cpp:272](../libs/session/src/session.cpp#L272)），启动后被换成文件夹的不改名，这是 §3.6 说的第二道防线。然后先找一个没被占用的备份名（[session.cpp:83](../libs/session/src/session.cpp#L83)），改名（[session.cpp:280](../libs/session/src/session.cpp#L280)）成功之后才恢复保存；改名失败就返回错误，状态不变。要写进去的历史、变量和函数由 [session.cpp:233](../libs/session/src/session.cpp#L233) `recover()` 和 [session.cpp:244](../libs/session/src/session.cpp#L244) `reset()` 准备：`recover()` 把存档里留下的变量和本次运行的合并，同一个字母以本次运行的为准（第 9 步加入），函数也一样（[session.cpp:238](../libs/session/src/session.cpp#L238)，第 15 步加入）。
- 文件操作的错误没有“输入中的位置”，所以不用 `expr::Error`，而是 `std::expected<..., std::string>`：错误就是一句给用户看的英文说明。

### 4.10 存档锁：[file_lock.cpp](../libs/session/src/file_lock.cpp)

- [file_lock.cpp:18](../libs/session/src/file_lock.cpp#L18) `FileLock::acquire()`：用 `open()` 打开锁文件，没有就新建（[file_lock.cpp:20](../libs/session/src/file_lock.cpp#L20)）；再用 `flock(LOCK_EX | LOCK_NB)` 加锁（[file_lock.cpp:28](../libs/session/src/file_lock.cpp#L28)）：`LOCK_EX` 表示同时只能有一个持有者，`LOCK_NB` 表示拿不到就立即失败，不等待。失败的原因分两种（[file_lock.cpp:31](../libs/session/src/file_lock.cpp#L31)）：`EWOULDBLOCK` 说明别的程序拿着锁（`InUse`），其他都是 `Error`（例如文件夹不存在）。REPL 按这两种情况给出不同的提示。
- 持有锁，就是持有这个打开的文件。`FileLock` 只能移动、不能复制（[file_lock.hpp:14](../libs/session/include/calc/session/file_lock.hpp#L14)），所以同一把锁不会被关闭两次；析构时关闭文件，锁随之释放（[file_lock.cpp:53](../libs/session/src/file_lock.cpp#L53)）。`Session` 把它放在 `lock_` 里，整个会话期间都持有（[session.hpp:173](../libs/session/include/calc/session/session.hpp#L173)）。
- `O_CLOEXEC`：calc 以后如果启动别的程序，那个程序不会继承这把锁。
- 同一个程序里对同一个锁文件 `open()` 两次，得到的是两个独立的“打开的文件”，`flock` 同样会让第二次失败 [公认；本机单元测试已验证]。所以单元测试可以在一个进程里模拟两个程序；同时运行两个真实程序的测试是 `two_programs`（§5）。

### 4.11 默认存档的位置：[session_path.cpp](../apps/cli/session_path.cpp) 和 [main.cpp](../apps/cli/main.cpp)

- [session_path.cpp:5](../apps/cli/session_path.cpp#L5) `default_session_path()`：只用传进来的两个字符串算出路径，自己不读环境变量，所以单元测试可以直接试各种 `HOME` 和 `XDG_DATA_HOME`。先看 `XDG_DATA_HOME` 是不是绝对路径（[session_path.cpp:8](../apps/cli/session_path.cpp#L8)），再看 `HOME`（[session_path.cpp:11](../apps/cli/session_path.cpp#L11)）；都不是就返回错误信息（`std::expected`，错误即值，02 文档 D3）。
- [session_path.cpp:17](../apps/cli/session_path.cpp#L17) `display_path()`：先去掉 `HOME` 末尾的 `/`（[session_path.cpp:20](../apps/cli/session_path.cpp#L20)）；`HOME` 是空的、相对路径或 `/` 时什么也不换（[session_path.cpp:21](../apps/cli/session_path.cpp#L21)）；路径以 `HOME` 开头、而且紧接着是 `/` 时，才把这一段换成 `~`（[session_path.cpp:24](../apps/cli/session_path.cpp#L24)）。少了“紧接着是 `/`”这个条件，`HOME` 是 `/Users/me` 时，`/Users/meg/x` 会被写成 `~g/x`。
- [main.cpp:53](../apps/cli/main.cpp#L53) `environment()`：读一个环境变量，没有设置时返回空字符串。
- [main.cpp:103](../apps/cli/main.cpp#L103)：没有 `--session` 时才用默认存档；算不出来就说明原因，以状态 2 退出（[main.cpp:105](../apps/cli/main.cpp#L105)）。
- [main.cpp:114](../apps/cli/main.cpp#L114)：`create_directories` 创建存档所在的文件夹（已经存在时什么也不做），错误放进 `std::error_code`，不抛异常；失败时打印一行原因（[main.cpp:115](../apps/cli/main.cpp#L115)），然后照常打开存档，由 `Session::open()` 说明不能保存（§3.7）。
- [main.cpp:130](../apps/cli/main.cpp#L130)：把 `HOME` 交给 REPL（`Options::home`），REPL 的每条提示都用 `display_path()` 写路径。
- [main.cpp:102](../apps/cli/main.cpp#L102)：图和显示它的网页也放在默认存档的文件夹里（第 17 步加入，§4.21），用了 `--session` 时也是。[main.cpp:133](../apps/cli/main.cpp#L133)：只有输入和输出都是终端时才让 REPL 打开浏览器，所以用文件或管道运行的 calc（包括所有的 transcript 测试）不会弹出网页。

### 4.12 行编辑：[line_editor.cpp](../apps/cli/line_editor.cpp) 和 [terminal.cpp](../apps/cli/terminal.cpp)

先看 [line_editor.hpp](../apps/cli/line_editor.hpp) 开头的图和各个类的注释，再按按键经过的顺序读。

- [main.cpp:61](../apps/cli/main.cpp#L61) `use_line_editing()`：标准输入和标准输出都是终端、`TERM` 不是 `dumb` 时才用行编辑。不用时和以前一样从 `std::cin` 读（[main.cpp:135](../apps/cli/main.cpp#L135)）；用时把恢复的算式交给 `TerminalLines`（[main.cpp:138](../apps/cli/main.cpp#L138)），所以第一次按 ↑ 出现的是最近的一条。
- [terminal.cpp:131](../apps/cli/terminal.cpp#L131) `TerminalLines::next_line()`：读一行的全过程。先把 calc 已经打印的内容送出去（[terminal.cpp:132](../apps/cli/terminal.cpp#L132)），再创建 `RawMode` 对象，切换到原始模式（[terminal.cpp:133](../apps/cli/terminal.cpp#L133)）；然后循环：把读到的字节交给 `LineReader`，把它要送给终端的字节写出去，直到这一行结束。函数无论从哪里返回，`raw_mode` 的析构函数都会恢复终端。
- [terminal.cpp:62](../apps/cli/terminal.cpp#L62) `RawMode`：构造函数切换（各个设置的作用见 §3.8 的表），用 `TCSADRAIN`（[terminal.cpp:80](../apps/cli/terminal.cpp#L80)）；析构函数恢复（[terminal.cpp:84](../apps/cli/terminal.cpp#L84)）。
- [terminal.cpp:36](../apps/cli/terminal.cpp#L36) `on_signal()`：信号处理函数里只能调用“异步信号安全”的函数，`tcsetattr`、`sigaction`、`raise` 都是 [公认，POSIX]；它读的全局变量 `raw_mode_on` 是 `volatile sig_atomic_t`（[terminal.cpp:25](../apps/cli/terminal.cpp#L25)），这是信号处理函数可以安全使用的类型。[terminal.cpp:39](../apps/cli/terminal.cpp#L39) 恢复这个信号原来的处理方式，[terminal.cpp:41](../apps/cli/terminal.cpp#L41) 重新发出它：处理函数返回后，信号按原来的方式结束程序。[terminal.cpp:51](../apps/cli/terminal.cpp#L51)：启动时已经被忽略的信号不接管。
- [terminal.cpp:100](../apps/cli/terminal.cpp#L100) `read_input()`：用 `select()` 等待输入；`briefly` 时最多等 100 毫秒（刚收到 ESC，看后面还有没有字节）。被信号打断（`EINTR`，例如窗口大小改变时的 SIGWINCH）就接着等（[terminal.cpp:108](../apps/cli/terminal.cpp#L108)）。
- [line_editor.cpp:130](../apps/cli/line_editor.cpp#L130) `KeyDecoder::add()`：一次一个字节的状态机。普通状态见 [line_editor.cpp:187](../apps/cli/line_editor.cpp#L187) `ground()`：控制字符变成键，ESC 进入 `Escape` 状态，UTF-8 字符的第一个字节进入 `Utf8` 状态。[line_editor.cpp:151](../apps/cli/line_editor.cpp#L151)：`ESC [` 之后收集参数，等到最后一个字节（0x40–0x7E），由 [line_editor.cpp:67](../apps/cli/line_editor.cpp#L67) `sequence_key()` 查出是哪个键；序列中间出现别的字节，序列丢掉，这个字节照常处理（[line_editor.cpp:165](../apps/cli/line_editor.cpp#L165)）。
- [utf8.cpp:15](../libs/expr/src/utf8.cpp#L15) `decode_utf8()`（第 13 步从 `line_editor.cpp` 移到 `libs/expr`：Lexer 也要用，§4.18）：把 1–4 个字节拼成一个码点：第一个字节给出最高的几位，后面每个字节再给 6 位（[utf8.cpp:25](../libs/expr/src/utf8.cpp#L25)）。[utf8.cpp:29](../libs/expr/src/utf8.cpp#L29) 拒绝过长的写法、代理项和超过 U+10FFFF 的码点。
- [line_editor.cpp:106](../apps/cli/line_editor.cpp#L106) `next_boundary()` 和 [line_editor.cpp:117](../apps/cli/line_editor.cpp#L117) `previous_boundary()`：光标只停在两个字符之间。往后走时跨过一个字符和跟在它后面的 0 列符号；往前走时先退到一个字符的第一个字节（[line_editor.cpp:121](../apps/cli/line_editor.cpp#L121)：UTF-8 的后续字节最高两位是 `10`），退到的是 0 列的符号就继续退。←、→、Backspace、Delete 都用这两个函数，所以不会把 `π` 拆开。
- [line_editor.cpp:245](../apps/cli/line_editor.cpp#L245) `LineEditor::press()`：一个键对这一行做什么。它只改 `text_` 和 `cursor_`，不管屏幕。
  - [line_editor.cpp:253](../apps/cli/line_editor.cpp#L253)：空行上打 `+ * / ^` 时，先插入 `Ans`（第 8 步加入，你选的 A1）。判断用的是 `calc_expr` 的 `needs_ans()`，`Session` 补 `Ans` 时用的 `with_ans()` 里面也是它（§4.14）。第 9 步起，行里只有一个 `-`、光标在它后面时打 `>`，也在行首插入 `Ans`，这一行变成 `Ans->`（§4.15）。第 11 步起，空行上打 `>` 也插入，这一行变成 `Ans>`，接着打 `Frac` 就是 `Ans>Frac`；这里的代码没有改，规则在 `needs_ans()` 里（§4.14）。第 13 步起，空行上打 `×`、`÷`、`→`、`►` 也插入，同样只改了 `needs_ans()`：这里拿到的 `key.text` 本来就是一个完整的 UTF-8 字符。
  - [line_editor.cpp:309](../apps/cli/line_editor.cpp#L309) `insert()`：插入后超过 1000 字节就不插入，只把打不进去的字节数记进 `refused_`，并要求响铃。回车时 `line()` 报告的长度包括它们，所以 REPL 照旧报 `Input is too long`。
  - [line_editor.cpp:324](../apps/cli/line_editor.cpp#L324) `recall()`：↑、↓。离开一行之前，先把它现在的样子存进 `drafts_`（[line_editor.cpp:325](../apps/cli/line_editor.cpp#L325)），回到这一行时取出来。所以改了一半的旧行不会丢，以前的行本身也不变。
  - [line_editor.cpp:337](../apps/cli/line_editor.cpp#L337) `remember_line()`：回车时决定这一行记不记：空行、超长的行、和上一行相同的行不记；超过 1000 行时丢掉最旧的一行。
- [line_editor.cpp:348](../apps/cli/line_editor.cpp#L348) `LineDisplay::draw()`：§3.8 的画法。[line_editor.cpp:353](../apps/cli/line_editor.cpp#L353) 只在需要时才上移；[line_editor.cpp:366](../apps/cli/line_editor.cpp#L366) 是换行的规则，和终端的一样；[line_editor.cpp:389](../apps/cli/line_editor.cpp#L389)：光标应该在下一行的开头时，用 `\r\n` 移过去。
- [line_editor.cpp:416](../apps/cli/line_editor.cpp#L416) `LineReader::feed()`：把三块连起来。一批字节里的键一个一个交给 `LineEditor`；Ctrl-C 时在这一行后面写 `^C`，开始新的一行（[line_editor.cpp:429](../apps/cli/line_editor.cpp#L429)）；Enter 时交出这一行，剩下的字节留给下一行（[line_editor.cpp:441](../apps/cli/line_editor.cpp#L441)）；这一批处理完才画一次（[line_editor.cpp:446](../apps/cli/line_editor.cpp#L446)）。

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

- [evaluator.hpp:17](../libs/expr/include/calc/expr/evaluator.hpp#L17) `Context`：计算环境，装着角度模式、`Ans` 的值、变量和函数。`evaluate()` 每次都要传入它，表达式库里没有全局变量，同一棵树配同一个 `Context`，结果总是一样。第 9 步把变量、第 15 步把函数也放了进来，都不用再改每个调用的地方。
- [builtins.cpp:16](../libs/expr/src/builtins.cpp#L16)：`Ans` 写进了内置名字表。所以按 R6，连在一起的 `A`、`n`、`s` 切成一个名字 `Ans`；按 R7，`ans`、`ANS` 自动提示 `Ans`。切名字和提示的代码都没有改。
- [parser.cpp:293](../libs/expr/src/parser.cpp#L293)：`Ans` 不做成 `Constant` 节点。常数的值在解析时就放进节点里，`Ans` 的值要到求值时才知道，所以它是单独的一种节点 `Ans`（[ast.cpp:27](../libs/expr/src/ast.cpp#L27) `make_ans()`），求值时返回 `context_.ans`（[evaluator.cpp:204](../libs/expr/src/evaluator.cpp#L204)）。它是一个完整的数：`Ans` 是 −2 时，`Ans^2` 得 4，和 `(-2)^2` 一样。
- [session.hpp:74](../libs/session/include/calc/session/session.hpp#L74) `ans()`：历史记录最新一条的结果，历史是空的就是 0。`Ans` 不单独保存：重启后历史恢复了，`Ans` 也就回来了。存档里存的是完整的结果（§4.6 的 `format_exact()`），所以 `2/3` 之后即使重启，`Ans*3` 仍然正好是 2，而不是按屏幕上的 0.6666666667 算出的 2.0000000001。
- [ans.cpp:7](../libs/expr/src/ans.cpp#L7) `needs_ans()`：跳过开头的空格和制表符，看第一个字符是不是 [ans.hpp:15](../libs/expr/include/calc/expr/ans.hpp#L15) `kOperatorsAfterAns` 里的 `+ * / ^` 之一。里面没有 `-`：`-2` 是负二（S2）。第 9 步起，以 `->` 开头的行也算（S7、S8）：`->A` 就是 `Ans->A`。第 11 步起，以 `>` 开头的行也算（[ans.cpp:14](../libs/expr/src/ans.cpp#L14)）：`>Frac` 就是 `Ans>Frac`。第 13 步起，开头是 `kSymbols` 里的符号时，换成它的 ASCII 写法再判断（[ans.cpp:12](../libs/expr/src/ans.cpp#L12)）：`×2` 是 `Ans×2`，`→A` 是 `Ans→A`；`−2` 和 `-2` 一样是负二。[ans.cpp:17](../libs/expr/src/ans.cpp#L17) `with_ans()`：需要时在前面加上 `"Ans"`。
- 这条规则用在两个地方，判断都用 `needs_ans()`（`with_ans()` 里面也是调用它），所以两处的规则一定一样：
  1. [session.cpp:165](../libs/session/src/session.cpp#L165) `Session::calculate()`：计算以前先补上 `Ans`，所以从文件、管道读入的行也一样。补过的这一行放在 `Calculation::input`（[session.hpp:29](../libs/session/include/calc/session/session.hpp#L29)）里，记进历史；REPL 出错时也在它上面画错误标记（[repl.cpp:483](../apps/cli/repl.cpp#L483)），所以只打 `*` 时，标记指向 `Ans*` 的末尾。
  2. [line_editor.cpp:253](../apps/cli/line_editor.cpp#L253)：在终端里，空行上打这四个运算符时（第 9 步起还有 `->`，§4.15；第 11 步起还有 `>`），先插入 `Ans`，马上就能看到要算的是什么（你选的 A1）。回车时这一行已经以 `Ans` 开头，`with_ans()` 不会再加。
- `evaluate_line()` 本身不补 `Ans`：`*2` 在表达式库里仍然是不完整的表达式（S5）。存档版本 1 靠重新计算检查（[session_file.cpp:247](../libs/session/src/session_file.cpp#L247)），它用的是 `Context{}`，也不补 `Ans`：以前的 calc 从来没有保存过以运算符开头的行。

### 4.15 变量和存储：[variables.cpp](../libs/expr/src/variables.cpp)

第 9 步（2026-12-11）加入，规则见 01 文档 R11、S8。和 `Ans` 一样，变量的值不存在表达式库里：`calc_expr` 只在求值时从 `Context` 里读变量，并说出“要存进哪个变量”；真正存进去的是 `Session`。

- [variables.hpp:11](../libs/expr/include/calc/expr/variables.hpp#L11) `Variables`：`std::map<char, double>`，“字母 → 值”的表，按字母排好序。[variables.cpp:19](../libs/expr/src/variables.cpp#L19) `is_variable_name()`：一个字母、又不是内置名字，才能当变量。内置名字里只有 `e` 是一个字母，所以一共 51 个；以后如果加入一个字母的内置名字，它也自动不能当变量了。存档读 `var` 行时用的是同一个函数（§4.8）。
- 解析：Lexer 把 `->` 切成 `Store` 记号（§4.2）。[parser.cpp:96](../libs/expr/src/parser.cpp#L96) `parse_statement()` 解析一整行：先照常读一个表达式；下一个记号是 `Store` 时（[parser.cpp:103](../libs/expr/src/parser.cpp#L103)），交给 [parser.cpp:395](../libs/expr/src/parser.cpp#L395) `parse_store_target()`。它依次检查：`->` 后面有没有东西，是不是名字，是不是内置名字（`3->pi` 报 `pi` 是常数，原因由 [parser.cpp:61](../libs/expr/src/parser.cpp#L61) `cannot_store_into()` 按名字的种类说），后面还有没有别的东西（`5->AB`：按 R6，`AB` 是 `A`、`B` 两个名字，所以 `B` 是多出来的）。结果是 [parser.hpp:16](../libs/expr/include/calc/expr/parser.hpp#L16) `Statement`：语法树，和要存进的变量。
- `Store` 不是运算符，`parse_expression()` 的循环遇到它就停下。所以它出现在别的地方时，自然轮到报错的代码：在操作数的位置（`->A` 前面什么也没有，`1+->A`）是缺少数字（[parser.cpp:264](../libs/expr/src/parser.cpp#L264)）；在括号或参数里（`(1->A)`），由 `unexpected_after_operand()` 说明 `->` 只能在最后（[parser.cpp:447](../libs/expr/src/parser.cpp#L447)）。
- 解析器也要知道哪些变量有值：`parse()`（[parser.cpp:578](../libs/expr/src/parser.cpp#L578)）的第二个参数就是变量表，解析器只看有哪些字母，不看值（[parser.cpp:290](../libs/expr/src/parser.cpp#L290)）。有值的字母成为 `Variable` 节点（[ast.cpp:34](../libs/expr/src/ast.cpp#L34) `make_variable()`），节点里记着这个字母；没有值的报未定义（R7）。这样 `2x` 才对：`x` 没有值时报 `x` 未定义；有值时是 `2*x`（R9，第 12 步起）。
- 求值：[evaluator.cpp:236](../libs/expr/src/evaluator.cpp#L236) `value_of_variable()` 从 `context_.variables` 里找这个字母。一行算式里的变量，解析时已经确认过有值，所以都找得到；函数里的变量到这时才检查（第 15 步起，§4.19），没有值就报未定义，不编一个值出来。
- 存进去：[evaluator.cpp:343](../libs/expr/src/evaluator.cpp#L343) `evaluate_line()` 返回 [evaluator.hpp:43](../libs/expr/include/calc/expr/evaluator.hpp#L43) `LineValue`：值，和要存进的变量。[session.cpp:172](../libs/session/src/session.cpp#L172) `Session::calculate()` 在求值成功以后才存，所以出错时变量、历史和 `Ans` 都不变（`1/0->A` 不改 A）。`A+1->A` 用的是 A 原来的值：求值时 `Context` 里是旧的变量表（[session.cpp:158](../libs/session/src/session.cpp#L158)），算完才存新的。
- 一行以 `->` 开头时补上 `Ans`（你选的 A1）：`needs_ans()` 多认一种开头（[ans.cpp:13](../libs/expr/src/ans.cpp#L13)），`Session` 和行编辑都用它（§4.14）。行编辑多一个难处：`->` 要按两个键，按 `-` 时还不知道是负号还是存储。所以 [line_editor.cpp:253](../apps/cli/line_editor.cpp#L253) 在行里只有一个 `-`、光标在它后面时，把 `-` 和新按的键连起来问 `needs_ans()`：是 `->`，就在行首插入 `Ans`，再把光标放回 `-` 后面（`typed` 记着插入以前光标前有几个字节），然后插入 `>`，得到 `Ans->`。
- 存档：[session_file.cpp:289](../libs/session/src/session_file.cpp#L289) 每个变量写一行 `var`，值用 `format_exact()`，所以重启后完全相同：`1/3->B` 以后，`B*3` 正好是 1。读的时候见 §4.8，损坏时见 §4.9。
- `:vars`：[repl.cpp:303](../apps/cli/repl.cpp#L303) `print_variables()`（§4.7）。

### 4.16 显示模式：[display.cpp](../libs/expr/src/display.cpp)

第 10 步（2026-12-11）加入，规则见 01 文档 §3.1 的“结果显示”，舍入的设计理由见 02 文档 D18。

- [display.hpp:20](../libs/expr/include/calc/expr/display.hpp#L20) `DisplayMode`：记数法 `Notation`（[display.hpp:9](../libs/expr/include/calc/expr/display.hpp#L9)：`Normal`、`Scientific`、`Engineering`）加小数位数 `fix`：空的是 FLOAT，0–9 是 FIX 0–9。`DisplayMode{}` 就是 NORMAL FLOAT，所以不带模式的调用 `format_for_display(x)` 和以前一样。它由 `Session` 保管、写进存档（§4.9），不进 `Context`：计算用不到它。
- 舍入不在 `double` 上做，而在一串十进制数字上做（你选的 A1）。[display.cpp:46](../libs/expr/src/display.cpp#L46) `shortest_decimal()` 让 `std::to_chars` 用科学计数法写出能还原这个 `double` 的最短的十进制数（[display.cpp:51](../libs/expr/src/display.cpp#L51)），例如 12345.678 写成 `1.2345678e+04`；取出数字 `12345678` 和指数 4，放进 [display.cpp:25](../libs/expr/src/display.cpp#L25) `Decimal`。存档用的 `format_exact()` 写的也是这个最短的数（§4.6），所以 `1.005` 的数字是 `1005`，而不是它的二进制值 1.00499999999999989…。
- [display.cpp:71](../libs/expr/src/display.cpp#L71) `round_at()`：保留到 10^place 那一位，看它后面的一位：是 5 到 9 就进一（[display.cpp:75](../libs/expr/src/display.cpp#L75)）。符号最后才加，所以正好一半时远离 0：FIX 0 下 `2.5` 和 `-2.5` 是 `3` 和 `-3`。进一时，末尾的 9 变成 0 再往前进（[display.cpp:80](../libs/expr/src/display.cpp#L80)）；全是 9 时在最前面补一个 1，指数加一（[display.cpp:84](../libs/expr/src/display.cpp#L84)–[85](../libs/expr/src/display.cpp#L85)），所以 FIX 2 下 `99.996` 是 `100.00`。
- [display.cpp:130](../libs/expr/src/display.cpp#L130) `show_normal()`：先按 10 位有效数字舍入，用舍入以后的指数决定要不要改用科学计数法（[display.cpp:131](../libs/expr/src/display.cpp#L131)–[132](../libs/expr/src/display.cpp#L132)），所以 `0.000099999999995` 舍入成 `0.0001`，照常写。FIX n 时，小数位数取 n 和 9−e 里小的那个（[display.cpp:138](../libs/expr/src/display.cpp#L138)），e 是第一位数字的指数，所以一共最多 10 位：FIX 9 下 `12345.678` 是 `12345.67800`。进一让小数点前多出一位时（FIX 2 下的 `99999999.996`），再算一次小数位数（[display.cpp:140](../libs/expr/src/display.cpp#L140)），显示 `100000000.0`。
- [display.cpp:149](../libs/expr/src/display.cpp#L149) `show_scientific()`：FIX n 时保留 n+1 位有效数字（小数点前一位，后面 n 位），FLOAT 时 10 位。
- [display.cpp:155](../libs/expr/src/display.cpp#L155) `show_engineering()`：[display.cpp:121](../libs/expr/src/display.cpp#L121) `engineering_exponent()` 把指数往下取到 3 的倍数。C++ 的 `%` 对负数给出负的余数，`-1 % 3` 是 −1 [公认]，所以先加 3 再取一次余数：`0.5` 的指数 −1 变成 −3，显示 `500e-3`。FIX 时进一可能跨过 3 的倍数（ENG FIX 0 下的 `999.6`），这时重新选指数（[display.cpp:165](../libs/expr/src/display.cpp#L165)），显示 `1e3`。
- [display.cpp:176](../libs/expr/src/display.cpp#L176) `format_for_display()`：FIX 的位数先限制在 0–9（[display.cpp:179](../libs/expr/src/display.cpp#L179)）；0 单独处理（[display.cpp:181](../libs/expr/src/display.cpp#L181)），`-0` 也在这里，所以不带负号（N6）；然后按记数法选一种写法，NORMAL 放不下时用科学计数法（[display.cpp:185](../libs/expr/src/display.cpp#L185)–[188](../libs/expr/src/display.cpp#L188)）；最后加负号，但舍入以后成了 0 的不加（[display.cpp:191](../libs/expr/src/display.cpp#L191)）：FIX 2 下 `-0.001` 是 `0.00`。
- 和第 10 步以前的比较：`display_tests.cpp` 用固定种子的随机数，把 NORMAL FLOAT 和以前的 `{:.10g}`、SCI FLOAT 和 `{:.9e}`、FIX 2 和 `{:.2f}` 比较。按二进制的值舍入和按最短的十进制数舍入，只有两种情况可能不同：最短的十进制数比保留的位数正好多一位、而且这一位是 5（这时二进制值可能略小、略大或正好是一半）；或者是次正规数（它的精度低，最短的十进制数可能和精确值差得多）。测试跳过这两种数，其余的要求完全一样，并检查比较过的数够多。

### 4.17 分数：[fraction.cpp](../libs/expr/src/fraction.cpp)

第 11 步（2026-12-12）加入，规则见 01 文档 S9 和 §3.1 的“结果显示”，设计理由见 02 文档 D19。`>Frac` 和 `->` 一样写在一行的最后（§4.15），只是它不存东西，只改变这一行怎样显示。

- 从输入到显示：Lexer 把连着写的 `>Frac` 切成 `ToFraction` 记号（§4.2）。[parser.cpp:108](../libs/expr/src/parser.cpp#L108)：`parse_statement()` 在表达式和可以有的 `->A` 之后接受它，后面必须是行尾，否则报错（[parser.cpp:110](../libs/expr/src/parser.cpp#L110)，例如 `0.75>Frac->A`），标出后面的全部，范围由 [parser.cpp:162](../libs/expr/src/parser.cpp#L162) `rest_of_line()` 算出；`parse_store_target()` 也让 `->A` 后面跟 `>Frac`（[parser.cpp:423](../libs/expr/src/parser.cpp#L423)）。结果记在 [parser.hpp:19](../libs/expr/include/calc/expr/parser.hpp#L19) `Statement::as_fraction`；`evaluate_line()` 把它放进 `LineValue`（[evaluator.cpp:349](../libs/expr/src/evaluator.cpp#L349)），`Session::calculate()` 再放进 `Calculation`（[session.hpp:34](../libs/session/include/calc/session/session.hpp#L34)），REPL 用它选择怎样显示（§4.7）。值本身一路不变，所以 `Ans`、变量和存档里都是完整的数。
- [fraction.hpp:13](../libs/expr/include/calc/expr/fraction.hpp#L13)–[19](../libs/expr/include/calc/expr/fraction.hpp#L19)：三个上限（你选的 A1、B1）：分子最多 999999，分母最多 9999，相对误差最多 10⁻¹⁴。要改上限，只改这三行。
- [fraction.cpp:13](../libs/expr/src/fraction.cpp#L13) `find_fraction()`：连分数。以 0.75 为例：0.75 = 0 + 1/(1 + 1/3)。每一步取整数部分（[fraction.cpp:33](../libs/expr/src/fraction.cpp#L33)），剩下的小数部分取倒数接着展开（[fraction.cpp:51](../libs/expr/src/fraction.cpp#L51)–[53](../libs/expr/src/fraction.cpp#L53)），依次得到 0、1、3。在每一个整数后面截断，得到渐近分数 0/1、1/1、3/4，第三个就是 0.75。渐近分数不用每次从头算：新的分子 = 这一步的整数 × 上一个分子 + 再上一个分子，分母也一样（[fraction.cpp:38](../libs/expr/src/fraction.cpp#L38)–[39](../libs/expr/src/fraction.cpp#L39)）；开始前的两个是 0/1 和 1/0（[fraction.cpp:27](../libs/expr/src/fraction.cpp#L27)–[30](../libs/expr/src/fraction.cpp#L30)），所以第一个渐近分数就是 a0/1，整数和 0 第一步就找到了。
  - 每得到一个渐近分数，就看它和结果的差是不是不超过 10⁻¹⁴ × 结果（[fraction.cpp:48](../libs/expr/src/fraction.cpp#L48)）。是就找到了，符号最后再加上（[fraction.cpp:49](../libs/expr/src/fraction.cpp#L49)）。渐近分数一个比一个接近结果，分子、分母只会变大或不变，所以一旦超过上限（[fraction.cpp:40](../libs/expr/src/fraction.cpp#L40)），后面的也都超过，就算没找到。`pi` 的整数依次是 3、7、15、1、292，渐近分数是 3/1、22/7、333/106、355/113、103993/33102：355/113 和 π 差 2.7×10⁻⁷，太远；下一个的分母超过 9999，所以 `pi>Frac` 显示小数。
  - 为什么只看渐近分数就够：和结果差不到 1/(2q²) 的分数 p/q 一定是渐近分数（Legendre 定理）[公认]，10⁻¹⁴ 的误差比这小得多。所以不用试每一个分母；`fraction_tests.cpp` 把它和“从 1 到 9999 试每一个分母”的结果比过（§5）。
  - [fraction.cpp:36](../libs/expr/src/fraction.cpp#L36)：先看这一步的整数是不是已经超过分子的上限，再把它转成整数。小数部分很小时，取倒数会得到很大的数，甚至无穷大，直接转成 `std::int64_t` 会溢出，那是未定义行为。整数超过 999999 时，第一个渐近分数的分子、以后的分母都会超过上限，所以直接返回没找到，乘积也就一直很小。
  - [fraction.cpp:14](../libs/expr/src/fraction.cpp#L14)：无穷大和 NaN 直接返回没找到。计算结果总是有限数（N1），这一行只是保险：NaN 转成整数也是未定义行为。[fraction.cpp:52](../libs/expr/src/fraction.cpp#L52)：小数部分正好是 0 时，连分数到头了，后面没有渐近分数。
- [fraction.cpp:57](../libs/expr/src/fraction.cpp#L57) `format_fraction()`：分母是 1 时只写分子，`2>Frac` 显示 `2`。[fraction.cpp:62](../libs/expr/src/fraction.cpp#L62) `format_as_fraction()`：找到分数就写分数，任何显示模式下都一样；找不到就交给 `format_for_display()`，按显示模式写（§4.16）。
- [fraction.cpp:69](../libs/expr/src/fraction.cpp#L69) `ends_with_to_fraction()`：`:history` 用它判断一行是不是以 `>Frac` 结尾。第 13 步起，它把这一行切成记号，看行尾前面的最后一个记号是不是 `ToFraction`，所以 `►Frac` 也算，末尾的空格和制表符照样不算（R2）；以前是比较文字，只认 `>Frac`。历史记录只有每一行的文字和值，没有记“显示成分数”。`>Frac` 只能写在一行的最后（S9），所以对算成功、记进历史的行，这和解析器记下的完全一样；存档的格式也就不用改，第 10 步的 calc 也能读这样的存档，只是显示小数（§6）。

### 4.18 自动补括号和 Unicode 符号：[parentheses.cpp](../libs/expr/src/parentheses.cpp) 和 [lexer.cpp](../libs/expr/src/lexer.cpp)

第 13 步（2026-12-15）加入，规则见 01 文档 S4、R1，设计理由见 02 文档 D21、D22。

- [parentheses.cpp:12](../libs/expr/src/parentheses.cpp#L12) `close_parentheses()`：先切成记号，切不成就原样返回，由解析器报错（[parentheses.cpp:14](../libs/expr/src/parentheses.cpp#L14)）。然后从头数到算式的末尾，也就是 `->`、`>Frac` 或行尾（[parentheses.cpp:15](../libs/expr/src/parentheses.cpp#L15)）：遇到 `(` 加一，遇到 `)` 减一；`)` 多出来时原样返回（[parentheses.cpp:29](../libs/expr/src/parentheses.cpp#L29)）。不缺 `)` 就原样返回（[parentheses.cpp:33](../libs/expr/src/parentheses.cpp#L33)）。算式后面还有括号时（`(1->A)`），无论怎样补都是错的，也原样返回（[parentheses.cpp:36](../libs/expr/src/parentheses.cpp#L36)）。最后把缺的 `)` 插在算式最后一个记号的后面（[parentheses.cpp:40](../libs/expr/src/parentheses.cpp#L40)）：插在记号后面，不是插在 `->` 前面，所以 `(1 ->A` 变成 `(1) ->A`，空格留在原处。
  - 循环停下时 `i` 指着算式后面的那个记号。`i` 是 0 时（这一行以 `->` 开头，或者是空行），循环一次也没有执行，`open` 是 0，在 [parentheses.cpp:33](../libs/expr/src/parentheses.cpp#L33) 就返回了，所以后面的 `i - 1` 不会小于 0。
- 补在 `Session::calculate()` 里（[session.cpp:165](../libs/session/src/session.cpp#L165)），在补 `Ans` 之后：`*(1+1` 先变成 `Ans*(1+1`，再变成 `Ans*(1+1)`。`Ans` 加在开头、`)` 加在算式末尾，所以先后不影响结果；先补 `Ans` 和读这一行的顺序一致。定义函数的行也补，在 REPL 里（[repl.cpp:455](../apps/cli/repl.cpp#L455)，第 15 步加入，§4.19）。
- [lexer.hpp:43](../libs/expr/include/calc/expr/lexer.hpp#L43) `kSymbols`：7 个符号和它们的 ASCII 写法。[lexer.cpp:223](../libs/expr/src/lexer.cpp#L223) `starting_symbol()` 看一段文字是不是以其中一个开头。`tokenize()` 认完 ASCII 的记号以后查它（[lexer.cpp:281](../libs/expr/src/lexer.cpp#L281)），由 [lexer.cpp:170](../libs/expr/src/lexer.cpp#L170) `symbol_token()` 做成记号：`→` 是 `Store`；`►` 后面必须紧跟 `Frac`，合起来是一个 `ToFraction`（[lexer.cpp:173](../libs/expr/src/lexer.cpp#L173)），否则由 `unexpected_arrow()` 报错（§4.2）；`π`、`√` 是 `Name`；`×`、`÷`、`−` 是对应的运算符。记号的位置是符号的字节范围，`π` 占 2 个字节。
- `π`、`√` 这两个 `Name` 记号的文字是符号本身。[builtins.cpp:48](../libs/expr/src/builtins.cpp#L48)：`find_builtin()` 把它们换成 `pi`、`sqrt` 再查表，所以解析器、求值器都不用改。切名字的规则（R6）也不用改：符号不是字母，`2πr` 照样切成 `2`、`π`、`r`，`exπ` 切成 `e`、`x`、`π`。
- 解析器只改了错误信息：`->` 和 `>Frac` 的错误引用记号的原文（`text_of()`，例如 [parser.cpp:396](../libs/expr/src/parser.cpp#L396)），所以 `5→` 报 `Missing a variable after '→', as in 5→A`。
- [lexer.cpp:194](../libs/expr/src/lexer.cpp#L194) `unexpected_character()`：其他非 ASCII 字符的错误（[lexer.cpp:290](../libs/expr/src/lexer.cpp#L290)）。用 `decode_utf8()`（§4.12）读出这一个字符，标记只标它。不是合法 UTF-8 的字节，报它的编码；U+0080–U+009F 是控制字符；全角字符（U+FF01–U+FF5E）是 ASCII 字符 `!` 到 `~` 的全角写法，码点减去 0xFEE0 就是对应的 ASCII 字符，错误信息提示写它（[lexer.cpp:212](../libs/expr/src/lexer.cpp#L212)）；其他字符的错误信息列出接受的 7 个符号，由 [lexer.cpp:183](../libs/expr/src/lexer.cpp#L183) `symbol_list()` 从 `kSymbols` 拼出来，表改了，信息跟着改。
- 错误标记按列对齐（§4.7 的 `error_marker()`）：`π` 占 2 个字节、1 列，`（` 占 3 个字节、2 列，按字节画的话 `^` 会偏右。

### 4.19 函数 Y1–Y9、Y0：[functions.cpp](../libs/expr/src/functions.cpp)

第 15 步（2026-12-15）加入，规则见 01 文档 R12、S10、S11、N18，设计理由见 02 文档 D23。先跟着 `Y1=x^2-2` 和 `2Y1(3)` 各走一遍，再看几处难的地方。

**定义：`Y1=x^2-2`**

1. [repl.cpp:617](../apps/cli/repl.cpp#L617)：REPL 拿到一行，先看它是不是命令（`:` 开头），再用 `find_definition()` 看它是不是定义，都不是才交给 `session.calculate()`。定义不是计算，不经过 `calculate()`，所以 `Ans` 和历史自然不变。
2. [functions.cpp:59](../libs/expr/src/functions.cpp#L59) `find_definition()`：跳过开头的空格，看是不是 `Y`（或 `y`）和一个数字，再看后面（可以隔着空格）是不是 `=`。是的话返回 [functions.hpp:57](../libs/expr/include/calc/expr/functions.hpp#L57) `DefinitionLine`：哪个函数、`=` 后面的文字、这段文字从这一行的第几个字节开始。`Y12=x`、`A=5` 不是定义，返回 `std::nullopt`，照常当作算式，由 Lexer 报错。文字写得对不对，这里不管。
3. [repl.cpp:440](../apps/cli/repl.cpp#L440) `define_or_delete()`：`=` 后面什么也没有就是删除（[repl.cpp:444](../apps/cli/repl.cpp#L444)）；否则先补上缺少的 `)`（[repl.cpp:455](../apps/cli/repl.cpp#L455)，§4.18），再交给 `make_function()`。写错时（[repl.cpp:457](../apps/cli/repl.cpp#L457)），错误的位置是从 `=` 后面数起的，加上 `text_begin` 才是整行里的位置；原来的函数不动。
4. [functions.cpp:37](../libs/expr/src/functions.cpp#L37) `make_function()`：检查长度，用 `parse_function_text()`（[parser.cpp:586](../libs/expr/src/parser.cpp#L586)）解析一次，把文字和语法树一起放进 [functions.hpp:22](../libs/expr/include/calc/expr/functions.hpp#L22) `Function`。
5. [session.cpp:200](../libs/session/src/session.cpp#L200) `Session::set_function()`：放进函数表，立刻保存（§4.9）。函数表 [functions.hpp:41](../libs/expr/include/calc/expr/functions.hpp#L41) `Functions` 是一个 `std::map`，键是名字里的数字。`std::map` 按键从小到大排，字符 `'0'` 比 `'1'` 小，`Y0` 会跑到最前面；所以给了它第三个模板参数 [functions.hpp:34](../libs/expr/include/calc/expr/functions.hpp#L34) `FunctionOrder`，换一种比较的办法，让 `Y0` 排在 `Y9` 后面，和 TI-84 的 Y= 画面一样。`:funcs` 和存档按这个次序写，不用另外排。
6. [repl.cpp:468](../apps/cli/repl.cpp#L468)：`undefined_names()`（[functions.cpp:77](../libs/expr/src/functions.cpp#L77)）把整棵树走一遍，列出现在还没有值的字母和没有定义的函数，有就加一行 `Note: A is not defined yet.`。这不是错误：它们可以以后再定义，但也可能是打错了（`sn(x)`）。

**解析函数的文字**

函数的文字和普通的一行用同一个 `Parser`。它有两个构造函数：[parser.cpp:84](../libs/expr/src/parser.cpp#L84) 读一行算式，带着变量表和函数表；[parser.cpp:91](../libs/expr/src/parser.cpp#L91) 读函数的文字，没有这两张表（指针是 `nullptr`），[parser.cpp:145](../libs/expr/src/parser.cpp#L145) `in_function()` 看的就是这一点。优先级、括号、函数调用的代码完全共用，只有这几处不同：

- 名字（[parser.cpp:283](../libs/expr/src/parser.cpp#L283)）：`x` 或 `X` 成为一个 `Argument` 节点（[ast.cpp:42](../libs/expr/src/ast.cpp#L42)，“用这个函数时给的那个数”）；别的字母都成为 `Variable` 节点，不管现在有没有值。只差大小写就是内置名字的几个字母（`Sin`、`PI`）仍然报错，因为多半是打错了；单独一个字母不算，函数里的 `E` 就是变量 `E`（[parser.cpp:509](../libs/expr/src/parser.cpp#L509)）。
- 函数名后面没有 `(` 时（[parser.cpp:317](../libs/expr/src/parser.cpp#L317)）：在函数里，`Y1` 就是 `Y1(x)`（你选的 C1，和 TI-84 一样）；在一行算式里是错误，信息写出它的定义和正确的写法（[parser.cpp:325](../libs/expr/src/parser.cpp#L325)）。
- 函数有没有定义：一行算式在解析时就查（[parser.cpp:322](../libs/expr/src/parser.cpp#L322)），函数里的等到用的时候再查。
- 结尾（[parser.cpp:125](../libs/expr/src/parser.cpp#L125) `parse_function_text()`）：只能有一个表达式；`->` 和 `>Frac` 有专门的错误信息，因为它们说的是一行的结果，不是函数。

函数名本身由 Lexer 认：`Y` 或 `y` 后面紧跟着数字，就是一个 `Function` 记号（[lexer.cpp:248](../libs/expr/src/lexer.cpp#L248)）。这个检查要放在切名字（R6）之前，否则 `Y1` 会先切成名字 `Y` 和数字 `1`。数字不止一个时（`Y12`）报错（[lexer.cpp:128](../libs/expr/src/lexer.cpp#L128) `read_function_name()`）。记号里不用另外存是哪个函数：它总是两个字节，第二个就是那个数字（[parser.cpp:313](../libs/expr/src/parser.cpp#L313)）。

**计算：`2Y1(3)`**

1. Lexer 切成 `Number(2) Function(Y1) LParen Number(3) RParen End`。
2. 解析成 `(2 * Y1(3))`：`2` 和 `Y1` 之间是省略的 `*`（§4.3）；`Y1(3)` 是一个 `FunctionCall` 节点（[ast.cpp:75](../libs/expr/src/ast.cpp#L75) `make_function_call()`），记着数字 `'1'` 和参数 `3` 的树。
3. 求值走到这个节点时，交给 [evaluator.cpp:259](../libs/expr/src/evaluator.cpp#L259) `call_function()`：
   - 在函数表里找 Y1（[evaluator.cpp:260](../libs/expr/src/evaluator.cpp#L260)），没有就报错；
   - 看 Y1 是不是正在算，是就是循环引用（[evaluator.cpp:264](../libs/expr/src/evaluator.cpp#L264)，见下面）；
   - 算出参数 3（[evaluator.cpp:272](../libs/expr/src/evaluator.cpp#L272)）；
   - 数一次（[evaluator.cpp:274](../libs/expr/src/evaluator.cpp#L274)，见下面的上限）；
   - 建一个 `Frame`，写着“Y1，x = 3”（[evaluator.cpp:281](../libs/expr/src/evaluator.cpp#L281)），带着它去算 Y1 的树（[evaluator.cpp:282](../libs/expr/src/evaluator.cpp#L282)）。树里的 `x` 是 `Argument` 节点，返回 `frame->call.x`（[evaluator.cpp:208](../libs/expr/src/evaluator.cpp#L208)），所以得 3² − 2 = 7。
4. 回到外面，2 × 7 = 14。

**`Frame`：正在算的函数连成的一串**（[evaluator.cpp:152](../libs/expr/src/evaluator.cpp#L152)）。例如 `Y1=x^2-2`，`Y2=2Y1(x+1)`，算 `Y2(3)`，算到 Y1 里面时：

```
Y1, x = 4   --used_by-->   Y2, x = 3   --used_by-->   nullptr (the line itself)
```

每个 `Frame` 是 `call_function()` 的一个局部变量，`used_by` 是指向外面那一个的指针。外面的 `call_function()` 正等着里面的算完，还没有返回，它的局部变量就还在，所以指针一直有效；里面的返回时，它自己的 `Frame` 也就没有了。这一串有三个用处：

- **`x` 的值**：总是看当前的这一个，所以 Y1 里的 `x` 是 4，回到 Y2 以后又是 3，不用保存再恢复。变量 `x` 从头到尾没有碰过：先 `5->x`，算了 `Y1(2)` 以后 `x` 还是 5。
- **循环引用**：要算的函数如果已经在这一串里，它的值就取决于它自己，永远算不完。`call_function()` 顺着 `used_by` 一个一个地看（[evaluator.cpp:264](../libs/expr/src/evaluator.cpp#L264)），找到就报错；[evaluator.cpp:159](../libs/expr/src/evaluator.cpp#L159) `circular_reference()` 再顺着这一串写出经过，例如 `Y5 uses Y6, which uses Y5`。参数在建 `Frame` 之前就算完了，所以 `Y1(Y1(3))` 不算循环：算里面那个时，外面那个还没有开始。
- **错误出在哪个函数里**：见下一段。

**函数里的错误。** `Y3=1/x`，`Y2=Y3(x-1)+1`，算 `Y2(1)`：除以零发生在 Y3 里，这时错误的位置是 `1/x` 这段文字里的位置，画在用户打的 `Y2(1)` 下面没有意义。所以 `call_function()` 拿到里面传出来的错误时（[evaluator.cpp:287](../libs/expr/src/evaluator.cpp#L287)），如果还没有写明是哪个函数，就写上自己：Y3，x = 0。再往外传到 Y2 时已经写明了，不再改，所以报的总是最里面、真正出错的那个。[repl.cpp:559](../apps/cli/repl.cpp#L559) `print_error()` 看到 `in_function`，就在信息后面加上 `, in Y3 with x = 0`，把标记画在 Y3 的定义下面。这里的 `x` 用当前的记数法，但不按 FIX 舍入（[repl.cpp:581](../apps/cli/repl.cpp#L581) `x_text()`）：FIX 2 下 x 是 0.004 的话，写成 `x = 0.00` 就看不出为什么出错了。参数里的错误（`Y3(1/0)`）是在外面那段文字里算的，照常标在那一行上。

**两个上限**（§3.3）

- 用函数的次数（[limits.hpp:23](../libs/expr/include/calc/expr/limits.hpp#L23)）：`Evaluator` 每次计算建一个，`function_calls_` 数这一次一共用了几次函数。没有循环引用也可能要算很久：Y2 把 Y1 加 99 次，Y3 把 Y2 加 99 次……到 Y5 就要用一亿次左右。
- 层数（[limits.hpp:28](../libs/expr/include/calc/expr/limits.hpp#L28)）：`value_of()` 每往下一层就把 `depth_` 加一，算完减一（[evaluator.cpp:180](../libs/expr/src/evaluator.cpp#L180)）。函数的树接在用它的那个节点下面，所以 `depth_` 数的是几棵树加起来的层数。
- 超过这两个上限的错误标在一行算式里的那个函数上（[evaluator.cpp:285](../libs/expr/src/evaluator.cpp#L285)），不写是哪个函数：它说的是整个计算太大，不是正好轮到的那个函数写错了。
- 为什么 `value_of()`、`calculate()` 写得这么短，别的事都交给其他函数（`too_deep()`、`value_of_variable()`、`call_builtin()`、`combine()`……）：每往下一层，这两个函数的局部变量就要在栈上多占一份，1000 层就是 1000 份；放在别的函数里的局部变量，只有真的走到那里才占。第一次写的时候，前三个的内容还在这两个函数里，`debug` 预设每层占约 1.9 KB，`asan` 预设约 4.3 KB；分出去以后是 0.7 KB 和 1.9 KB [已验证，本机 2026-12-15]。

**几张表共用一棵树。** 每次计算，`Session::calculate()` 都把变量表和函数表复制一份放进 `Context`（[session.cpp:158](../libs/session/src/session.cpp#L158)）。语法树的节点用 `NodePtr`，也就是 `std::unique_ptr`：它只有一个主人，不能复制。所以 `Function` 里放的是 `std::shared_ptr<const Node>`（[functions.hpp:26](../libs/expr/include/calc/expr/functions.hpp#L26)）：可以有好几个主人，复制它只是多记一个主人，树还是那一棵，最后一个主人消失时才删掉。`const` 表示谁也不能改这棵树，所以共用是安全的。

**存档。** [session_file.cpp:292](../libs/session/src/session_file.cpp#L292) 每个函数写一行 `func`，内容就是打的文字；读回来时由 [session_file.cpp:171](../libs/session/src/session_file.cpp#L171) `parse_function_fields()` 再用 `make_function()` 解析（§3.4、§4.8）。

### 4.20 数值表：[x_values.cpp](../libs/graph/src/x_values.cpp)、[table.cpp](../libs/graph/src/table.cpp) 和 [table_command.cpp](../apps/cli/table_command.cpp)

第 16 步（2026-12-16）加入，规则见 01 文档 §3.9（T1–T4），设计理由见 02 文档 D24。先跟着 `:table Y1 Y2 from -0.3 to 0.3 step 0.1` 走一遍：

1. REPL 认出 `:table`（[repl.cpp:495](../apps/cli/repl.cpp#L495)），交给 [table_command.cpp:224](../apps/cli/table_command.cpp#L224) `table_command()`。它是一条流水线：读命令 → 找出函数 → 得出 x → 算表格 → 打印。哪一步出错，就打印错误、标出位置，然后返回。
2. **读命令**：[table_command.cpp:70](../apps/cli/table_command.cpp#L70) `read_command()`。先由 [table_command.cpp:54](../apps/cli/table_command.cpp#L54) `find_keywords()` 找出 `from`、`to`、`step` 在哪里，它们把命令切成几段：第一个关键词前面是函数名（[command_parts.cpp:20](../apps/cli/command_parts.cpp#L20) `read_functions()`），每个关键词后面、下一个关键词前面是一个算式。每一段都记着自己从命令的第几个字节开始（[command_parts.hpp:16](../apps/cli/command_parts.hpp#L16) `Part`），所以后面不管哪一步出错，标记都能画在整条命令的正确位置。第 17 步起 `:graph` 和 `:window` 也这样读，所以这部分在 `command_parts.cpp` 里，几条命令共用。
3. 算式交给 [command_parts.cpp:55](../apps/cli/command_parts.cpp#L55) `read_number()`，用的是普通的 `evaluate_line()`，所以 `2pi`、`A+1`、`Y1(2)` 都能写。错误的位置是从这一段的开头数起的，要加上 `number.begin`（[command_parts.cpp:62](../apps/cli/command_parts.cpp#L62)）。
4. **每一行的 x**：[x_values.cpp:86](../libs/graph/src/x_values.cpp#L86) `x_values()`，见下面。
5. **算表格**：[table.cpp:20](../libs/graph/src/table.cpp#L20) `make_table()` 一列一列、一格一格地调用 [evaluator.cpp:334](../libs/expr/src/evaluator.cpp#L334) `evaluate_function()`。它造一棵 `Y1(x)` 的小语法树交给求值器，所以和打 `Y1(2)` 走的是同一段代码（§4.19）。每一格是一个 `Result<double>`，要么是数，要么是 `Error`，放进 [table.hpp:20](../libs/graph/include/calc/graph/table.hpp#L20) `Column`：这就是“一格出错不影响别的格子”。
6. **打印**，见最后。

**x 为什么不直接算。** 起点 + 行号 × 步长，在人看来很自然，但 0.1 和 −0.3 在 `double` 里都不是准确的值（§4.2 的 `strtod` 只能给出最接近的）：

```
-0.3 + 3 * 0.1       = 5.551115123e-17     the errors of -0.3 and 0.1 do not cancel
(-3 + 3 * 1) / 10    = 0                   integers are exact, and only the division rounds
```

第二行就是 [x_values.cpp:23](../libs/graph/src/x_values.cpp#L23) `Grid` 的做法：`(from + i * step) / divisor * unit`，前三个都是整数。`double` 能准确地表示 2⁵³ 以内的整数，所以括号里没有误差，行号多大都一样；除法只舍入一次，得到的就是最接近准确结果的 `double`，也就是直接打 `0.3` 得到的那个。

- [x_values.cpp:43](../libs/graph/src/x_values.cpp#L43) `find_decimal()`：从 `double` 找回人打的小数。依次试 0 位、1 位、2 位小数……：乘上 10 的几次方，取整，再除回来，正好等于原来的数就是它。0.1 试到 1 位就找到了 1/10；`pi/6` 试到 15 位都不相等，所以不是小数。
- [x_values.cpp:54](../libs/graph/src/x_values.cpp#L54) `decimal_grid()`：把起点和步长化成同样的位数，−0.35 和 0.1 就是 −35 和 10，除数 100。
- [x_values.cpp:66](../libs/graph/src/x_values.cpp#L66) `fraction_grid()`：步长是 `1/3` 或者 `pi/6` 时，用 `>Frac` 的 `find_fraction()`（§4.17）找出分数。π 的分数先除以 π 再找，最后乘回来（`unit` 是 π）。在 π 的倍数上，商是准确的整数，x 就是 `5*pi` 那样的数，`sin(x)` 按 N15 得 0；用 15 × (π/3) 算，`pi/3` 的舍入误差会放大 15 倍，`sin(x)` 得 2.4e-15 [已验证]。
- [x_values.cpp:76](../libs/graph/src/x_values.cpp#L76) `find_grid()` 依次试小数、分数、π 的分数。都不是时（例如步长 `sqrt(2)`）才用起点 + 行号 × 步长。
- **最后一行**：[x_values.cpp:31](../libs/graph/src/x_values.cpp#L31) `steps_to()` 算出走到终点要几步。有舍入误差时，3 步可能算成 2.9999999999999996，直接往下取整就少了一行，所以离整数不到 10⁻⁹ 就当作整数（[x_values.cpp:100](../libs/graph/src/x_values.cpp#L100)）。
- 第一个 x 总是打的起点，正好走到终点时最后一个 x 就是打的终点（[x_values.cpp:112](../libs/graph/src/x_values.cpp#L112)）：`pi/13` 和 1/13 × π 差最后一位 [已验证]，而 `1/(x-pi/13)` 在这一行应该报除以零。

**和 x 无关的错误。** `Y7=A*x` 在 A 没有值时，每一格都是同样的错误，打印一整列 `ERROR` 没有用。[table.cpp:13](../libs/graph/src/table.cpp#L13) `is_about_the_function()` 按错误的种类判断：语法（没有定义的名字）、循环引用、超过上限，换一个 x 也一样。遇到这种错误就不再往下算，把它记在整列上（[table.cpp:38](../libs/graph/src/table.cpp#L38)）；打印时这个函数没有列，最后由 `print_error()` 说明（§4.7）。不能只看第一格：`1/x+B` 在 x = 0 时先遇到除以零，到 x = 1 才发现 B 没有定义。

**打印。** [table_command.cpp:119](../apps/cli/table_command.cpp#L119) `line_up_points()` 把一列的小数点对齐：数一数每个数在小数点前面有几个字符（没有小数点时看 `e` 或者末尾），取最多的，不够的在前面补空格；`ERROR` 不是数，不参加。[table_command.cpp:133](../apps/cli/table_command.cpp#L133) `TextColumn` 在构造函数里做这件事，并记下这一列有多宽。[table_command.cpp:179](../apps/cli/table_command.cpp#L179) `print_table()` 决定一张表放得下几列（最宽 80），[table_command.cpp:161](../apps/cli/table_command.cpp#L161) `print_columns()` 把它们一行一行地打印出来：`std::format("{:<{}}", 文字, 宽度)` 在文字后面补空格，补到这个宽度。[table_command.cpp:196](../apps/cli/table_command.cpp#L196) `print_reasons()` 把一列里同样的原因合成一行。

**上限。** 一格最多用 10000 次函数，由求值器管（§4.19）；`make_table()` 再数整张表一共用了多少次（[table.cpp:29](../libs/graph/src/table.cpp#L29)），超过 100000 次就报错，不打印表格。

### 4.21 图像：[graph.cpp](../libs/graph/src/graph.cpp)、[svg.cpp](../libs/graph/src/svg.cpp)、[graph_command.cpp](../apps/cli/graph_command.cpp) 和 [graph_page.cpp](../apps/cli/graph_page.cpp)

第 17 步（2026-12-17）加入，规则见 01 文档 §3.10（G1–G5），设计理由见 02 文档 D12 和 D25。先跟着 `:graph Y1 Y2` 走一遍（`Y1=x^2-2`，`Y2=1/x`）：

```
:graph Y1 Y2
    |   graph_command()       reads the command, says what the window does not show
    v
make_graph()                  601 x, the values of each function, then the pieces of each curve
    |   Graph: only numbers
    v
svg_text()                    the same curves as an SVG picture: text
    |
    v
GraphPage::draw()             graph.svg, then graph.js with a new number
GraphPage::open()             the first time only: shows graph.html in the browser
```

前两步只有数和文字，不碰文件，也不知道浏览器，所以单元测试可以直接检查每个点的坐标。

1. **读命令**：[graph_command.cpp:151](../apps/cli/graph_command.cpp#L151) `graph_command()`。[graph_command.cpp:39](../apps/cli/graph_command.cpp#L39) `find_as()` 找出单词 `as`，前面是函数名，后面是文件名；函数名用和 `:table` 一样的 `read_functions()` 读（§4.20）。文件名在画图之前就检查，所以写错时什么都不会变。
2. **算曲线**：[graph.cpp:61](../libs/graph/src/graph.cpp#L61) `make_graph()`。[x_values.cpp:120](../libs/graph/src/x_values.cpp#L120) `x_values_between()` 把窗口分成 600 份，得到 601 个 x，用的是数值表的 `Grid`（§4.20），所以默认窗口的正中间正好是 0。然后让数值表的 `make_table()` 算出每个函数在每个 x 上的值，再由 `make_curve()` 把一列值变成曲线，见下面。
3. **写成图片**：[svg.cpp:329](../libs/graph/src/svg.cpp#L329) `svg_text()`，见下面。
4. **给人看**：[graph_page.cpp:64](../apps/cli/graph_page.cpp#L64) `draw()` 和 [graph_page.cpp:70](../apps/cli/graph_page.cpp#L70) `open()`，见下面。
5. 最后说明窗口里看不到的函数（[graph_command.cpp:115](../apps/cli/graph_command.cpp#L115) `print_not_in_window()`）：`make_curve()` 顺便记下了每个函数最小和最大的值，[graph_command.cpp:105](../apps/cli/graph_command.cpp#L105) `round_range()` 把它们放宽到整齐的数，就是建议的窗口。

**从点到曲线。** [graph.cpp:35](../libs/graph/src/graph.cpp#L35) `make_curve()` 按顺序看每个 x，每次处理“这一点到下一点”的一条线段：

- 这一点没有值：什么也不画。`1/x` 在 0 处就是这样，曲线自然断开。
- 下一点也有值：交给 [graph.cpp:22](../libs/graph/src/graph.cpp#L22) `add_line()`。两点都在窗口上面，或者都在下面，就不画；有一点在外面，就用 [graph.cpp:15](../libs/graph/src/graph.cpp#L15) `point_at()` 算出线段和窗口的边相交的地方，画到那里为止。
- 下一点没有值，前一点也没有（[graph.cpp:52](../libs/graph/src/graph.cpp#L52)）：这是孤立的一点，存成起点和终点相同的一段，画图时变成小圆点。

`add_line()` 还要决定是接着上一段画，还是重新开始一段：线段的起点正好是上一段的最后一点，就接上；不是，说明中间断开过（[graph.cpp:31](../libs/graph/src/graph.cpp#L31)）。所以一条 [graph.hpp:28](../libs/graph/include/calc/graph/graph.hpp#L28) `Curve` 是好几段 `Piece`，每一段是一串点。

`point_at()` 里有个小技巧：本来 `(y - a.y) / (b.y - a.y)` 就是“走到边上时走了百分之几”，代码把每个数都先除以 2。比值不变，但一个函数可以从 −1.7e308 跳到 1.7e308，直接相减会超出 `double` 的范围。

**从曲线到图片。** SVG 是一种写成文字的图片，例如 `<path d="M48,65 L49,66 …"/>` 是一条折线：`M` 移到一点，`L` 画一条线到下一点。[svg.cpp:151](../libs/graph/src/svg.cpp#L151) `Picture` 在构造函数里把整张图一部分一部分地接在 `text_` 后面：网格、曲线、名字，最后是图例。

- [svg.cpp:188](../libs/graph/src/svg.cpp#L188) `column()` 和 [svg.cpp:191](../libs/graph/src/svg.cpp#L191) `row()` 把窗口里的坐标换成图上的像素。SVG 的纵坐标从上往下数，所以 `row()` 用的是 `y_max - y`。默认窗口里 1 是 30 个像素，原点在 (348, 364)，抛物线的顶点 (0, −2) 就在 (348, 424)。
- [svg.cpp:115](../libs/graph/src/svg.cpp#L115) `grid_values()` 决定网格画在哪些数上：从窗口宽度的十分之一开始，往上找最近的 1、2 或 5 乘 10 的幂。−10 到 10 的十分之一是 2，所以写 −10、−8、……、10；0 到 37 的是 3.7，所以用 5。
- [svg.cpp:45](../libs/graph/src/svg.cpp#L45) `color_of()` 按函数的数字取颜色，不看画了哪些函数，所以 Y1 总是蓝色。
- [svg.cpp:295](../libs/graph/src/svg.cpp#L295) `add_name()` 从曲线的最右边往左找，找到第一个离别的名字不太近的地方，写上 `Y1`。文字先用白色描一圈边，压在别的线上也看得清。
- [svg.cpp:67](../libs/graph/src/svg.cpp#L67) `escaped()`：`<` 和 `&` 在 SVG 里有别的意思，文字里有它们时要换一种写法。现在的函数里写不了这些字符，以后可能会有。

**会自己更新的网页。** 文件夹里有三个文件：`graph.svg` 是图；`graph.js` 只有一行，例如 `drawn("8239759f")`，括号里是图的 CRC-32（§4.8）；[graph_page.cpp:18](../apps/cli/graph_page.cpp#L18) `graph.html` 是网页，它每秒加载一次 `graph.js`，数和上次不一样才去读新的图。`draw()` 先写图、再写数，网页看到新的数时，新图一定已经写好了。为什么不让网页直接每秒读一次图：试过，浏览器每读一次多占 0.24 MB 内存，半个多小时就超过 600 MB（02 文档 D25）。

`GraphPage` 记着网页打开过没有（[graph_page.cpp:73](../apps/cli/graph_page.cpp#L73)）。怎样打开是从外面传进来的一个函数（`OpenFile`），所以单元测试可以传一个只记下文件名的函数；真的程序传的是 [open_file.cpp:22](../apps/cli/open_file.cpp#L22) `open_with_system()`。它用 [open_file.cpp:39](../apps/cli/open_file.cpp#L39) `posix_spawnp()` 运行系统的 `open`。常见的写法 `system("open " + 文件名)` 会先经过 shell，文件名里有空格或引号就会出错。`open` 打印的东西送进 `/dev/null`（[open_file.cpp:35](../apps/cli/open_file.cpp#L35)），不然会混进 calc 的输出；最多等 3 秒（[open_file.cpp:48](../apps/cli/open_file.cpp#L48)），因为有的 Linux 系统上这个程序会一直等到浏览器关掉。

**不覆盖别人的文件。** `as notes.svg` 时，[graph_command.cpp:71](../apps/cli/graph_command.cpp#L71) `check_free()` 先看这个文件：没有，或者开头 1000 个字节里有 calc 的标记（[svg.hpp:13](../libs/graph/include/calc/graph/svg.hpp#L13) `kSvgMark`），才可以写；别的文件、文件夹都不动。

**窗口。** [window.hpp:11](../libs/graph/include/calc/graph/window.hpp#L11) `Window` 就是四个数，默认 −10 到 10；[window.cpp:27](../libs/graph/src/window.cpp#L27) `window_problem()` 检查它们能不能当窗口，`:window` 和读存档都用它。[graph_command.cpp:230](../apps/cli/graph_command.cpp#L230) `window_command()` 按空格切开四个算式，所以一个算式中间不能有空格：`-2 pi` 分不清是一个数还是两个。窗口和模式一样保存（§4.9）。

## 5. 测试

| 测试 | 内容 |
|---|---|
| [tests/expr_tests.cpp](../tests/expr_tests.cpp) | R1–R11、S1–S9、N2–N17 的每一条规则，乘方（2026-12-09 加入）的结合性、错误、溢出和下溢也在内；名字、函数和常数（2026-12-09 加入）：字母的切法、只差大小写的提示、函数调用的各种错误和标记的位置、每个函数的值（整数的根用 `==`，`exp`、`ln`、`log` 允许最后 2 位二进制的误差）、定义域和参数的错误、名字表里的每个例子都能算；三角函数（2026-12-10 加入）：两种模式下的值、`tan`、`asin`、`acos` 的定义域错误和标记、名字表里的例子在两种模式下都能算，R6 把 `asin` 切成一个名字、把 `cosh` 切成 `cos` 和 `h`；`Ans`（2026-12-10 加入）：`Context` 里的值、和其他运算符的组合、`Ans^2` 在 `Ans` 是负数时得正数、完整的精度、`ans` 和 `ANS` 的提示，以及 S7 的 `needs_ans()`、`with_ans()`（开头有空格、`-2`、空行都不加）；变量和存储（2026-12-11 加入）：哪些名字能当变量、变量的值和完整的精度、大小写的提示（内置名字的提示优先）、`2x` 报哪个错随 `x` 有没有值而变、求值时找不到变量也报错、`->` 的各种写错和标记的位置、`A+1->A` 用旧的值、`->` 是一个记号而 `5--2` 不是、以 `->` 开头的行补 `Ans`；`>Frac`（2026-12-12 加入）：`LineValue` 里的标记和不变的值，`->A>Frac`，末尾的空格，各种写错（大小写、中间有空格、括号和参数里、后面还有东西、前面缺数字、单独的 `>`）和标记的位置，以 `>` 开头的行补 `Ans`；省略的 `*`（2026-12-14 加入）：U12.2 的五条的值和语法树，可以和不可以省略的每一种位置，空格，`-` 总是减号，`2e`、`2E`、`2exp(1)` 的提示，`->` 和 `>Frac`；自动补括号和 Unicode 符号（2026-12-15 加入）：`close_parentheses()` 补和不补的每一种情况，补上的 `)` 算在长度里，`(1+` 和 `sqrt(` 的错误位置；7 个符号的值、语法树和错误（`√16`、`3→π`、`5→`、`(1→A)`、单独的 `►`、`►frac`、`2e−3`、`5−>A`），`exπ` 是 `e*x*π`，以符号开头的行补 `Ans`、`−2` 不补；R1 的其他字符：雪人、汉字、`·`、`–`、`²`、全角字符的提示、不合法的 UTF-8 和 C1 控制字符，标记都只标那一个字符；三个上限的边界值，包括 `^` 的长链、嵌套的函数调用、`2(2(…))` 和省略的 `*` 组成的长链 `AAA…A`；精确格式的往返（显示格式的测试第 10 步移到了 `display_tests.cpp`） |
| [tests/functions_tests.cpp](../tests/functions_tests.cpp) | 函数（2026-12-15 加入，§4.19），R12、S10、S11、N18 的每一条：哪些行是定义、`=` 后面的文字和它的位置，别处的 `=` 报错；`Y1` 是一个记号、`Y12` 报错、`Y0` 排在最后；函数的文字解析成的树（`x` 和 `X`、单独的 `Y1`、没有值的字母、内置名字）、各种写错和标记的位置；`Y1(2)` 的值，和 `^`、省略的 `*`、负号、`->A>Frac` 一起用，`Y1(Y1(3))` 不算循环；变量、`Ans`、角度模式、别的函数都取用到那时的值，参数里的 `x` 是变量；一行里没有定义的函数、单独的 `Y1`、`Y1()`、`5->Y1`；函数里的错误说出是哪个函数和 x，参数里的错误标在这一行上；三种循环引用；10000 次和 1000 层两个上限，都检查刚好在上限和多一点；文字的长度、嵌套、运算符的上限；没有值的名字的清单 |
| [tests/table_tests.cpp](../tests/table_tests.cpp) | 数值表（2026-12-16 加入，§4.20），T1–T3：x 的值，小数的和准确的小数逐位相同（例子，和 2000 张随机的表），步长 `1/3`、`1/49`，π 的分数时 `sin`、`cos` 该是 0 的地方都是 0，第一个和最后一个 x 就是给的数；方向、最后一行、默认 11 行；步长 0、1000 行和 1001 行、很大的数；`evaluate_function()` 和一行里的 `Y1(3)` 相同；一格出错不影响别的；和 x 无关的错误记在整列上；100000 次和 10000 次两个上限，都检查刚好和多一次 |
| [tests/graph_tests.cpp](../tests/graph_tests.cpp) | 图像（2026-12-17 加入，§4.21），G2–G4：哪些数能当窗口；601 个 x 和准确的分数逐位相同，π 的倍数上 `sin` 是 0；曲线：抛物线的顶点和它离开窗口的地方、`1/x` 断成两段、孤立的点、出了窗口又回来、从 −1.7e308 到 1.7e308；看不到的函数、有错的函数、100000 次的上限；图片：点和坐标轴的位置、边上的数、很长的数、颜色和虚线、名字不重叠、图例换行、太长的定义 |
| [tests/display_tests.cpp](../tests/display_tests.cpp) | 显示模式（2026-12-11 加入，§4.16）：24 个数在 8 种模式下的样子；A1 的舍入（`2.5`、`-2.5`、`0.125`、`1.005`、`2.675`，以及 `4.35*100` 不是一半）；进位（`99.996`、`999.6`、`99999999.996`、`9999999999.6`）；10 位有效数字的上限和 FIX 位数的限制；NORMAL 改用科学计数法的界限；0 和舍入成 0 的负数不带负号；ENG 的指数在 1 以下也是 3 的倍数；`DBL_MAX` 和次正规数；用固定种子的随机数和 `printf` 比较：FLOAT 20 万个、FIX 2 10 万个，除了 A1 有意不同的数，全都一样 |
| [tests/fraction_tests.cpp](../tests/fraction_tests.cpp) | 分数（2026-12-12 加入，§4.17）：U11.1、U11.2 的例子；0、正负号、整数和最简分数；A1 的上限两边（分子 999999 和 1000000、分母 9999 和 10000、`1e9+1/3`）；B1 的误差两边（差 0.9×10⁻¹⁴ 的找到，1.1×10⁻¹⁴ 的找不到，`1/3+100-100`、`pi*86` 找不到）；最大、最小的 `double`、无穷大和 NaN；10 万个随机的分数，各自偏离几个最小单位，全都找回来；和“从 1 到 9999 试每一个分母”比较：3000 个随机数，以及 2 到 1000 的 `sqrt`、`cbrt`、`ln`、`sin`、`pi*n`、`exp`，结果完全一样；`format_fraction()`、四种显示模式下的 `format_as_fraction()` 和 `ends_with_to_fraction()`（第 13 步起也认 `►Frac`） |
| [tests/trig_tests.cpp](../tests/trig_tests.cpp) | 三角函数本身（2026-12-10 加入，§4.13）：DEG 下 −720° 到 720° 之间每个 15° 的倍数，30° 的倍数和 45° 的奇数倍恰好等于准确值；接近 90° 时的精度；`tan` 没有定义的地方；RAD 下 10⁶ 以内所有的 `n*pi` 和 `n*pi/2` 都当作 0，10⁶ 以内的整数、10⁵ 以内的一位小数和 10⁴ 以内的两位小数都不变，以及 10⁶ 的边界；反三角函数，包括 DEG 下准确的度数。参考值用 `bc -l` 算 |
| [tests/repl_tests.cpp](../tests/repl_tests.cpp) | 出错后继续、命令、空行、超长行、`read_line` 的边界、错误标记的对齐；重启后的 `:history`、损坏存档的提示和 `:recover`、保存失败时结果后面和退出时的提示；另一个程序在用存档时的警告、被拒绝的 `:recover` 和 `:reset`、退出时的提示；拿不到写权限时的提示；`--session` 指向文件夹时的警告、被拒绝的 `:reset` 和 `:recover`、退出时的提示，以及文件夹没有被改名；启动、恢复和 `:recover` 的提示里把主目录写成 `~`；`:mode` 的显示、切换和错误，保存失败时的警告，退出时说明角度模式没有保存（2026-12-10 加入）；`Ans` 和以运算符开头的行（2026-12-10 加入）：结果、错误标记画在 `Ans*` 上、`:history` 记 `Ans*2`、重启后的 `Ans`、`:help` 里的说明，以及补上的 `Ans` 也算在 1000 字节里；变量（2026-12-11 加入）：`:vars` 的空表和排序、`:history` 里记 `Ans->x`、重启后的提示（只有变量时只提 `:vars`）、损坏存档的提示数出变量、`:recover` 以前变量不能用、之后回来、`:help` 里的说明；显示模式（2026-12-11 加入）：`:mode` 列出两种模式，各种写错的参数和说明，结果、`:history` 和 `:vars` 按模式显示、改回 FLOAT 以后完整的值，启动时说明恢复的显示模式，退出时说明没有保存的显示模式，`:help` 里的说明；`>Frac`（2026-12-12 加入）：结果显示成分数，FIX 2 下找不到分数时按模式显示，`:history` 和重启后的 `:history` 里的分数，两种错误信息和标记，`:help` 里的说明；错误标记按列对齐（2026-12-15 加入）：`π`、雪人、汉字前后的 `^`；`:help` 的每一行都不超过 80 列（2026-12-15 加入，第 14 步）；函数（2026-12-15 加入）：`Y1=…` 定义、使用、`:funcs`、`Y1=` 删除，都不动 `Ans` 和历史；写错的定义不改原来的函数，标记画在打的这一行上；定义里缺的 `)` 自动补上，补上以后太长时报长度；没有值的名字的 `Note:`；函数里的错误显示它的定义，标记按列对齐，x 不按 FIX 舍入；启动时数出函数，只有函数时只提 `:funcs`；退出时说明没有保存的函数和删除；`:recover` 以前不能用存档里的函数，之后回来；`:help` 里的说明；`:table`（2026-12-16 加入）：对齐的表格、省略各部分和换次序都得到同一张表、算式里用变量和 `Ans`、DEG，FIX 和 SCI 下的样子，太宽时分成几张，每种原因一行，没有列的函数，两种“算得太多”，18 种写错的命令和标记的位置，表格不进历史、不改 `Ans` 和存档；`:graph`（2026-12-17 加入）：网页只打开一次、打不开时再试、没有终端时只写图、没有文件夹时，`as` 的各种文件名和不覆盖别人的文件，看不到的函数和建议的窗口；`:window`：显示、修改、重启后还在、7 种写错的命令、没有存下时的提示；`:open` |
| [tests/session_path_tests.cpp](../tests/session_path_tests.cpp) | 默认存档的位置：`HOME` 末尾有没有 `/`；`XDG_DATA_HOME` 是绝对路径（这时不需要 `HOME`）或相对路径（被忽略）；没有可用的 `HOME` 时的错误。`~` 的写法：主目录里面的路径、主目录本身、`HOME` 末尾带 `/`；不在主目录里面的 `/Users/meg`、主目录外的路径、相对路径，以及 `HOME` 为空、为 `/`、为相对路径时都照原样写 |
| [tests/session_tests.cpp](../tests/session_tests.cpp) | CRC-32 的公认校验值；存档格式（版本 2）；结果的精确往返；版本 2 不重新计算算式；版本 2 的 20 种损坏和版本 1 的 7 种损坏各自报出的问题和留下的记录数；版本 1 的存档照常恢复，下一次保存（或 `:recover`）写成版本 2；保存和重启恢复；100 条上限；损坏的文件不被改动；`:recover`、`:reset` 和备份编号；读不了的文件；保存失败；残留的 `.tmp`；锁（同时只能有一个持有者、移动后仍然持有、析构时释放、锁文件保留）；第二个会话只读，但照样读入历史；两个会话不会静默丢失记录（双窗口问题在一个进程里的版本）；只读时不能 `:recover`、`:reset`；第一个会话结束后，下一个可以保存；建不了锁文件时只读；存档的位置不是普通文件（文件夹、指向文件夹的符号链接、命名管道）时不加锁、不读写、不改名，`:recover` 和 `:reset` 被拒绝；损坏的存档在启动后被换成文件夹时，`:reset` 不改名；角度模式（2026-12-10 加入）：只有 DEG 写模式行，模式行的各种错误，损坏的存档里好的模式行照样起作用，模式立刻保存、重启后恢复，只读或保存失败时知道模式没有保存，`:recover` 写出当前的模式；`Ans`（2026-12-10 加入）：每一步之后的 `ans()`、`Calculation::input` 和错误的位置、出错时 `Ans` 不变、历史里记补过的行、重启后的 `Ans` 完全相同、存档损坏时从 0 开始和 `:recover` 以后的值；变量（2026-12-11 加入）：`var` 行的写法、顺序和位置，值的精确往返，`var` 行在记录后面也能读，没有变量时文件和以前一样，`var` 行的 6 种损坏，`:recover` 留下的变量（同一个字母取第一行）；存进变量以后的历史和 `Ans`，出错时什么都不变，`->b` 存进 `Ans`，重启后变量完全相同，损坏的存档里的变量等 `:recover`（本次运行的优先），`:reset` 只留本次运行的；显示模式（2026-12-11 加入）：只有不是默认值时才写 `notation`、`decimals` 行，读回来相同，也接受 `normal`、`float`；9 种错误的模式行；损坏的存档里好的显示模式行照样起作用；`set_display_mode()` 立刻保存，改回默认值时模式行消失；只读或保存失败时知道显示模式没有保存；`:reset` 写出当前的显示模式；`>Frac`（2026-12-12 加入）：`Calculation` 里的标记和不变的值，`Ans`、`->A>Frac` 存进的值，单独的 `>Frac` 是 `Ans>Frac`，出错时没有标记，存档里的行和值与以前的格式相同，重启后的 `Ans`；自动补括号和符号（2026-12-15 加入）：`Calculation::input` 是补上 `)` 的行，先补 `Ans` 再补 `)`，出错时的位置在补上的行里，多出的 `)` 报错，历史和重启后都是补上的行；`2π`、`Ans×2`、`√(16)` 按打的样子记进历史和存档；函数（2026-12-15 加入）：`func` 行的写法、次序和位置，文字里的制表符和符号原样往返，没有函数时文件和以前一样，函数里的名字不用有值；7 种损坏的 `func` 行和 `:recover` 留下的函数（同一个函数取第一行）；定义、改、删除都立刻保存，重启后恢复，用函数不改任何变量；只读或保存失败时知道哪些函数没有保存，改回存档里的样子就不算；损坏的存档里的函数等 `:recover`（本次运行的优先），`:reset` 只留本次运行的；`context()`（2026-12-16 加入）给出当前的角度模式、`Ans`、变量和函数；窗口（2026-12-17 加入）：`window` 行、6 种损坏、立刻保存、损坏的存档里的窗口照样使用 |
| [tests/line_editor_tests.cpp](../tests/line_editor_tests.cpp) | 行编辑中不用终端的部分（2026-12-08 加入）：按键的字节（方向键的各种写法、不认识的和太长的序列、单独的 Esc、Alt 加字母、残缺和不合法的 UTF-8）；字符的宽度和边界（组合符号、汉字、全角符号）；编辑时不会拆开 `π` 和汉字；Enter、Ctrl-C、Ctrl-D；↑ 能翻到的行（出错的行和命令也记；空行、Ctrl-C 放弃的行、超长的行、重复的行不记；1000 行的上限）；改了一半的旧行；1000 字节的上限和响铃。显示用模拟的终端屏幕（[tests/screen.hpp](../tests/screen.hpp)）检查：10 列窗口里的换行、汉字的换行、刚好写满一行、`^C`、一次粘贴好几行；还有一个不用终端的 U4.5（80 列，每按一次键都检查光标，并确认从不输出 `ESC [ 0`）；空行上打 `+ * / ^` 先插入 `Ans`（2026-12-10 加入）：`-` 不插入，行里有字（包括空格）或光标移到行首时不插入，删空以后又插入，回车和 ↑ 得到的是带 `Ans` 的行；空行上打出 `->` 时插入 `Ans`（2026-12-11 加入）：只打 `-` 不插入，`-2->A`、`--`、` ->` 和光标移到 `-` 前面时不插入，删空以后又插入，回车得到 `Ans->B`；空行上打 `>` 时插入 `Ans`（2026-12-12 加入）：接着打 `Frac` 得到 `Ans>Frac`，行里已经有字时 `>` 只是它自己；7 个符号（2026-12-15 加入，U13.4）：←、→、Backspace、Delete 每次跨过或删掉整个符号；空行上打 `×`、`÷`、`→`、`►` 先插入 `Ans`，`−` 不插入 |
| [tests/two_programs.cpp](../tests/two_programs.cpp) | 同时运行两个真实的 `calc`，模拟两个终端窗口：A 计算 `1+1` 后保持打开；B 打开同一份存档，计算 `2+2`，试 `:recover` 和 `:reset`，然后退出；A 计算 `3+3` 后退出。检查 `2+2` 要么还在文件里，要么 B 说了它没有保存；再检查 B 的警告和文件的内容；最后再启动一次 B，确认它恢复了 A 的记录，并且能正常保存。它用 `popen()` 让 A 一直运行，所以只能在 POSIX 系统上运行 |
| [tests/line_editing_test.cpp](../tests/line_editing_test.cpp) | 在伪终端（pty）里运行真实的 `calc`，像终端一样把按键的字节送进去，用同一个模拟的屏幕检查显示（2026-12-08 加入）：U4.1–U4.5（U4.4 还检查退出后终端的设置和启动前相同，再打 `abc` 终端会回显）；一次粘贴 70 行（341 字节，比一次读的 256 字节多），每一行都算出来；被 SIGTERM、SIGHUP 结束时终端的设置恢复，退出状态表明是同一个信号；`TERM=dumb` 时、输入来自管道时（U4.6）、输出到文件时没有行编辑，也没有控制字符；U8.5（2026-12-10 加入）：空行上打 `*` 马上显示 `Ans*`，打 `-` 仍是 `-`，↑ 调出 `Ans*2`；U9.5（2026-12-11 加入，第 10 次运行）：空行上打 `-` 仍是 `-`，接着打 `>` 马上显示 `Ans->`，`Ans->A` 存进 12，`A+1` 得 13，↑ 调出 `Ans->A`；第 11 次运行（2026-12-12 加入）：空行上打 `>` 马上显示 `Ans>`，`Ans>Frac` 得 `3/4`，`Ans*8` 得 6，↑ 两次调出 `Ans>Frac`；第 12 次运行（2026-12-15 加入，U13.3、U13.4）：打 `2π`、`√(16)`、`9÷3` 得出结果，← 跨过整个 `π`，Backspace 删掉整个 `π`，空行上打 `×` 马上显示 `Ans×`。第 13 步起 U4.2 改用 `2*(3+`：`2*(3+4` 会自动补上 `)`，不再是错误。只能在 POSIX 系统上运行 |
| [tests/transcripts/](../tests/transcripts/) 和 [tests/transcript_test.cpp](../tests/transcript_test.cpp) | transcript 测试（2026-12-08 加入）：每个文件是一段终端记录，写着几条命令和终端会显示的全部内容；`transcript_test` 在一个空文件夹里运行这些命令（`calc` 带 `--echo`），逐字比对。首个闭环的手动检查 L1–L12、U1.1、第 2 步的 U2.1–U2.4（读版本 1 的存档、截断的存档不被改动、`:recover` 留下完整的行、改了一个数字的行被校验和发现）和第 3 步的 U3.2–U3.4（在别的文件夹运行用的是同一份存档；`--session` 仍然能换文件；旧的 `calc-session.txt` 不被搬走，按 README 的两条命令能移过去）、第 4 步的 U4.6（输入来自管道时和以前一样）、第 5 步的 U5.1、U5.3–U5.5（乘方的结合性，负底数，`0` 的负数次幂、`0^0`、溢出和下溢，重启后恢复含 `^` 的算式）、第 6 步的 U6.1、U6.3–U6.5（函数和常数的值，定义域和参数的错误，名字和参数个数的错误，负底数的错误里的提示）、第 7 步的 U7.1–U7.3、U7.5 以及 U7.4 的本程序部分（默认是 RAD，DEG 下的准确值，定义域错误，π 的倍数，模式的保存和恢复）、第 8 步的 U8.1、U8.3、U8.4（`Ans` 和以运算符开头的行，重启后的 `Ans`，新会话里的 `Ans` 和 `ans` 的提示）、第 9 步的 U9.1–U9.3、U9.5（变量和 `:vars`，存储的各种错误，存档里的变量行和重启后的变量，以 `->` 开头的行）、第 10 步的 U10.1、U10.3、U10.4（显示模式和舍入，`:history`、`:vars` 按模式显示而完整的值不丢，显示模式的保存和恢复）、第 11 步的 U11.1、U11.3 以及 U11.2 的本程序部分（分数和写错的 `>Frac`，上限和找不到时的小数，`Ans` 和存档里仍是完整的数）、第 12 步的 U12.2、U12.3（省略的 `*` 和 TI-84 一样从左往右算；R4 仍然优先，`2 3`、`A2` 报错）和第 13 步的 U13.1、U13.3、U13.5（自动补括号和不补的情况；7 个符号的值、错误和 `:history`；其他字符的错误和按列对齐的标记）、第 14 步的 U14.1（和 TI-84 对照的 116 条算式里本程序的结果）和 U14.2（同学试用的 7 件事，各用一种做法做出来）、第 15 步的 U15.1–U15.3（函数的定义、使用、删除和 `:funcs`；写错的定义、循环引用和函数里的错误；重启后的函数）和 U15.4（和 TI-84 对照的算式里本程序的结果）、第 16 步的 U16.1–U16.3（数值表；出错的格子和有错的函数；x 的值和写错的命令）和 U16.4（和 TI-84 的 TABLE 对照时本程序的表格）、第 17 步的 U17.1（图里的坐标）、U17.3（窗口）、U17.4（断开的曲线）和 U17.5（存成文件）都写成了这种测试，格式见 `docs/tests.md` |
| [tests/cli_smoke.cmake](../tests/cli_smoke.cmake) | 启动真实的 `calc` 程序：用管道输入一组算式，检查输出和退出码；检查存档的内容（版本 2，带校验和），再启动一次检查 `:history`；损坏的存档（版本 1）在运行后一字不差，`:recover` 后备份和原文件相同、新存档是版本 2，再启动时恢复；`--session` 指向文件夹时，文件夹里的文件不变，旁边没有 `.damaged-1` 和 `.lock`；默认存档在 `HOME` 下的 `.local/share/calc/session.txt`，当前文件夹里没有 `calc-session.txt`；设置了 `XDG_DATA_HOME` 时存档在它下面；没有 `HOME` 时以状态 2 退出，`--session` 照样能用；存档的文件夹建不成时说明原因，只计算、不保存 |

用到真实文件的测试，都在系统临时目录里建一个新文件夹（[tests/test_files.hpp](../tests/test_files.hpp) 的 `TempDir`），测试结束时删掉；`cli_smoke`、`two_programs` 和 `line_editing` 分别在 `build/<预设>/tests/cli_smoke/`、`build/<预设>/tests/two_programs/` 和 `build/<预设>/tests/line_editing/` 里运行，每个 transcript 测试在 `build/<预设>/tests/transcripts/<文件名>/` 里运行。transcript 测试、`cli_smoke` 和 `line_editing` 把 `HOME` 设成它们自己的文件夹，并清除 `XDG_DATA_HOME`；`two_programs` 和单元测试总是指定存档的路径。所以没有一个测试会读写你真正的存档。

CTest 里的测试：`unit_tests.equations`、`unit_tests.integrals`、`unit_tests.keys`、`unit_tests.typing`、`unit_tests.fits`、`unit_tests.tables`、`unit_tests.systems`、`unit_tests.sheets`、`unit_tests.others`（Catch2 测试程序的九部分，能同时跑；2026-12-24 以前是一个 `unit_tests`）、`two_programs`、`line_editing`、`cli_smoke`，以及每个 transcript 文件一个测试（`transcript.<文件名>`）。没有用 Catch2 的 `catch_discover_tests` 把每个测试用例单独登记，原因见 §6。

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

2026-12-11 加入变量之后，做了十七次故意改坏的检查（CTest 一共 45 个测试）：(1) Lexer 不认 `->`：`unit_tests`、`line_editing` 和 4 个 transcript（U9.1–U9.3、U9.5）失败；(2) 以 `->` 开头的行不补 `Ans`：`unit_tests`、`line_editing` 和 U9.5 失败；(3) 内置名字也能存进值：`unit_tests` 和 U9.2 失败；(4) `->A` 后面还可以有别的东西：`unit_tests` 和 U9.2 失败；(5) 每个字母都当作有值：`unit_tests` 和 U9.2 失败；(6) 变量的值总是 0：`unit_tests`、`line_editing` 和 U9.1–U9.3、U9.5 失败；(7) 不提示大小写相反的变量：`unit_tests` 和 U9.2 失败；(8) `Session` 从不存进变量：`unit_tests`、`line_editing` 和 U9.1–U9.3、U9.5 失败；(9) 不写 `var` 行：`unit_tests` 和 U9.3 失败；(10) 同一个字母的第二个 `var` 行悄悄覆盖第一个：`unit_tests` 失败；(11) 存档里的 `e` 当作变量：`unit_tests` 失败；(12) 损坏的存档里的变量马上就用：`unit_tests` 失败；(13) `:recover` 时存档里的值优先：`unit_tests` 失败；(14) `:vars` 显示完整的值，不是 10 位：U9.1、U9.3 的 transcript 失败；(15) 启动时的提示不数变量：`unit_tests` 和 U9.3 失败；(16) 行编辑不在 `->` 前插入 `Ans`：`unit_tests` 和 `line_editing` 失败；(17) 光标不在 `-` 后面时也插入：`unit_tests` 失败。每次改回后全部通过，改过的源文件和改之前逐字节相同。

2026-12-11 加入显示模式之后，做了二十次故意改坏的检查（CTest 一共 48 个测试），每一次都有测试失败：(1) 正好一半时不进一：`unit_tests` 和 2 个 transcript（U6.1、U10.1）失败；(2) 按二进制的值舍入（让 `to_chars` 写出 20 位小数）：`unit_tests` 和 U10.1 的 transcript 失败；(3) NORMAL FIX 不限 10 位；(4) NORMAL 按舍入以前的指数决定用不用科学计数法；(5) NORMAL FIX 不管进位；(6) ENG 的指数在 1 以下算错；(7) ENG FIX 不管进位；(8) 舍入成 0 的负数仍带负号；(9) 不写 `notation` 行；(10) 存档里的 `decimals 9` 算作损坏；(11) 同一项设置的第二行不算问题；(12) 损坏的存档不用显示模式；(13) 改了显示模式不立刻保存；(14) 保存以后仍算没有保存；(15) 结果不按显示模式；(16) `:history` 不按显示模式；(17) `:vars` 不按显示模式；(18) `:mode fix 10` 当成 FIX 1；(19) 启动时不说显示模式；(20) 退出时的 `Not saved` 不提显示模式。其中 (4)、(5)、(7) 和 (10)–(12)、(20) 只有 `unit_tests` 失败，其余的还有 1–3 个 transcript 失败。改回后全部通过。

2026-12-12 加入 `>Frac` 之后，做了二十一次故意改坏的检查（CTest 一共 51 个测试），每一次都有测试失败：(1) 误差改回 10⁻¹²；(2) 分子可到 10 位；(3) 分母可到 5 位；(4) 分母的上限差一（`>=`）；(5) 分子的上限差一；(6) 分子、分母都超过上限才算超过；(7) 误差不乘结果，变成绝对误差；(8) 丢掉负号；(9) 整数也写 `/1`；(10) `:history` 的判断不去掉末尾的空格；(11) 以 `>` 开头的行不补 `Ans`；(12) `>frac` 没有大小写的提示；(13) 解析器不记下 `>Frac`；(14) `->A` 后面不能跟 `>Frac`；(15) `>Frac` 后面还有东西时没有专门的错误信息；(16) 括号里的 `>Frac` 没有专门的错误信息；(17) `evaluate_line()` 丢掉标记；(18) `Session` 丢掉标记；(19) 结果不管 `>Frac`；(20) `:history` 不管 `>Frac`；(21) 找不到分数时不按显示模式。其中 (5) 和 (10) 只有 `unit_tests` 失败，其余的还有 `line_editing` 或 1–3 个 transcript 失败。改回后全部通过。

2026-12-15 加入自动补括号和 Unicode 符号之后，做了十七次故意改坏的检查（CTest 一共 56 个测试），每一次都有测试失败：(1) 不补括号；(2) `)` 补在行尾，`->` 后面也补；(3) `->` 后面有括号时也补；(4) `Session` 不补括号；(5) `×`、`÷`、`−` 都当作 `/`；(6) 符号的记号只占 1 个字节；(7) 错误标记标出连续的非 ASCII 字节；(8) 全角字符的提示差一；(9) `2e−3` 没有提示；(10) 单独的 `►` 当作 `►Frac`；(11) 以符号开头的行不补 `Ans`；(12) 以任何符号开头的行都补 `Ans`；(13) `π`、`√` 不当作 `pi`、`sqrt`；(14) 错误标记前面按字节数空格；(15) 宽的字符只画一个 `^`；(16) `:history` 只认 `>Frac`；(17) 错误信息里把 `→` 写成 `->`。其中 (7)、(9)、(10) 只有 `unit_tests` 失败，其余的还有 `line_editing` 或 1–3 个 transcript 失败。改回后全部通过。

2026-12-15 加入函数之后，做了四十二次故意改坏的检查（CTest 一共 62 个测试），这次在仓库的一份副本里做，不动工作中的文件。每一次都有测试失败：(1) `Y12` 读成 `Y1` 和 `2`；(2) `y1` 不算函数名；(3) 函数里的 `X` 不算自变量；(4) 解析时不查函数有没有定义；(5) 函数里单独的 `E` 当作写错的 `e`；(6) 函数里每个字母都算有定义；(7) 函数里的 `->`、`>Frac` 没有专门的错误信息；(8) `5->Y1` 也没有；(9) `Y12=x` 定义 Y1；(10) `=` 后面的文字留着末尾的空格；(11) 文字的位置从 `=` 后面马上算起，不管空格；(12) `x` 取最外面那个函数的值；(13) 不查循环引用；(14) `Y1(Y1(3))` 也算循环；(15) 循环引用的经过倒着写；(16) 用函数的次数差一；(17) 层数的上限放宽到 10 倍；(18) 超过上限的错误标在函数里；(19) 报最外面的函数；(20) 不查函数文字的长度；(21) `Note:` 里同一个名字列几次；(22) `Note:` 不看参数里的名字；(23) `Y0` 排在最前面；(24) `calculate()` 不带函数表；(25) 定义不立刻保存；(26) 删除不立刻保存；(27) 改了的函数不算没有保存；(28) 保存以后仍算没有保存；(29) `:recover` 时存档里的函数优先；(30) `:reset` 丢掉本次运行的函数；(31) 损坏的存档里的函数马上就用；(32) 不写 `func` 行；(33) 同一个函数的第二行 `func` 悄悄覆盖第一行；(34) `func` 行里的 `Y1`、`10` 也算函数名；(35) 除以零时不显示函数的定义；(36) 错误信息里的 x 按 FIX 舍入；(37) 定义里的错误标记没有移到 `=` 后面；(38) 定义里不补 `)`；(39) 不列出没有值的名字；(40) 启动时不数函数；(41) 启动时不提 `:funcs`；(42) 退出时不说没有保存的函数。其中 (5)、(6)、(10)、(11)、(16)–(18)、(20)–(22)、(27)、(29)–(31)、(33)、(34)、(36)、(42) 只有 `unit_tests` 失败，其余的还有 1–4 个 transcript 失败，(32) 还有 `cli_smoke`。第一遍运行时电脑睡眠了五次（`pmset -g log` 的记录和用时很长的五次检查一一对上），其中三次有别的测试超时；醒着时把这五次重做了一遍，没有超时，失败的就是上面说的测试。

2026-12-15 加入 `:help` 行宽的测试之后，用改之前的 `:help` 文本运行，正好是太宽的 4 行（81–89 列）失败；改回新的文本后通过。

2026-12-16 加入数值表之后，在一份副本里做了四十一次故意改坏的检查（CTest 一共 66 个测试）：(1)–(3) 不找小数、不找分数、不找 π 的分数；(4) 步长不按方向改正负；(5) 差一点点到终点时不算到了；(6)、(7) 最后一个、第一个 x 不用打的数；(8) 允许 1001 行；(9) 允许无穷大的 x；(10) 默认 12 行；(11) 多出一行超过终点的；(12)–(14) 没有值的名字、循环引用、超过上限算在每一格上；(15) 有错的函数留着前面几格；(16) 整张表的上限差一；(17) 用函数的次数不累加；(18) 表格里的 `Ans` 总是 0；(19) `total` 里的 `to` 当作关键词；(20) 函数名之间不能用逗号；(21) 写两次的函数有两列；(22) 写两个 `from` 时用后一个；(23) 不管少写的数；(24) 写错的数的标记没有移到命令里的位置；(25) 标记超出那个数；(26) 不补 `)`；(27)、(28) 不管 `->`、`>Frac`；(29) 小数点不对齐；(30) 不看 `e`；(31) `ERROR` 也参加对齐；(32) x 按 FIX 舍入；(33) 函数的值总按 FLOAT；(34) 最宽 82 列；(35) 两张表之间没有空行；(36) 行末留着空格；(37) 每个出错的格子一行原因；(38) 不说还有几个；(39) 不说有错的函数；(40) 算得太多时不说是哪个函数；(41) 不管没有定义的函数。第一遍 (25) 和 (34) 没有测试失败：标记和宽度的边界没有测到，补了两个测试以后也失败了。别的每一次都有 `unit_tests` 失败，其中 18 次还有 transcript 失败（大多是 1–4 个；(18) 有 12 个，还有 `line_editing`）。

2026-12-17 加入图像之后，在一份副本里做了六十一次故意改坏的检查（CTest 一共 70 个测试；副本运行时用一个什么也不做的程序代替 `open`）：(1)、(2) 图的 x 直接算、两端不用打的数；(3)–(6) 窗口的四种检查各去掉一种；(7)–(13) 曲线：不画孤立的点、多一个点、不在下边裁剪、把窗口上面的部分画在边上、求交点时不先除以 2、每条线段单独一段、最大值取最后一个；(14)–(30) 图片：上下颠倒、不换掉 `<`、留着制表符、负号用 `-`、网格用 1、3、5，很长的数互相重叠、左边或右边不留地方、图例不换行、定义不截断、Y9 和 Y0 不用虚线、颜色错一位、总是画 y 轴、孤立的点画成线、名字重叠、名字跑出图外、图例里有出错的函数；(31)–(33) 网页：数总是一样、每次都打开、不建文件夹；(34)–(48) 命令：不认行末的 `as`、把 `has` 里的 `as` 当作 `as`、引号算进文件名、不认 `~`、不加 `.svg`、什么扩展名都行、覆盖别人的文件、不能覆盖自己的图、水平线没有建议的窗口、建议的窗口不取整、不说看不到的函数、不说出错的函数、`:window` 不认逗号、什么数都行、没有图时也能 `:open`；(49)–(56) 存档：不写 `window` 行、默认窗口也写、不检查四个数、两行时用后一行、不立刻保存、保存以后仍算没有保存、损坏的存档里的窗口不用、退出时不提；(57)–(61) `open` 打印的东西跑到屏幕上、一直等它、不管它失败、没有终端也打开、没有放图的文件夹。第一遍 (13) 没有测试失败：测试里的抛物线最后一个值正好最大。补了一个最大值在中间的函数以后也失败了。别的每一次都有测试失败：(57)–(59) 只有 `line_editing`，(60) 只有 4 个 transcript，其他的都有 `unit_tests` 或 transcript。

## 6. 已知限制和未验证事项

- **Linux 和 GCC 没有在本机验证**：只由 CI 验证。2026-12-04，提交 a856d67 在 Ubuntu（GCC 15.2.0）上的构建和测试、ASan + UBSan 测试都通过 [已验证，CI 日志]。
- **本机 ASan**（2026-12-07 已解决）：安装 Command Line Tools 27.2（Apple clang 21）之后，`asan` 预设从零配置、构建，3 个测试全部通过 [已验证]。以前的情况：用 `asan` 预设（Apple clang 17）构建成功；直接运行 `build/asan/tests/calc_tests`，限时 30 秒，被强制结束，没有任何输出。这和 01 文档 §1 的观察一致，原因未确定。加入存档功能后，又运行了 ASan 版的 `calc` 程序本身（输入 `1+2*3`，限时 20 秒），同样没有任何输出，被强制结束（退出码 142），所以问题不只出在 Catch2 测试程序上。最初用 `catch_discover_tests` 时，构建过程会运行这个 ASan 测试程序来列出测试用例，它同样不结束，导致构建卡住（240 秒后被强制停止）；所以改成把整个测试程序登记为一个 CTest 测试，这样构建不再运行它，`ctest` 也有 120 秒的时间限制。
- 计算结果下溢时可能得到次正规数（01 文档 N5），它的精度不到 10 位。第 10 步起显示的是能还原它的最短的十进制数，不会显示出它没有的位数：`1e-300*1e-20` 显示 `1e-320`，它的精确值是 9.99988867…e-321 [已验证]；第 10 步以前显示 `9.999888672e-321`，后面几位没有意义。
- `^`、`exp`、`ln`、`log`、结果不是整数的 `root` 和三角函数（DEG 下是规约以后的那一步）都由 C 标准库计算。C++ 标准不要求它们给出最接近真值的 `double`，所以同一个计算在 macOS 和 Linux 上的结果可能差最后一位二进制 [公认]。显示只有 10 位有效数字，一般看不出这个差别 [估计]。`root(x, n)` 只在结果恰好是整数时修正 `pow` 的误差（§4.5）。
- 和 TI-84 Plus CE 有意的不同 [已验证，U5.2、U5.3：你 2026-12-09 在真机上测的]：`2^3^2` 本程序得 512（数学惯例，05 文档决定 4），TI-84 在 Classic 模式下从左往右算，得 64（MathPrint 模式下同样的按键得 512）；`(-8)^(1/3)` 本程序报定义域错误（N7），TI-84 得 −2。
- `2exp(1)` 是错误（R4：`2e` 是不完整的指数），省略的 `*` 帮不上忙；第 12 步起错误信息提示写 `2*exp(...)`。有空格的 `2 exp(1)` 和 `2 e` 都是乘法：`e` 不再紧跟在数字后面。
- `1/2pi` 是 π/2，不是 1/(2π)：省略的 `*` 和 `/` 同级，从左往右（R9，和 TI-84 一样）。要 1/(2π) 写 `1/(2pi)`。
- 和 TI-84 的全部 15 处不同和各自的理由，在 `docs/tests.md` 的对照表里（U14.1，2026-12-15）。对照是在 TIHub 的 TI-84 Plus CE 模拟器上做的；除了乘方（U5.2、U5.3），没有在真机上核对过。这一节只列其中几条。
- 和 TI-84 有意的不同：`A2`（名字后面接数字）报错，提示写 `*`；TI-84 把它当作 `A*2` [已验证，模拟器，U14.1]。隐式乘法的优先级和 TI-84 一样 [已验证，模拟器，U12.1]。
- 和 TI-84 有意的不同：一行里单独的 `Y1` 报错（你选的 C1）；TI-84 用上次存进 X 的值去算，得到的数看不出是哪个 x 的 [已验证，模拟器，U15.4]。函数对照的其他 16 行都和 TI-84 一样，表在 `docs/tests.md` 的 Functions on a TI-84 一节。
- 函数只有一个自变量 `x`，最多 10 个。函数里的 `x` 和 `X` 都是自变量，所以函数里用不到叫 `x` 或 `X` 的变量 [已验证，单元测试]，TI-84 也一样 [已验证，模拟器，U15.4]。函数里不能写 `->` 和 `>Frac`。没有一次删掉全部函数的命令，要一个一个地用 `Y1=` 删除。
- 数值表（§4.20）有这些限制：步长是 `sqrt(2)` 这类数时，x 用起点 + 行号 × 步长算，有舍入误差；x 最多显示 10 位，步长不到起点的 10⁻¹⁰ 时，几行的 x 看起来一样；1000 行会一次全部打印出来，开头滚出屏幕；没有 TI-84 的 Ask 方式（自己一个一个地打 x），要看一个 x 的值就打 `Y1(3)`。
- 图像（§4.21）的第一版有这些限制：
  - `tan(x)` 从上面跳到下面时，画成一条竖线，这条线本来不存在；TI-84 默认没有 [已验证，模拟器，U17.2]。定义域的边界不在 601 个 x 上时，曲线差不到一个像素，例如 `sqrt(x-0.01)` 从 0.033 开始。第 18 步解决这两条。
  - 变化太快的函数画不准：`sin(1/x)` 在 0 附近、`sin(300x)` 这样一个像素里就来回好几次的函数，图上看到的不是真的形状。
  - calc 不知道网页是不是还开着。关掉以后要打 `:open`；每次重新启动 calc，第一次 `:graph` 会再打开一个标签页。两个 calc 同时画图时，网页显示后画的那一张。
  - 网页在 Chrome 和 Safari 的内核里试过 [已验证，2026-12-17，没有显示窗口]，没有在别的浏览器里试过。Linux 上用 `xdg-open` 打开，只用一个代替它的程序试过（CI），没有在 Linux 的桌面上试过。
- 和 TI-84 有意的不同：图是正方形，TI-84 的屏幕是长方形；`1/x` 一直画到窗口的边，TI-84 停在离边还有一段的地方 [已验证，模拟器，U17.2]。
- 和 TI-84 有意的不同：一个函数循环引用时，别的函数照样有列；TI-84 报 `ERROR: ILLEGAL NEST`，不显示表格 [已验证，模拟器，U16.4]。
- 第 12 步有了隐式乘法以后，连在一起的名字相乘，所以加入新的多字母内置名字可能改变已有输入的意思：例如假如以后加入一个叫 `ab` 的函数或常数，`ab` 就不再是 `a*b` [按代码推断]。以函数名开头的新名字不会，例如双曲函数 `cosh`：现在 `cosh(1)` 是 `cos` 后面缺 `(`，本来就是错误。一个字母的新内置名字（例如以后复数要用的 `i`）会占掉一个变量名：用到 `i` 的算式意思变了，存过 `i` 的存档会被当作损坏 [按代码推断]。第 15 步起还有一点：函数的文字每次启动都重新解析，所以新名字也会改变已经保存的函数的意思，`Y1=i*x` 里的 `i` 就不再是变量 [按代码推断]。加新名字时要检查这三点。
- RAD 下“当作 π 的倍数”（N15）只到 10⁶：再大的 π 的倍数照实显示误差，例如 `sin(318310*pi)` 得 −8.258773996e-11（§4.13）。反过来，10⁶ 以内一个不是 π 的倍数的数，如果碰巧离某个倍数不到一个间隔，也会被当作 0。整数、一位和两位小数都检查过，没有这样的数 [已验证]；其他的数没有逐个查，对任何一个数，碰上的可能都不到 10⁻¹⁰ [估计：按间隔和 π 的比算]。
- DEG 下的反三角函数只有表里的输入得到准确的度数（§4.13），其他的由弧度乘 `180/pi`，最后一两位二进制可能有误差，显示的 10 位里一般看不出来 [估计]。
- 和 TI-84 有意的不同：一行开头的 `-` 是负号（S2），不补 `Ans`；TI-84 的减号键在空行上会补 `Ans` [已验证，模拟器，U8.2]。
- 和 TI-84 有意的不同：没有存过值的变量报未定义（R11）；TI-84 把它当作 0 [已验证，模拟器，U9.4]。
- 和 TI-84 有意的不同：NORMAL 下改用科学计数法的界限是 0.0001，和第 10 步以前一样；TI-84 是 0.001 [已验证，模拟器，U10.2]。
- 变量不能删除（第 9 步没有做，以后可以加一个命令，例如 `:delvar A`），只能存进别的值。
- 在终端里，行里只有空格、或者把光标移到行首再打运算符时，不会显示 `Ans`，但计算时照样补上（01 文档 §3.8）：屏幕上是 `*2`，`:history` 里是 `Ans*2`。`->` 也一样：行里只有一个 `-`、光标在它后面时打 `>`，才显示 `Ans->`；先打空格再打 `->A`，屏幕上是 ` ->A`，`:history` 里是 `Ans->A`（REPL 计算以前去掉了首尾的空白）[已验证]。
- 补上的 `Ans` 也算在 1000 字节里（01 文档 §3.6）：从文件或管道读入一行 998–1000 字节、以运算符开头的算式，报的长度是补上以后的，比读入的多 3，例如读入 1000 字节报 1003 [已验证，单元测试]。在终端里，`Ans` 插入时就算在这一行里，没有这个差别。
- 补上的 `)` 也算在 1000 字节里（第 13 步起）：一行 999 字节、缺两个 `)` 时，补上以后是 1001 字节，报 `Input is too long: 1001 characters` [已验证，单元测试]。`)` 在回车计算时才补，所以在终端里也是这样。
- 本次运行打的行，↑ 调出的是打的样子（`2*(3+4`、`*2`）；重启以后从存档恢复的是补全以后的样子（`2*(3+4)`、`Ans*2`）。回车计算的结果一样。
- `cosh(1)` 报 `Missing '(' after cos`：按 R6 它被切成 `cos` 和 `h`。`arcsin(1)` 报 `Unknown name 'arc'`。以后加入双曲函数时，`cosh` 比 `cos` 长，会自动成为一个名字。
- 存档里有 `mode` 行（用过 DEG）时，第 7 步以前的 calc 会把它当作损坏：不认识 `mode` 这个类型（见下面“以后的版本加入新的行类型”一条）。只用 RAD 的存档没有这一行，不受影响 [按提交 5cfaa9e 的代码推断，没有用旧程序试过]。用 `cmake --install` 装过旧版本的话，重新装一次就不会这样。存档里有 `var` 行（存过变量）时，第 9 步以前的 calc 同样会把它当作损坏 [按代码推断，没有用旧程序试过]；没有存过变量的存档不受影响。
- 存档里有 `notation` 或 `decimals` 行（用过 SCI、ENG 或 FIX）时，第 10 步以前的 calc 会把它当作损坏：它只认识 `angle` 这一项设置，报 `unknown mode 'notation'` [按提交 4d0fea2 的代码推断，没有运行旧版本]。只用 NORMAL FLOAT 的存档没有这两行，不受影响。
- 以 `>Frac` 结尾的计算照常保存，存档的格式没有变。第 10 步的 calc（提交 3f64133）能读这样的存档，`:history` 显示小数，例如 `0.75>Frac = 0.75`；但它不认识 `>Frac`，在它里面再算这样的行会报错 [已验证，2026-12-12 构建并运行了 3f64133]。
- 省略了 `*` 的计算（第 12 步起）照常保存，存档的格式没有变。第 11 步的 calc（提交 7d24b96）能读这样的存档，`:history` 照常显示，例如 `2pi = 6.283185307`，`Ans` 和变量也都恢复；但在它里面再算 `2pi` 会报缺少运算符 [已验证，2026-12-14 构建并运行了 7d24b96]。
- 补了括号、用了符号的计算（第 13 步起）照常保存，存档的格式没有变。第 12 步的 calc（提交 7d6635c）能读这样的存档：`2π`、`2*(3+4)`、`Ans×2`、`5→A` 这些行照常恢复，`:history` 照常显示，`Ans` 和变量也对；`0.75►Frac` 显示小数 0.75，因为它只认 `>Frac`。它在这份存档上再算一行并保存以后，第 13 步的 calc 读回来 7 条都在 [已验证，2026-12-15 构建并运行了 7d6635c]。但在它里面再算 `2π` 会报错。
- 存档里有 `window` 行（改过图的窗口）时，第 17 步以前的 calc 会把它当作损坏。上一个版本（提交 fc686ea）报 `line 2: unknown line type 'window'`，原文件不动；在它里面 `:recover` 以后，计算、变量和函数都在，窗口只留在 `.damaged-1` 备份里，备份和原来的文件一字不差 [已验证，2026-12-17 用装好的旧版试过]。没有改过窗口的存档不受影响。
- 存档里有 `func` 行（定义过函数）时，第 15 步以前的 calc 会把它当作损坏。上一个版本（提交 3412be2）报 `line 2: unknown line type 'func'`，原文件不动；在它里面 `:recover` 以后，计算都在，函数只留在 `.damaged-1` 备份里，备份和原来的文件一字不差 [已验证，2026-12-15 构建并运行了 3412be2]。没有定义过函数的存档不受影响。用 `cmake --install` 装过旧版本的话，重新装一次就不会这样。
- 分子超过 6 位的分数显示成小数，例如 `1000000/3>Frac` 显示 `333333.3333`；相差很大的两个数相减、丢掉了几位数字的结果也是，例如 `1/3+100-100>Frac` 显示 `0.3333333333`（02 文档 D19 的 B1）。分子和分母的上限都和 TI-84 一样；`1/3+100-100►Frac` 在 TI-84 上得 1/3，这一点有意不同 [已验证，模拟器，U11.2、U14.1]。
- 没有 `►Dec`：结果本来就显示成小数。`►Frac` 第 13 步起可以直接打 `►`，也可以写作 `>Frac`。
- 除了 ASCII 只多接受 7 个符号（01 文档 R1）：`²`、`³`、`–`（短横线）、`·` 都报错；`√` 后面要有 `(`；TI-84 的 `³√(`、`ˣ√` 也不接受，写成 `cbrt(x)`、`root(x, n)`。
- `:help` 里写的 Mac 按键（Option-P 打 `π`、Option-V 打 `√`、Option-/ 打 `÷`）是 ABC 和美国键盘布局的 [公认]；别的键盘布局下，或者开着中文输入法时，可能不一样 [待核实，05 文档 U13.3]。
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
  - 字符的宽度用简化的表：一部分 emoji 和“宽度不定”的字符（例如 `·`），在不同的终端里宽度不同，可能和 calc 算的不一样，这时光标会错位。只涉及非 ASCII 字符；第 13 步起其中 7 个符号可以计算（R1），它们的宽度见下面“错误标记”一条。
  - macOS 的“终端”App 里，Home、End 可能被用来滚动窗口，不发给程序；这时用 Ctrl-A、Ctrl-E [待核实：U4.7 没有说明用的是哪个终端]。
  - 不支持 Ctrl-Z（把程序挂到后台）：原始模式里它只是一个被忽略的键。
  - `line_editing` 测试只在 macOS 上运行过；Linux 上由 CI 运行。
- 第 13 步起错误标记 `^` 按列对齐（§4.7 的 `error_marker()`），以前按字节，`π`、汉字后面的 `^` 偏右。`Input is too long: N characters` 的 N 仍然是字节数，`π` 算 2（01 文档 §3.6）。`π √ × ÷ − → ►` 在 Unicode 里的宽度“不明确”（East Asian Width 是 A）：calc 把它们算作 1 列；终端设置成把这类字符显示成 2 列时（有的中文、日文环境这样设置），光标和错误标记会差一列 [按代码推断，没有在这样设置的终端里试过]。
