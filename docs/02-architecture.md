# 02 · 软件架构与技术选型

> 状态：v0.10 · 2026-12-08
> 标签（[已验证] / [公认] / [待核实] / [估计]）和阶段名（首个闭环、阶段 1–8）的含义见 [01 文档 §0](01-requirements.md#0-信息可信度标注)。
>
> **修订记录**
> - 2026-12-08 v0.10：新增 D16“默认存档的位置：每个用户一份”；D7 加入安装规则；§2 的 `calc_repl` 和 `calc` 相应更新（05 文档第 3 步）。
> - 2026-12-08 v0.9：D14 改为存档格式版本 2：每一行先写类型，末尾是这一行的 CRC-32 校验和；读取时不再重新计算；仍能读版本 1（05 文档第 2 步）。
> - 2026-12-08 v0.8：D8 的程序级测试加入 transcript 测试，能自动检查的验收都写成这种测试；人工验收改为只做需要人的检查（05 文档 v0.2）。§6 的 `tests/` 相应更新。
> - 2026-12-07 v0.7：本机安装 Command Line Tools 27.2 之后，编译器是 Apple clang 21，本机 ASan 也能用了（D1、D8）。
> - 2026-12-07 v0.6：D14 加入：存档的位置不是普通文件时，不当作损坏的存档，也不碰它（04 文档 §3.6）。
> - 2026-12-07 v0.5：记录 CI 的实际结果：提交 a856d67 在 2026-12-04 的三个 CI 任务都通过（D7、D8、§8）。
> - 2026-12-07 v0.4：不再以课程作业为目标（03 文档 v0.3）。“课程版”和“长期”的说法改成对应的阶段；D10 删去课程规定的引用，推送流程改为引用 `CLAUDE.md`；§6 删去课程要求的文档目录。
> - 2026-12-03 v0.3：新增 D15“一份存档只允许一个程序写入”；§2 的 `calc_session`、§6 的 `tests/` 和 §8 的风险表相应更新。
> - 2026-12-03 v0.2：§2 改为首个闭环真正要建的模块，不再预先建立以后才用到的模块（原来的分层设想移到 §3，标为长期）；§4 的数据流例子改成首个闭环能处理的 ASCII 算式（原例子用了隐式乘法和 Unicode，与 01 文档 §3.1 冲突）；D1 说明不用 `std::print` 和 `std::from_chars(double)`；D7 不再要求 Ninja，CI 暂不加 `-Werror`；D8 去掉“本机 ASan 不可用”的结论，只引用观察记录；D10 改为课程要求的提交方式；D13 把 0.6 ms 改为推算值；新增 D14 存档格式。
> - 2026-12-03 v0.1：初稿（见提交 58d2094）。

## 1. 架构原则

1. **依赖只能向下**：计算库不知道界面的存在。这一点由 CMake target 的依赖关系强制执行：一个模块如果没有链接另一个模块，就连它的头文件都 include 不到。
2. **函数式内核，命令式外壳**：表达式库是纯函数（输入 → 输出，没有全局状态，不做 I/O）；状态（历史记录、存档）集中在 `Session` 里；终端读写只出现在最外层的 CLI 程序中。
3. **错误是值**：对计算器来说，“出错”是正常的结果，不是异常情况（D3）。
4. **需要时才建立**：不创建以后才会用到的空模块和空目录；一个接口至少有两个实现（或者一个测试替身）时才引入抽象。
5. **先测量再优化**：任何“为了性能”而增加的复杂度，都要有基准数据支撑。

## 2. 首个闭环的模块

```
 apps/cli       calc (executable)   <- main.cpp: command-line options, default session file
                calc_repl (library) <- read a line, run a command or evaluate, print
                     |
 libs/session   calc_session        <- history in memory, save file, recovery
                     |
 libs/expr      calc_expr           <- lexer, parser, AST, evaluator, number text
```

| CMake target | 目录 | 职责 | 依赖 |
|---|---|---|---|
| `calc_expr` | `libs/expr` | 词法分析、Pratt 解析、AST、求值；数字与文本的互相转换（显示格式、存档格式）；各项限制的常量 | 只有标准库 |
| `calc_session` | `libs/session` | `Session`：提交一行输入 → 求值 → 记入历史 → 自动保存；读取存档并严格检查；存档损坏时的 `:recover` / `:reset`；`FileLock`：保证一份存档同时只有一个程序写入（D15） | `calc_expr` |
| `calc_repl` | `apps/cli` | 读取一行（长度受限）、分派 `:` 命令、打印结果或错误（带位置标记）；默认存档的位置，提示里把主目录写成 `~`（D16） | `calc_session` |
| `calc` | `apps/cli` | 可执行文件：解析 `--session` 等命令行参数；没有 `--session` 时找出默认存档、创建它的文件夹（D16）；然后运行 REPL | `calc_repl` |

为什么把 REPL 做成库：测试可以把字符串流交给它，像用户一样输入、检查输出，而不必启动真实的程序。真实的程序另由一个 CTest 脚本启动和检查。

阶段 1 的内置函数、变量和模式，阶段 3 的命名函数、数值表和 SVG 输出，到时再定放在哪个模块。

## 3. 以后的分层设想

下面是以后各阶段的设想，只说明方向，**现在不建立这些模块**：

```
 Layer 4  apps        cli  |  desktop simulator  |  firmware
 Layer 3  ui          screens . canvas . hardware abstraction (display, keys, storage)
 Layer 2  facade      session/engine (state, built-in functions, settings)
 Layer 1  engines     graph . linalg . stats . cas
 Layer 0  foundation  expr . numeric
```

要点：

- `graph`（绘图引擎）只输出几何数据（折线）和分析结果，不负责画像素，所以不需要界面就能测试。
- `numeric`（求根、积分、微分等）不依赖 `expr`，参数是任意可调用对象，可以直接拿 C++ lambda 测试。
- 界面只调用门面（`session`/`engine`）的 API，不直接伸进各个引擎内部。
- 硬件抽象层到真正有第二个平台时才引入。

## 4. 关键数据流（首个闭环）

### 4.1 一次成功的计算

```
input   "2*(3+4)-5/2"
   | tokenize   (rules R1-R5: ASCII only, numbers, operators, parentheses)
   v
tokens  Number(2) Star LParen Number(3) Plus Number(4) RParen Minus Number(5) Slash Number(2) End
   | parse      (Pratt parser: precedence, unary minus, limits, whole input consumed)
   v
AST             (-)
               /   \
            (*)     (/)
           /   \    /  \
          2    (+)  5    2
              /   \
             3     4
   | evaluate   (division by zero and overflow become errors)
   v
value   11.5 --> display "11.5" --> history entry --> save file rewritten
```

### 4.2 一次出错的计算

```
input   "1+2 junk"
   | tokenize   -> error: Unexpected text 'junk', at bytes 4..8
   v
REPL prints     Error: Unexpected text 'junk'
                  1+2 junk
                      ^^^^
history and save file: unchanged; the next line is read normally
```

## 5. 关键技术决策（ADR 摘要）

“已采纳”表示现在执行；“提议”表示到相应阶段再最终确定。

### D1 语言标准：C++23（已采纳）

- **理由**：错误处理用的 `std::expected`（D3）是 C++23 才有的。本机 Apple clang 17 在 `-std=c++23` 下实测可用 [已验证]；2026-12-07 起本机是 Apple clang 21，本项目同样构建、测试通过 [已验证]。
- **不用的功能**：
  - `std::print`：据我所知 GCC 13 的标准库没有它 [待核实]，Linux CI 可能用到这个版本；
  - `std::from_chars(double)`：较旧的 libc++ 没有浮点数版本 [待核实]。改用 `std::strtod` 把已经通过语法检查的数字文本转成 `double`。`strtod` 受 locale 影响，但程序从不调用 `setlocale`，按 C 标准一直处于 "C" locale，小数点固定是 `.` [公认]。
- **用到的功能**：`std::expected`、`std::format`（显示）、`std::to_chars`（存档时输出能精确还原的最短文本）、`std::filesystem`（原子保存、改名备份）。
- **约束**：计算库不做终端 I/O，不用异常处理计算错误。暂不使用 C++20 modules：工具链对它的支持还不成熟 [待核实]，而且头文件对学习更直观。

### D2 数值类型：IEEE 754 double（已采纳）

- **备选**：十进制浮点（和 TI 一致，但慢，超越函数都要自己实现）；任意精度（MPFR，LGPL 许可，体积大）；精确有理数（表示不了 √2 和 π）。
- **理由**：有硬件支持，速度快；约 15.9 位有效数字 [公认]；显示时舍入到 10 位有效数字，能掩盖大部分表示误差（01 文档实验 [1]）。
- **代价**：取整函数遇到 x.99999… 的问题（实验 [2]）无法靠显示掩盖。这一类语义写在 01 文档 §3.2。

### D3 错误处理：错误即值（已采纳）

- **设计**：`template <class T> using Result = std::expected<T, Error>;`，`Error` 包含错误种类、一句英文说明和出错位置（输入中的字节范围）。
- **首个闭环的错误种类**：`Syntax`（语法）、`Limit`（超出 01 文档 §3.6 的限制）、`OutOfRange`（数字字面量超出范围）、`DivideByZero`、`Overflow`。以后需要时再加 `Domain` 等。
- **理由**：(1) 用户输错是家常便饭，不是“异常”情况；(2) 错误路径写在明处，更容易测试；(3) 为以后移植到关闭异常的单片机留出余地。
- **代价**：传递错误的代码更啰嗦（`if (!r) return std::unexpected(r.error());`）。

### D4 解析器：手写 Lexer + Pratt 解析器（已采纳）

- **备选**：Bison、ANTLR 等解析器生成器；调度场算法；每个优先级写一个函数的递归下降。
- **理由**：Pratt 解析器用“绑定力”统一处理前缀、中缀运算符和结合性；错误信息完全可控；不依赖代码生成工具；算法本身值得学。
- **绑定力**：`+ -` 为 10/11（左结合），`* /` 为 20/21（左结合），一元负号 30。阶段 1 加入 `^` 时用 40/39（右结合），这样 `-2^2` = −4，`2^-3` 也能解析。
- **代价**：要先理解绑定力的概念（《Crafting Interpreters》讲得很好）。

### D5 AST：`unique_ptr` 树 + `enum class` 节点种类 + `switch`（已采纳）

- **备选**：虚函数 + Visitor（样板代码多）；`std::variant` 节点（类型最安全，但递归 variant 对初学者门槛高）；扁平数组 + 下标（最快，但 bug 更隐蔽）。
- **理由**：结构直观；`switch` 配合 `-Wswitch`，漏处理某种节点时编译器会警告；能学到 `unique_ptr` 和移动语义。
- **代价**：树的析构是递归的，所以嵌套深度和运算符个数都要设上限（01 文档 §3.6）。

### D6 第三方依赖（已采纳）

| 用途 | 选择 | 理由 |
|---|---|---|
| 计算库和程序本身 | 只用标准库 | 符合学习目标；以后能移植 |
| 单元测试 | Catch2 v3.16.1，由 CMake FetchContent 按固定的网址和 SHA-256 下载 | 固定版本，构建可重复；只用于测试，不随程序发布 |
| 阶段 6：参考值 | Python + mpmath（只在开发时生成测试数据）| 任意精度，可以当“标准答案” |

许可证纪律：使用 GPL 库会让整个项目也必须以 GPL 发布 [公认]。NumWorks 的 Epsilon 固件值得一读，但据我记忆它是非商业许可 [待核实]，只读思路，不复制代码。

### D7 构建系统（已采纳）

- CMake ≥ 3.25 + `CMakePresets.json`（`debug`、`release`、`ubsan`、`asan` 四个预设），使用 CMake 的默认生成器，不要求安装 Ninja。
- `.clang-format`（基于 Google 风格，缩进 4 格，每行最多 100 个字符）统一代码格式。
- 每个模块是一个库 target，公开头文件放在 `include/calc/<模块名>/` 下，include 写成 `#include "calc/expr/parser.hpp"`，一眼就能看出依赖了哪个模块。
- 警告选项：`-Wall -Wextra -Wpedantic -Wshadow -Wconversion -Wsign-conversion`。有一个开关 `CALC_WARNINGS_AS_ERRORS` 可以把警告变成错误，默认关闭。2026-12-04 的 CI 构建中，GCC 15.2 和 Apple clang 21 都没有报警告 [已验证，CI 日志]；CI 要不要打开这个开关，还没有决定。
- **禁止使用 `-ffast-math`**（01 文档实验 [9]）。
- 安装规则只装 `calc` 一个文件：`cmake --install build/release --prefix ~/.local` 把它装进 `~/.local/bin`（05 文档第 3 步）。构建时下载的 Catch2 不安装任何东西（本机用临时的安装目录试过，只装了 `bin/calc` [已验证]）。

### D8 测试策略（已采纳）

| 层次 | 内容 | 工具 |
|---|---|---|
| 单元测试 | 词法、解析（用全括号打印检查优先级）、求值、限制、数字格式、存档的读写与损坏处理、REPL 的输入输出 | Catch2，由 CTest 运行 |
| 程序级测试 | 启动真实的 `calc` 程序。transcript 测试（`tests/transcripts/`）：文件的内容就是在终端里输入那些命令时看到的全部内容，逐字比对；首个闭环的检查 L1–L12 和以后每一步能自动做的验收都写成这种测试。另外，`cli_smoke` 检查存档的内容和退出码，`two_programs` 同时运行两个程序 | CTest 运行的 `transcript_test`、CMake 脚本和 `two_programs_test` |
| 人工检查 | 只做需要人的：TI-84 真机对照、图形界面里的操作、看图、试用的手感、同学试用，结果记进 `docs/tests.md`（2026-12-08 之前，每一步都由你按 `docs/tests.md` 手动验收） | 你自己 |
| 以后 | 性质测试、精度测试、模糊测试、基准 | 届时再定 |

- 测试数量由要覆盖的情况决定，不设凑数的目标。
- 测试中不用 `==` 比较计算出来的浮点数，除非精确相等是设计上的保证（例如 `1+2*3` 必须恰好得 7）。
- sanitizer：本机 UBSan 可用 [已验证]；本机 ASan 以前会超时，2026-12-07 安装 Command Line Tools 27.2 之后可以用了，`asan` 预设的 3 个测试都通过 [已验证]（01 文档 §1）；CI 上 Linux 的 ASan + UBSan 任务已经运行并通过（提交 a856d67，2026-12-04）。

### D9 开发工具（建议）

- VS Code + clangd 扩展：读取 CMake 生成的 `compile_commands.json`。这是社区的普遍看法，属于主观判断。
- clang-format 和 clang-tidy 使用 Homebrew LLVM 21 自带的版本 [已验证存在]。

### D10 Git 工作流（已采纳）

- GitDoc 已在本仓库关闭（提交 2c30f70）。
- 一个提交对应一项真正完成并测试过的改动，提交说明写清楚改了什么行为；不拆碎凑数，不 squash，不改写已发布的历史，不强制推送。
- 开发过程中持续推送，具体流程见仓库根目录的 `CLAUDE.md`。
- GitHub Actions CI：Ubuntu 和 macOS 上构建并运行测试；Ubuntu 上另跑 ASan + UBSan。**配置了 CI 不等于 CI 已经通过**：只有在 GitHub 上看到它运行成功，才能这样说。

### D11 图形界面路线（阶段 4，提议）

建议：以设备为先的帧缓冲 UI + SDL3 桌面模拟器。UI 渲染到固定分辨率的帧缓冲，只接收抽象的按键和指针事件；桌面上由 SDL3 窗口放大显示，将来在硬件上把同一个帧缓冲发送给 LCD。备选是 Dear ImGui（快，但只适合桌面）、LVGL、Qt、raylib。这个决定留到阶段 4 开始前。

### D12 绘图算法（提议）

- 阶段 3 的第一版：按固定步长采样；某个点求值出错（例如除以零）就在那里断开折线；输出 SVG 文件。
- 之后：自适应采样 + 跳变检测；再往后用区间算术做有保证的不连续检测 [公认：Tupper 2001]。

### D13 性能策略（已采纳）

- 先用最简单的树遍历求值，不提前优化。
- 本机微基准测得简单表达式的单次求值约 31–34 ns [已验证]；乘以“10 个函数 × 2000 个采样点”，推算约 0.6–0.7 ms [估计]。这只是推算，**整帧的性能没有测过**（01 文档 §4）。
- 绝不拿精度换速度：不用 `-ffast-math`，计算不用 `float`。

### D14 存档格式（已采纳；2026-12-08 起是版本 2）

- 纯文本。第一行是格式名和版本号 `calc-session 2`；最后一行 `end <行数>`，行数是第一行和最后一行之间有几行，不分类型；每一行都以换行符结尾。
- 中间每一行先写**类型**，再写内容，最后是这一行的**校验和**，用制表符分开，例如 `entry<TAB>7<TAB>1+2*3<TAB>742e6575`。现在只有 `entry` 一种类型（一条历史记录：结果、算式）。以后的模式、变量、函数和绘图窗口作为新的类型加进来（05 文档第 7、9、15、17 步），格式本身不用改。
- 校验和是 CRC-32（zlib、gzip、PNG 用的同一种 [公认]），算的是这一行最后一个制表符之前的全部字节，写成 8 位小写十六进制数。自己实现：标准库没有 CRC [公认]，第三方库违反 D6。用最简单的按位算法：本机实测，不开优化时算 1 MiB（存档的上限）约 33 ms，一般的存档只有几 KB，不到 1 ms [已验证]，用不着更快、更复杂的查表法（原则 5）。
- **读取时不重新计算**：每一行只检查校验和、类型和内容的格式。这样检查不依赖计算规则；阶段 1 加入角度模式和变量之后，同一个算式在不同的时候可以得到不同的结果，重新计算会把正常的存档误判为损坏（05 文档第 2 步）。
- 每一行能单独检查，所以存档坏了一行时，`:recover` 还能留下其他的行；最后一行的行数用来发现截断和中间丢掉的行。
- 校验和防的是意外的损坏和截断（05 文档 §2 决定 5），不防故意的修改：改了一行再重新算出它的校验和，程序认不出来 [公认]。
- 不认识的类型算作损坏，不跳过：跳过的话，下一次保存会把这些行丢掉。
- 结果用 `std::to_chars` 输出能精确还原的最短文本，读回来得到完全相同的 `double`。
- 先写 `<存档名>.tmp`，再用 `std::filesystem::rename` 整体替换原文件。
- 读取时严格检查；任何不符合格式的内容都让整个文件被当作损坏，并且原文件不被改动（01 文档 §3.7）。
- 版本 1（`calc-session 1`，2026-12-08 以前写的）仍然能读：中间每行是“结果 TAB 算式”，没有类型和校验和，读取时重新计算每条算式，结果必须和保存的完全相同。版本 1 只有四则运算，以后不会改变它们的结果，所以这个检查一直有效。下一次保存写成版本 2。
- 没有采用的办法：
  - 整个文件只有一个校验和：坏一个字节，整个文件都不能用，`:recover` 留不下好的行。
  - 把行号也算进校验和（这样能发现两行互换了位置）：中间丢了一行，后面每一行的校验和都会对不上，`:recover` 就留不下它们。而两行互换这种损坏几乎不会发生。
  - SHA-256 这类密码学哈希：发现意外损坏，CRC-32 已经够了 [公认]。要防故意的修改，还得有修改的人拿不到的密钥，对一个在自己电脑上用的计算器没有意义。
- 存档的位置存在、但不是普通文件（文件夹、设备等）时，不当作损坏的存档：不加锁、不读、不写、不改名，只计算（04 文档 §3.6）。
- 具体规则和代码说明见 [04 文档](04-first-loop.md)。

### D15 一份存档只允许一个程序写入（已采纳）

- 问题：每个程序都把完整的历史放在内存里，每次保存都写出完整的历史。两个程序同时使用一份存档时，后保存的会覆盖先保存的，记录消失且没有提示（2026-12-03 你用两个终端窗口复现）。
- 做法：程序启动时，**在读存档之前**，先对存档旁边的 `<存档名>.lock` 加排他锁（POSIX `flock`，`LOCK_EX | LOCK_NB`：拿不到就立即返回，不等待）。拿到锁的程序在整个运行期间持有它。拿不到锁的程序是只读的：读入历史、照常计算，但整个运行期间不写存档，也不能 `:recover` / `:reset`，并在启动和退出时说明原因。
- 为什么另建一个锁文件，而不锁存档本身：保存是“写 `.tmp` 再改名”，改名之后存档名指向一个新文件，加在旧文件上的锁保护不了新文件。
- 为什么用 `flock`：进程结束时（包括崩溃和被强制结束），操作系统自动释放它持有的锁 [公认]，不会因为程序崩溃留下一份永远锁着的存档；本机用 SIGKILL 结束持有锁的程序后，另一个程序立即可以写入 [已验证，macOS]。用“锁文件是否存在”来当锁做不到这一点。
- 为什么只读程序不在前一个程序退出后自动开始保存：它内存里的历史是启动时读到的，不包括前一个程序之后保存的记录，这时写入同样会覆盖它们。要保存就重新启动，重新读一遍存档。
- 为什么锁文件用完不删除：删除之后，可能出现两个程序分别锁住两个同名的不同文件（一个打开了被删除的旧文件，一个新建了文件），锁就失效了。
- 没有采用的办法：保存前重新读文件并合并两个程序的记录（顺序、100 条上限和 `:recover` 混在一起时规则复杂，容易出错）；保存前检查文件是否被别人改过，发现后停止保存（能避免覆盖，但两个程序都可能在中途才发现不能保存）。“同一份存档只允许一个程序写入”是你选定的首选方案。
- 只支持 POSIX（macOS、Linux）；在 Windows 上编译时直接报错（`#error`）。其他限制见 [04 文档 §6](04-first-loop.md#6-已知限制和未验证事项)。

### D16 默认存档的位置：每个用户一份（已采纳，2026-12-08）

- 不给 `--session` 时，存档是 `$XDG_DATA_HOME/calc/session.txt`；`XDG_DATA_HOME` 没设置、是空的或者不是绝对路径时，是 `$HOME/.local/share/calc/session.txt`。这是 XDG Base Directory 规范的规则：这类变量里的相对路径无效，应当忽略 [公认]。在哪个文件夹运行 `calc` 都用同一份（05 文档 §2 决定 8、第 3 步）。以前的默认存档是当前文件夹里的 `calc-session.txt`，换个文件夹运行就看不到原来的历史。
- macOS 也用这个位置，不用 `~/Library/Application Support`：两个系统用同一条规则，CI 在 Linux 上测的就是你在 Mac 上用的代码；macOS 上的命令行工具也常用 `~/.local/share`。
- 文件夹不存在时，`main.cpp` 用 `std::filesystem::create_directories` 创建它。创建不了时打印一行原因，然后照常打开存档：锁文件建不成，程序就和 D15 里拿不到锁的程序一样，只计算、不保存，并说明原因。不另写一套处理。
- `XDG_DATA_HOME` 和 `HOME` 都不是绝对路径时没有默认存档：程序说明原因，以状态 2 退出；`--session` 仍然能用。不退回到当前文件夹：那样存档又会随文件夹变化，正是这一步要去掉的行为。
- `--session FILE` 不创建文件夹：路径是你自己给的，文件夹不存在多半是写错了。这时和以前一样，锁文件建不成，程序只计算，并说明不能保存。
- 提示里的路径把主目录写成 `~`：更短，也不会把用户名写进终端记录和测试文件。只有在主目录里面的路径才这样写：`/Users/meg/x` 不在 `/Users/me` 里面。
- 旧的 `calc-session.txt` 不自动搬家：程序不知道你在哪些文件夹里有旧存档，自动搬还可能和新位置已有的存档冲突。README 写了怎样继续用它（`--session calc-session.txt`），以及新位置还没有存档时怎样把它移过去。
- VS Code 的 F5 和 Run calc 用仓库里的 `calc-session.txt`（Git 忽略它），不用默认存档：正在开发的版本可能写出已安装的 `calc` 还不认识的行类型，而不认识的类型算作损坏（D14）。
- 代码：`apps/cli/session_path.cpp` 里的 `default_session_path`（算出路径）和 `display_path`（写成 `~`）只做字符串和路径的计算，不读环境变量，单元测试直接调用；读环境变量和创建文件夹在 `main.cpp`。

## 6. 目录结构（首个闭环完成后）

```
AS_CSC_FINAL/
├── CMakeLists.txt             top level: options, warnings, subdirectories
├── CMakePresets.json          debug / release / ubsan / asan
├── .clang-format              code style
├── libs/
│   ├── expr/                  calc_expr
│   │   ├── CMakeLists.txt
│   │   ├── include/calc/expr/ public headers
│   │   └── src/               implementation
│   └── session/               calc_session (same layout)
├── apps/cli/                  calc_repl (library) + calc (executable)
├── tests/                     Catch2 tests; transcript tests (transcripts/) and programs that run the real calc
├── docs/                      00–04 planning documents (Chinese), tests.md (English), experiments/
├── .github/workflows/ci.yml
└── main.cpp                   the old one-step calculator, kept for reference only
```

以后需要的目录（比如阶段 3 的绘图模块）到用的时候再建。

## 7. 接口

首个闭环的公开接口和关键代码说明在 [04 文档](04-first-loop.md)。以后各阶段的接口（数值算法、绘图引擎等）到时再设计，不预先写死。

## 8. 架构风险与对策

| 风险 | 对策 |
|---|---|
| 一个人开发，却设计了太多抽象层 | 需要时才建立模块；真正有第二个平台之前不建硬件抽象层（§3），不做插件系统 |
| 递归太深导致崩溃 | 嵌套深度和运算符个数都有上限（01 文档 §3.6），有测试覆盖 |
| 存档损坏导致数据丢失 | 原子保存；损坏的文件不覆盖，先改名备份（D14）|
| 两个程序同时写一份存档，互相覆盖 | 一份存档只允许一个程序写入，其他程序只读并给出提示（D15）；有同时运行两个真实程序的回归测试 |
| 全局状态渗进数学函数 | 表达式库没有全局状态；以后的设置（如角度模式）通过参数显式传递 |
| Linux 上的编译器行为和本机不同 | 只用广泛支持的 C++23 功能（D1）；CI 在 Linux 上构建和测试（2026-12-04 起通过），每次推送后看结果 |
