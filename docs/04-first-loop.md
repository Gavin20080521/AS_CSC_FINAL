# 04 · 首个闭环：设计与关键代码

> 状态：v0.1 · 2026-12-03
> 规则编号（R1–R9、S1–S5、N1–N6）见 [01 文档 §3](01-requirements.md#3-需求里没写但必须先定下来的事)；模块划分见 [02 文档 §2](02-architecture.md#2-首个闭环的模块)。
>
> **修订记录**
> - 2026-12-03 v0.1：计算部分（输入 → 求值或报错 → 继续）。保存与恢复在下一个提交加入。

## 1. 这一部分做了什么

一条从输入到结果的路径：

1. 读入一行 ASCII 算式；数字可以用科学计数法；
2. 支持 `+ - * /`、括号、优先级、一元负号；
3. 必须消费完整个输入；
4. 求值成功就显示结果，失败就给出明确的错误，并标出位置；
5. 出错之后继续接受下一条输入；
6. 超长输入、过深的嵌套、过长的运算链都受到限制。

它只是课程产品的基础，**不等于完成了 W1–W5 中的任何一条**。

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
- [number.cpp:31](../libs/expr/src/number.cpp#L31) `format_exact()` 和 [number.cpp:41](../libs/expr/src/number.cpp#L41) `parse_exact()`：给程序存档用的。`std::to_chars` 写出能精确还原的最短文本，读回来得到完全相同的 `double`。测试覆盖了 `0.1+0.2`、`1/3`、最大值、最小值和次正规数。下一个提交的存档功能会用到它们。

### 4.7 REPL

- [repl.cpp:53](../apps/cli/repl.cpp#L53) `read_line()`：一个字符一个字符地读，最多保存 1000 字节，超出的部分只计数。这样即使有人粘贴一行几百万字符的文本，内存占用也有上限。行尾的 `\r` 会被去掉。
- [repl.cpp:97](../apps/cli/repl.cpp#L97)：先检查长度。超长的行没有被完整保存，所以只报告长度，不回显内容。
- [repl.cpp:113](../apps/cli/repl.cpp#L113)：出错时打印错误和标记，然后循环继续读下一行。这就是“出错后继续接受输入”。
- [repl.cpp:73](../apps/cli/repl.cpp#L73) `error_marker()`：在错误位置下方画 `^`。前面的制表符原样复制，这样在终端里能对齐。

## 5. 测试

| 测试 | 内容 |
|---|---|
| [tests/expr_tests.cpp](../tests/expr_tests.cpp) | R1–R5、R9、S1–S5、N2–N6 的每一条规则；三个上限的边界值；显示格式；精确格式的往返 |
| [tests/repl_tests.cpp](../tests/repl_tests.cpp) | 出错后继续、命令、空行、超长行、`read_line` 的边界、错误标记的对齐 |
| [tests/cli_smoke.cmake](../tests/cli_smoke.cmake) | 启动真实的 `calc` 程序，用管道输入一组算式，检查输出和退出码 |

CTest 里一共两个测试：`unit_tests`（整个 Catch2 测试程序）和 `cli_smoke`。没有用 Catch2 的 `catch_discover_tests` 把每个测试用例单独登记，原因见 §6。

为了确认测试真的会失败，2026-12-03 临时把 `* /` 的绑定力改成和 `+ -` 一样，重新构建后有 4 个测试失败，改回后全部通过。

## 6. 已知限制和未验证事项

- **Linux 和 GCC 没有在本机验证**：CI 配置了 Ubuntu 上的构建和测试，但要在 GitHub 上看到它运行成功才算数。
- **本机 ASan**：用本项目的 `asan` 预设（Apple clang 17）构建成功；直接运行 `build/asan/tests/calc_tests`，限时 30 秒，被强制结束，没有任何输出。这和 01 文档 §1 的观察一致，原因未确定。最初用 `catch_discover_tests` 时，构建过程会运行这个 ASan 测试程序来列出测试用例，它同样不结束，导致构建卡住（240 秒后被强制停止）；所以改成把整个测试程序登记为一个 CTest 测试，这样构建不再运行它，`ctest` 也有 120 秒的时间限制。
- 计算结果下溢时可能得到次正规数，显示的 10 位数字可能超过它实际的精度（01 文档 N5）。
- 错误信息是英文的。
