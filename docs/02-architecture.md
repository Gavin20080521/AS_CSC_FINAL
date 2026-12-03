# 02 · 软件架构与技术选型

> 状态：草案 v0.1 · 2026-12-03
> 标签（[已验证] / [公认] / [待核实] / [估计]）的含义见 [01 文档 §0](01-requirements.md#0-信息可信度标注)。

## 1. 架构原则

1. **依赖只能向下**：数学引擎不知道 UI 的存在。这一点由 CMake target 的依赖关系强制执行：一个模块如果没有链接另一个模块，就连它的头文件都 include 不到。
2. **函数式内核，命令式外壳**：数学引擎是纯函数（输入 → 输出，没有全局状态，不做 I/O）；状态（变量、历史、模式设置）集中放在 `Session` 里；I/O 只出现在最外层的程序（CLI、GUI、固件）中。
3. **错误是值**：对计算器来说，“出错”是正常的结果，不是异常情况（决策 D3）。
4. **有两个实现才抽象**：只有当一个接口至少有两个实现（或者一个测试替身）时才引入它。HAL 到 Phase 2b 才引入，那时它有桌面实现，也有测试用的内存帧缓冲。
5. **先测量再优化**：任何“为了性能”而增加的复杂度，都要有基准数据支撑。

## 2. 分层与模块

```
 Layer 4  apps        cli (P1)  |  desktop (P2b)  |  firmware (P6)
 -------------------------------------------------------------------------
 Layer 3  ui          ui (screens) . gfx (canvas) . hal (interfaces)
                      platform/desktop (SDL3) . platform/device (P6)
 -------------------------------------------------------------------------
 Layer 2  facade      engine  (Session, builtins, history, settings)
 -------------------------------------------------------------------------
 Layer 1  engines     graph . linalg . stats . cas (P5)
 -------------------------------------------------------------------------
 Layer 0  foundation  expr . numeric
 -------------------------------------------------------------------------
          base        core  (Real, Value, Error/Result, formatting)
```

规则：模块只能依赖更低层中的模块，而且只能依赖下表列出的那些：

| 模块 | 允许依赖 | 引入阶段 |
|---|---|---|
| `core` | 只有标准库 | P1 |
| `expr` | core | P1 |
| `numeric` | core | P2a |
| `graph` | core、numeric | P2a |
| `linalg` | core | P3 |
| `stats` | core、numeric | P3 |
| `cas` | core、expr | P5 |
| `engine` | 以上全部 | P1（逐步扩展）|
| `gfx` | core | P2b |
| `hal` | gfx | P2b |
| `ui` | engine、gfx、hal | P2b |
| `platform/desktop` | hal、SDL3 | P2b |
| `apps/cli` | engine | P1 |
| `apps/desktop` | ui、platform/desktop | P2b |

### 2.1 与你提出的 12 个模块的对应关系

| 你的模块 | 本设计中的位置 | 说明 |
|---|---|---|
| Core Math Engine | `core` | 数值类型、`Value`、错误类型、结果格式化 |
| Expression Engine | `expr` | 词法、语法、AST、求值，以及（P2）把表达式编译成快速函数 |
| Numerical Engine | `numeric` | 求根、求极值、积分、微分、特殊函数 |
| Calculus Engine | **拆开**：数值部分放进 `numeric`，符号部分放进 `cas`（P5），`nDeriv`/`fnInt`/`solve` 等面向用户的函数作为 `engine` 的内置函数 | 数值微积分本身就是数值算法，单独成一个模块会造成重复 |
| Matrix Engine | `linalg` | |
| Statistics Engine | `stats` | |
| Graphing Engine | `graph` | **不负责画像素**：只输出几何数据（折线）和分析结果，所以不需要界面也能测试 |
| UI System | `ui` + `gfx` | `gfx` 负责画布、直线、文字；`ui` 负责各个屏幕的状态机 |
| Input System | `hal` 提供的输入事件 + `ui` 里的按键映射（2nd/Alpha 修饰键、行编辑）| |
| Storage System | `engine` 负责序列化，`hal::Storage` 负责读写字节 | |
| Hardware Abstraction Layer | `hal`（接口）+ `platform/*`（各平台实现）| |
| Testing System | 每个模块自带 `tests/`；顶层 `tests/` 放 golden、模糊测试和参考值；`bench/` 放基准 | |
| （新增）| `engine` | **门面（Facade）**：CLI 和 UI 只调用它的 API。没有它，UI 就会直接伸进 expr、graph、stats 内部，造成耦合 |

### 2.2 各模块的职责

**core**：`Real`（`double` 的别名）、`Complex`（P1.5）、`Value`（P1 只有实数，以后逐步扩展为 `std::variant<Real, Complex, List, Matrix>`）、`Error` / `ErrorKind` / `Result<T>`、结果格式化（Normal/Sci/Eng、Float/Fix）、►Frac。只依赖标准库。不做 I/O，没有全局状态，也不自己读取设置：设置一律通过参数传进来。

**expr**：Lexer、Pratt Parser、AST、打印器（输出全括号形式，用于测试和回显“输入解读”）、严格求值器，以及（P2）把 AST 编译成快速实数函数的编译器。不包含高级数学，`fnInt` 之类由 engine 注册进来。

**numeric**：求根（二分法、Newton 法、割线法、Brent 法）、求极小值（黄金分割法、Brent 法）、积分（自适应 Simpson、Gauss–Kronrod 7-15、tanh-sinh）、微分（中心差分、Ridders 外推、对偶数自动微分）、特殊函数（不完全 Beta/Gamma、正态分布的反函数等）。**不依赖 expr**：算法的参数是任意可调用对象，所以可以直接拿 C++ lambda 来测试和做基准。耗时的计算接受一个“预算/取消”参数。

**graph**：`Viewport`（数学坐标 ↔ 像素坐标）、采样器（自适应采样 + 不连续检测，输出若干条折线）、分析功能（零点、交点、极值，包括排除极点）、数值表、SVG 调试输出。同样只接受可调用对象，不负责画像素。

**linalg / stats**（P3）：见 01 文档 §2.5、§2.6 和 §3.5。

**engine**：`Session` 持有变量环境、模式设置、历史记录、函数槽 Y1–Y9、列表和矩阵；`submit(line)` 完成“解析 → 求值 → 格式化 → 记录”；负责注册内置函数，把 expr 和 numeric/linalg/stats 连接起来；负责会话的序列化。这是 CLI 和 UI 能看到的**唯一** API。

**hal / gfx / ui / platform**（P2b）：

- `gfx`：在内存帧缓冲上画点、直线（先 Bresenham，再 Wu 反走样）、矩形、位图文字，并支持裁剪。
- `hal`：纯接口：`Display`（提供帧缓冲，`present()` 显示出来）、`Input`（产生 `InputEvent = std::variant<KeyEvent, TextEvent, PointerEvent>`）、`Clock`、`Storage`。
- `ui`：每个屏幕是一个状态机，提供 `handle(InputEvent)` 和 `draw(Canvas&)` 两个操作；另有导航栈、菜单和单行编辑器。
- `platform/desktop`：用 SDL3 窗口把帧缓冲放大显示，并把键盘和鼠标操作翻译成 `InputEvent`。
- 这种结构的好处之一：UI 可以做快照测试，把屏幕渲染到内存帧缓冲里，再和 golden 图片比较，不需要真的打开窗口。

## 3. 关键数据流

### 3.1 主屏幕：输入 `2sin(30)+√(16)`（DEG 模式）

```
input   "2sin(30)+√(16)"
   | Lexer
   v
tokens  Number(2) Ident(sin) LParen Number(30) RParen Plus Ident(√) LParen Number(16) RParen End
   | Parser (inserts an implicit × between 2 and sin)
   v
AST             (+)
               /   \
            (×)     √()
           /   \      |
          2   sin()   16
                |
               30
   | interpretation echo: ((2 × sin(30)) + √(16))
   | Evaluator (EvalContext: DEG)
   v
value   5   ->  Formatter -> "5"  ->  History, Ans
```

### 3.2 绘图

```
Y1 = "tan(x)" --parse once, cached--> AST --compile--> RealFunction
                                                       (double -> double, NaN where undefined, noexcept)
Viewport (xmin..xmax, ymin..ymax, width x height px) --> Sampler: adaptive + discontinuity detection
                                                         |
                                                         v
                                           polylines, broken at asymptotes
                                                         | drawn by ui through Canvas (or SVG for debugging)
                                                         v
                                                       screen
pan / zoom: only the Viewport changes -> resample; never re-parse
```

### 3.3 求零点

用户给出左右边界 → `numeric::brent_root(f, a, b)` → 检查 |f(x)| 是否足够小，以排除 tan(x) 这类极点处的变号 → 返回结果，或者报告“区间内不变号”/“可能是极点”。

## 4. 关键技术决策（ADR 摘要）

“已采纳”表示建议现在就执行；“提议”表示到相应阶段再最终确定。

### D1 语言标准：C++23（已采纳）

- **备选**：C++20。
- **理由**：`std::expected`（D3 的基础）和 `std::print` 都只有 C++23 才有。本机 Apple clang 17 在 `-std=c++23` 下实测可用；`-std=c++20` 下两者都不可用 [已验证]。GCC 12+ 和 MSVC 2022 17.3+ 都支持 `std::expected` [公认]，之后由 CI 验证。
- **代价**：排除了较老的编译器。
- **约束**：计算类模块不使用 `<iostream>` 和 `<print>`（I/O 只放在 apps 里），也不依赖异常和 RTTI，为移植到单片机留出余地。暂不使用 C++20 modules：clangd、CMake 和 Apple clang 这套组合对它的支持还不成熟 [待核实]，而且头文件对学习来说更直观。

### D2 数值类型：IEEE 754 double（已采纳，Phase 5 重新评估）

- **备选**：
  - 十进制浮点（自己实现 BCD，或者用 mpdecimal、decNumber 这类库）：行为和 TI 一致，实验 [2] 那种 floor 问题不会出现；但速度慢，而且三角函数等超越函数都得自己在十进制下实现。
  - 任意精度（MPFR）：精确，但它是 LGPL 许可，体积大，不适合单片机。
  - 精确有理数：CAS 阶段会用到，但表示不了 √2 和 π。
- **理由**：有硬件支持，速度快，生态成熟；约 15.9 位有效数字 [公认]，比 TI 的 14 位还多 [待核实]；显示时舍入到 10 位有效数字，能掩盖大部分表示误差（实验 [1]）。
- **代价**：实验 [2] 那类问题（取整函数遇到 x.99999…）无法靠显示来掩盖；还有 sin(π) 的残差（实验 [3]）。这些语义在 M3 定稿，作为已知限制写进文档。
- **做法**：在一个头文件里集中定义 `using Real = double;`，这是将来更换数值类型的唯一入口，几乎没有成本，算是一份保险。**不要**把整个引擎写成以数值类型为参数的模板，那是过度设计。

### D3 错误处理：错误即值，计算模块不用异常（已采纳）

- **设计**：`template <class T> using Result = std::expected<T, Error>;`，其中 `Error` 包含错误种类、详细说明和出错位置。`ErrorKind` 参照 TI 的错误分类：Syntax、Domain、DivideByZero、Overflow、Undefined、DataType、DimensionMismatch、Singular、NonReal、Argument、IterationLimit、TooDeep……
- 程序员自己的错误（违反了不变量）用 `assert` 处理，不用 `Result`。
- 绘图的快速路径（`RealFunction`）遇到无定义的点时返回 NaN，不构造错误对象。
- **备选**：异常。这是 C++ 的惯用做法，用它写解析器代码更短。
- **理由**：(1) 用户输错表达式是家常便饭，不是“异常”情况；(2) 单片机上通常关闭异常（`-fno-exceptions`）来节省空间；(3) 错误路径写在明处，更容易测试。
- **代价**：传递错误的代码更啰嗦（`if (!r) return std::unexpected(r.error());`）。解析器可以把第一个错误记在 Parser 对象里，减少这类样板代码。

### D4 解析器：手写 Lexer + Pratt 解析器（已采纳）

- **备选**：Bison、ANTLR 等解析器生成器；调度场算法（shunting-yard）；每个优先级写一个函数的递归下降。
- **理由**：Pratt 解析器用“绑定力（binding power）”统一处理前缀、中缀、后缀运算符和结合性；隐式乘法可以很自然地放在中缀循环里处理；错误信息完全可控；不依赖代码生成工具；这个算法本身也很值得学。
- **代价**：要先理解绑定力的概念（《Crafting Interpreters》讲得很好）。

### D5 AST 的表示：`unique_ptr` 树 + `enum class` 节点种类 + `switch`（已采纳）

- **备选**：
  - 虚函数类层次 + Visitor 模式：每增加一种遍历（求值、打印、编译、求导）就要写一个 Visitor，样板代码多。
  - `std::variant` 节点：类型最安全（不合法的状态根本无法表示），但递归 variant 的写法对初学者门槛较高。
  - 扁平数组 + 下标引用：最快、最省内存，但“下标或引用失效”一类的 bug 更隐蔽。Phase 4 的字节码编译会用到这个思路。
- **理由**：结构最直观；`switch` 配合 `-Wswitch`，漏处理某种节点时编译器会发出警告；还能学到 `unique_ptr` 和移动语义这两个 C++ 核心概念。
- **代价**：节点里有些字段只对部分种类有意义，要用工厂函数来维护不变量。另外，深层的 `unique_ptr` 树析构时也是递归的，同样受嵌套深度上限保护（01 文档 §3.6）。

### D6 第三方依赖策略（已采纳）

| 用途 | 选择 | 理由 |
|---|---|---|
| 计算核心（core 到 stats）| **不用任何第三方库**，只用标准库 | 符合学习目标；能移植到单片机；精度完全由自己掌控 |
| 单元测试 | Catch2 v3（通过 CMake FetchContent 引入，固定版本）| 自带浮点匹配器 `WithinRel`、`WithinAbs`、`WithinULP` 和微基准宏 `BENCHMARK`，一个库同时满足测试和基准两种需要 |
| 参考值 | Python + mpmath（只在开发时用，生成测试数据文件）| 任意精度，可以当“标准答案” |
| GUI 宿主（P2b）| SDL3 | 见 D11 |
| 字体（P2b）| OFL 许可的开源字体 + stb_truetype（公有领域），或者预先烘焙好的位图字体 | |

许可证纪律：使用 GPL 库（如 GSL）会让整个项目也必须以 GPL 发布 [公认]。NumWorks 的 Epsilon 固件非常值得一读，它的分层（HAL、UI、计算引擎）和本设计几乎一样；但据我记忆它采用非商业的 CC BY-NC-SA 许可 [待核实]，所以只读来学习思路，不要复制代码。

### D7 构建系统（已采纳）

- CMake ≥ 3.28（本机是 4.4.3 [已验证]）+ `CMakePresets.json`（debug / release / ubsan / asan 四个预设）+ Ninja 生成器（需要安装）。
- 每个模块是一个库 target，公开头文件放在各自的 `include/calc/<模块名>/` 下，依赖方向由构建系统强制保证。
- 警告选项：`-Wall -Wextra -Wpedantic -Wshadow -Wconversion`（逐步开启）；CI 上加 `-Werror`。
- **禁止使用 `-ffast-math`**（实验 [9]）。

### D8 测试策略（已采纳）

| 层次 | 内容 | 工具 |
|---|---|---|
| 单元测试 | 每个函数、每个类 | Catch2 |
| Golden 测试 | `tests/golden/*.calc`：一行输入对应期望输出，谁都能加用例（包括 TI 真机对照）| 自己写的运行器 |
| 性质测试 | 恒等式（sin²+cos² ≈ 1）；打印后再解析得到同一棵树；反函数往返 | Catch2 + 随机生成 |
| 精度测试 | 与 mpmath 参考值比较，统计 ULP 误差 | 参考值文件 |
| 交叉验证 | 两种算法互相印证（自动微分 vs Ridders；GK15 vs tanh-sinh）| Catch2 |
| 模糊测试 | 解析器面对任意字节输入都不能崩溃 | libFuzzer（在 Linux CI 上跑，因为本机 ASan 不可用 [已验证]）|
| 基准 | 解析 + 求值的吞吐量、采样、数值算法 | Catch2 `BENCHMARK` |

浮点比较规则：测试中不能用 `==` 比较计算出来的浮点数，除非精确相等是设计上的保证（例如 DEG 模式下 `sin(180)` 必须恰好等于 0）。

### D9 开发工具（已采纳）

- VS Code + **clangd** 扩展：它读取 CMake 生成的 `compile_commands.json`，对现代 C++ 的分析比 Microsoft IntelliSense 更准确。这是社区的普遍看法，属于主观判断。已安装的 cpptools 保留用于调试，但要关掉它的 IntelliSense，避免和 clangd 冲突。
- clang-format 和 clang-tidy 使用 Homebrew LLVM 21 自带的版本 [已验证存在]。
- CMake Tools 扩展（已安装 [已验证]）负责配置、构建和运行测试。

### D10 Git 工作流（提议，需要你同意）

- 关闭 GitDoc；每个任务一个分支（例如 `m1-lexer`），一个任务对应一个或几个有意义的提交；即使一个人开发，也可以走 PR 流程，合并前看一遍 diff。
- GitHub Actions CI：在 macOS 和 Ubuntu（可选再加 Windows）上构建并测试；Ubuntu 上加跑 ASan 和模糊测试；Phase 2 起增加 arm-none-eabi 交叉编译任务。

### D11 GUI 路线（提议，Phase 2b 开始时最终确定）

建议：**以设备为先的帧缓冲 UI + SDL3 桌面模拟器**。UI 渲染到固定分辨率的帧缓冲（例如 320×240 或 480×320），只接收抽象的按键和指针事件。在桌面上，由 SDL3 窗口把帧缓冲放大显示，并把键盘和鼠标操作翻译成事件；将来到了硬件上，同一套 UI 代码把帧缓冲发送给 LCD。NumWorks 采用的就是这种结构 [待核实细节]。

| 方案 | 出成果的速度 | 能否移植到单片机 | 学习价值 | 主要问题 |
|---|---|---|---|---|
| **帧缓冲 UI + SDL3**（推荐）| 中 | 能（同一份 UI 代码）| 高：渲染、字体、事件循环、HAL | 文字和控件都要自己做 |
| LVGL + SDL 模拟器 | 中 | 能 | 中：主要学的是框架的用法 | C 语言 API；框架较重 |
| Dear ImGui（+ ImPlot）| 快 | 不能 | 中 | 只适合桌面；ImPlot 会替你画函数图，等于跳过了 Graphing Engine 的学习 |
| Qt | 慢 | 不能 | 中 | 体积大，学习曲线陡，LGPL 许可 |
| raylib | 快 | 不能（依赖 OpenGL）| 中 | 主要面向游戏 |

反方观点（为了公平）：帧缓冲 UI 在桌面上看起来不如原生 GUI“现代”，鼠标交互也要自己设计。如果你最终决定不做硬件（Phase 6），Dear ImGui 会是更快的选择。这个决定可以留到 Phase 2b；在那之前，engine 的设计对两条路线都适用。

### D12 绘图算法（提议）

v1：自适应采样 + 跳变检测 + 遇到 NaN 就断线（Phase 2a）。v2：区间算术求值器，可以给出有保证的不连续检测（Phase 4/5）[公认：Tupper 2001]。

### D13 性能策略（已采纳）

- 树遍历解释器对桌面已经够快 [已验证：约 0.6 ms 一帧]，不提前优化。
- Phase 4：把 AST 编译成扁平的字节码，用基准和树遍历版本对比。这本身就是一个很好的学习课题。
- 绝不拿精度换速度：不用 `-ffast-math`，计算核心不用 `float`。

## 5. 目录结构

```
AS_CSC_FINAL/
├── CMakeLists.txt             顶层：项目选项、add_subdirectory
├── CMakePresets.json          debug / release / ubsan / asan
├── cmake/                     警告选项、sanitizer、第三方依赖（FetchContent）
├── libs/                      每个子目录是一个 CMake 库 target
│   ├── core/
│   │   ├── CMakeLists.txt
│   │   ├── include/calc/core/     公开头文件，例如 error.hpp、format.hpp
│   │   ├── src/                   实现文件和私有头文件
│   │   └── tests/                 本模块的单元测试
│   ├── expr/                  结构同上：lexer、parser、ast、eval
│   ├── engine/                Session 门面
│   ├── numeric/  graph/       （P2a）
│   ├── linalg/  stats/        （P3）
│   ├── gfx/  hal/  ui/        （P2b）
│   └── cas/                   （P5）
├── platform/desktop/          （P2b）hal 的 SDL3 实现
├── apps/
│   ├── cli/                   （P1）命令行 REPL
│   └── desktop/               （P2b）桌面模拟器
├── tests/
│   ├── golden/                *.calc：一行输入 → 期望输出
│   ├── fuzz/                  libFuzzer 目标
│   └── reference/             mpmath 生成的高精度参考值
├── bench/                     基准测试
├── tools/                     开发脚本（例如参考值生成器）
├── docs/
│   ├── 01-requirements.md  02-architecture.md  03-roadmap.md
│   ├── adr/                   以后的重要决策记录
│   ├── notes/                 你的学习笔记（每个模块一篇）
│   └── experiments/           可复现的小实验
└── .github/workflows/ci.yml
```

说明：

- Phase 2 以后才用到的目录，等需要时再创建。M0 只创建 `core`、`expr`、`engine`、`apps/cli` 和测试骨架。
- 头文件路径 `include/calc/<模块名>/` 让 include 写成 `#include "calc/expr/parser.hpp"`，一眼就能看出依赖了哪个模块。
- 单元测试和模块放在一起；跨模块的测试（golden、模糊测试、参考值）放在顶层 `tests/`。

## 6. 核心接口草图

只用来说明模块边界，不是最终代码，实现时会调整。

```cpp
// ---- core ----------------------------------------------------------------
namespace calc {
using Real = double;  // D2: the single place to change the number type

struct Span { std::uint32_t begin = 0, end = 0; };  // byte range [begin, end) in the input

enum class ErrorKind {
    Syntax, Domain, DivideByZero, Overflow, Undefined, Argument,
    DataType, DimensionMismatch, Singular, NonReal, NoSignChange,
    IterationLimit, TooDeep,
};

struct Error {
    ErrorKind kind;
    std::string detail;  // human-readable, e.g. "missing ')'"
    Span where;          // points at the offending input for syntax errors
};

template <class T>
using Result = std::expected<T, Error>;
}  // namespace calc

// ---- expr ----------------------------------------------------------------
namespace calc::expr {
enum class TokenKind { Number, Identifier, Plus, Minus, Star, Slash, Caret,
                       Bang, LParen, RParen, Comma, Store, /* ... */ End };

struct Token {
    TokenKind kind;
    std::string_view text;  // views into the input: the input must outlive the tokens
    Span span;
    Real number = 0;        // only for TokenKind::Number
};

Result<std::vector<Token>> tokenize(std::string_view input);
Result<Ast> parse(std::string_view input, const SymbolTable& symbols);
Result<Real> evaluate(const Ast& ast, EvalContext& ctx);  // returns Value from P1.5 on
}  // namespace calc::expr

// ---- numeric: knows nothing about expr; takes any callable ---------------
namespace calc::numeric {
struct RootResult { Real x; Real fx; int iterations; };

template <std::invocable<Real> F>
Result<RootResult> brent_root(F&& f, Real a, Real b, Real x_tolerance);
}  // namespace calc::numeric

// ---- engine: the only API that the CLI and the UI use ---------------------
namespace calc {
class Session {
public:
    struct Outcome {
        std::string interpretation;   // e.g. "((2 × sin(30)) + √(16))"
        Result<std::string> display;  // formatted result, or the error
    };
    Outcome submit(std::string_view line);
    Settings& settings();
    const History& history() const;
};
}  // namespace calc
```

## 7. 架构风险与对策

| 风险 | 对策 |
|---|---|
| 一个人开发，却设计了太多抽象层 | YAGNI：hal 和 ui 到 P2b 才引入；不做插件系统；对偶数等数值类型的模板到 P3 真正需要时再加 |
| 严格求值器和快速求值器的语义不一致 | 内置函数表是唯一的语义来源；golden 测试同时跑两条路径并比较结果 |
| 全局状态（如角度模式）渗进数学函数 | 通过 `EvalContext` 显式传递；numeric 里的算法从不读取设置 |
| 递归深度 | 解析器和求值器都带深度计数器，上限可以配置 |
| Unicode | Lexer 解码 UTF-8；`Span` 按字节计；错误提示里的插入符 `^` 按码点计算列号 |
