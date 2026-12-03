# 03 · 开发路线、里程碑与任务拆分

> 状态：草案 v0.1 · 2026-12-03
> 规模标记 S / M / L / XL 的含义见 [01 文档 §2](01-requirements.md#2-功能需求分级)，都是 [估计]。

## 1. 对原阶段规划的调整

| 原计划 | 调整 | 理由 |
|---|---|---|
| 测试、错误处理、稳定性放在 Phase 4 | 从 M0 开始，每个任务的完成标准都包含测试和错误处理；Phase 4 只做由测量驱动的优化 | 错误处理和测试没法事后再补；没有测试的数值代码不可信 |
| Phase 2 = GUI + 绘图 | 拆成 **2a：没有界面的数值与绘图引擎**（用 SVG 输出来检查）和 **2b：GUI** | 引擎不需要界面就能测试；GUI 很耗时间，先把数学做对 |
| 数值算法放在 Phase 3 | 求根、求极值提前到 2a | 零点、极值、交点分析都要用到它们 |
| Phase 6 才考虑硬件 | Phase 2 起在 CI 上交叉编译 core；Phase 4 在开发板上实测 | 没有验证过的可移植性只是一个假设 |
| 复数放在 Phase 1 | 移到 Phase 1.5 | 先把实数的整条流程做稳 |

| 阶段 | 内容 | 结束标志 | 规模 |
|---|---|---|---|
| 0 | M0 工程地基 | 一条命令完成构建和测试；CI 通过 | S |
| 1 | M1–M5 实数版主屏幕 CLI | **MVP-1** | M |
| 1.5 | M6 复数 | | S–M |
| 2a | 数值核心 + 没有界面的绘图引擎 | `:plot` 能输出 SVG，分析功能可用 | M |
| 2b | GUI 模拟器 + 绘图交互 | **MVP-2** | L |
| 3 | 微积分函数、列表与统计、矩阵 | | L |
| 4 | 字节码、精度报告、模糊测试、开发板实测 | | M |
| 5 | CAS（按阶梯逐步推进）| | XL |
| 6 | 实体计算器 | | XL |

## 2. MVP-1 的任务拆分

每个任务都能独立实现、独立测试。“学到”一栏列出这个任务主要练习的 C++ 和计算机知识。

### M0 工程地基

| ID | 任务 | 完成标准 | 学到 |
|---|---|---|---|
| T0.1 | 仓库清理：关闭 GitDoc（由你决定）、把 `main` 和 `main.dSYM` 移出版本库、补全 `.gitignore`、归档旧的 `main.cpp` | `git status` 干净，构建产物不再被跟踪 | git 基础 |
| T0.2 | CMake 骨架：顶层 CMakeLists、presets、空的 `core` 库、输出 hello 的 `cli`、一个 Catch2 测试 | `cmake --preset debug && cmake --build --preset debug && ctest --preset debug` 全部通过 | target、PUBLIC/PRIVATE、FetchContent、presets |
| T0.3 | 质量工具：警告选项、UBSan 预设、`.clang-format`、clangd 配置、VS Code 任务 | 故意写一个整数溢出，UBSan 能报出来 | 编译选项、sanitizer |
| T0.4 | CI：GitHub Actions（macOS + Ubuntu），Ubuntu 上加跑 ASan | push 之后 CI 通过 | 持续集成 |

### M1 词法分析

| ID | 任务 | 完成标准 | 学到 |
|---|---|---|---|
| T1.1 | Token 和 Span；数字字面量（`12`、`1.5`、`.5`、`1e-3`、`1E+3`；拒绝 `1.2.3` 和 `1e`）；用 `std::from_chars` 解析数字（它不受 locale 影响 [公认]，本机可用 [已验证]）| 表驱动测试全部通过 | `enum class`、`std::string_view` 及其生命周期陷阱 |
| T1.2 | 标识符（按已知名字最长匹配切分）、运算符、括号、逗号、`->` 和 `→` | 同上 | 最长匹配、`std::vector` |
| T1.3 | UTF-8：`π θ √ ² ³ ⁻¹ → ≤ ≥ ≠ ° × ÷`；遇到非法字节序列报错 | 同上，外加非法 UTF-8 的用例 | UTF-8 编码 |
| T1.4 | 错误处理：未知字符 → `Error{Syntax, "unexpected '$'", span}` | 错误位置正确 | `std::expected` |

### M2 语法分析 + AST

| ID | 任务 | 完成标准 | 学到 |
|---|---|---|---|
| T2.1 | AST 节点，**先写打印器**（输出全括号形式）| 手工构造的树能正确打印 | `unique_ptr`、移动语义、递归 |
| T2.2 | Pratt 核心：数字、变量、`+ − × ÷`、括号、一元负号 | `parse("1+2*3")` 打印为 `(1 + (2 × 3))`；优先级/结合性矩阵测试 | 绑定力 |
| T2.3 | `^`（右结合）、后缀 `!` `²` `°`、`-2^2`、`2^-3` | 01 文档 §3.1 中对应的用例 | |
| T2.4 | 函数调用（检查参数个数）、常量 π 和 e、`→` 存储 | | |
| T2.5 | 隐式乘法规则 + 符号表（区分函数和变量）| 01 文档 §3.1 的整张表 | |
| T2.6 | 错误报告：缺少操作数、括号不匹配、末尾自动补括号、嵌套深度上限 | 10 万层括号不会让程序崩溃 | 栈与递归深度 |
| T2.7 | 性质测试：把 `parse(s)` 打印出来再解析，得到同一棵树 | 1 万个随机表达式 | 性质测试 |

### M3 求值器（实数）

| ID | 任务 | 完成标准 | 学到 |
|---|---|---|---|
| T3.1 | `EvalContext`：变量 A–Z、θ、`Ans`；设置（DEG/RAD）| | 显式传递上下文 |
| T3.2 | 算术运算与错误映射：除以零、溢出、超出定义域；NaN 绝不出现在主屏幕上 | 错误用例表 | IEEE 754 的特殊值 |
| T3.3 | 内置函数注册表（名字 → 参数个数 + 实现），实现 MVP 的函数清单 | 每个函数都测：典型值、边界值、定义域外 | 函数指针、lambda、`std::function` |
| T3.4 | 角度模式：DEG 下先在角度制里精确规约（实验 [4]）；反三角函数的输出单位 | DEG 下 `sin(180)` 和 `cos(90)` 恰好为 0 | |
| T3.5 | 定稿边界语义表（01 文档 §3.2）| 写成 golden 测试 | |

### M4 结果显示

| ID | 任务 | 完成标准 | 学到 |
|---|---|---|---|
| T4.1 | Normal/Sci/Eng × Float/Fix(0–9)；10 位有效数字；`-0` 显示为 `0` | 格式表测试 | `std::format`、`std::to_chars` |
| T4.2 | ►Frac（连分数 + 容差 + 分母上限）和 ►Dec | `0.1+0.2` 经 ►Frac 得到 `3/10` | 连分数 |
| T4.3 | 什么时候自动切换到科学计数法 | | |

### M5 会话与 CLI

| ID | 任务 | 完成标准 | 学到 |
|---|---|---|---|
| T5.1 | `Session::submit`：解析 → 求值 → 格式化 → 历史 → Ans | | 门面模式 |
| T5.2 | REPL 和 `:` 命令；错误提示的插入符按码点对齐 | 手工试用 | |
| T5.3 | Golden 测试运行器（`tests/golden/*.calc`）| 至少 200 条用例 | 数据驱动测试 |
| T5.4 | 记录基准基线；在 CI 上对解析器做 10 分钟模糊测试 | 基线数据写进文档 | 基准测试方法 |

**MVP-1 完成标准**：01 文档 §6 列出的功能全部可用；golden 用例不少于 200 条（覆盖 01 文档 §3.1、§3.2 的全部边界情况）；本地 UBSan 和 CI 上的 ASan 都没有报告；基准基线已记录；你为 lexer、parser、evaluator 各写了一篇学习笔记。

### M6（Phase 1.5）复数

`Value` 扩展为 `Real | Complex`；Real / a+bi 两种模式（实数模式下 √(−1) 报 NONREAL 错误）；常量 `i`；整数次幂用二进制快速幂（实验 [5]）；确定分支切割的约定；以 a+bi 和 re^θi 两种形式显示。

## 3. 之后的阶段（粗粒度，届时再细化）

- **2a**：数值核心（二分法、Newton 法、割线法、Brent 法求根；黄金分割法、Brent 法求极小值），并用基准对比各方法的收敛速度；`RealFunction` 编译器；Viewport；先做逐像素采样，再做自适应采样 + 不连续检测；SVG 调试输出；零点、极值、交点（包括排除极点）；数值表；CLI 命令 `:plot` 输出 SVG。
- **2b**：最终确定 D11 → hal + gfx（帧缓冲、直线、文字）→ SDL3 宿主 → Home 屏幕 → Y= 编辑器 → Graph 屏幕（坐标轴、网格、曲线）→ 缩放、平移、Trace → 分析菜单 → Table 屏幕 → 数据持久化。
- **3**：`nDeriv`（对比自动微分和有限差分的精度）、`fnInt`（对比自适应 Simpson、GK15 和 tanh-sinh）、`solve` → 列表与统计 → 矩阵。
- **4**：字节码编译器与树遍历解释器的基准对比；与 mpmath 对比的精度报告；长时间模糊测试；在开发板上实测 double 运算的速度，为 Phase 6 选型提供数据。
- **5**：CAS 阶梯：符号求导 → 化简（规范形式）→ 大整数与精确有理数 → 多项式运算 → Taylor 级数 → 启发式符号积分。
- **6**：MCU 选型（优先考虑带双精度 FPU 的芯片）、显示屏、键盘矩阵、电源管理、外壳。

## 4. 协作方式

每个任务按这个循环进行：

1. **讲解**：我讲清楚概念和设计要点（为什么这样设计，坑在哪里），给出接口草图和测试清单。
2. **测试先行**：你先写测试（或者我们一起写），用测试把规格固定下来。
3. **实现**：核心算法（lexer、parser、evaluator、各种数值算法……）由你来写。你卡住时，我先给提示，而不是直接给答案。
4. **审查**：我做代码审查，看正确性、边界情况、C++ 惯用写法和性能隐患。
5. **笔记**：一个模块完成后，你用自己的话写一篇 `docs/notes/<模块名>.md`。能写清楚，才说明真正理解了。

例外：基础设施（CMake、CI、脚本、golden 测试运行器）不是学习重点，由我来写并逐行讲解，你审查之后再提交。

## 5. 学习资源

| 主题 | 资源 |
|---|---|
| Lexer / Parser | Robert Nystrom《Crafting Interpreters》（可免费在线阅读），重点看 Scanning、Parsing Expressions、Compiling Expressions（Pratt 解析）三章；matklad 的博客文章 “Simple but Powerful Pratt Parsing” |
| 浮点数 | David Goldberg, “What Every Computer Scientist Should Know About Floating-Point Arithmetic” (1991) |
| 数值算法 | Burden & Faires《Numerical Analysis》；Brent《Algorithms for Minimization without Derivatives》(1973)；《Numerical Recipes》（适合阅读，但代码的许可有限制，不要直接复制）|
| 绘图 | Jeff Tupper, “Reliable Two-Dimensional Graphing Methods for Mathematical Formulae with Two Free Variables” (SIGGRAPH 2001) |
| 线性代数 | Trefethen & Bau《Numerical Linear Algebra》；Golub & Van Loan《Matrix Computations》|
| 统计分布 | Wichura (1988), Algorithm AS 241（正态分布的反函数）|
| CAS | Joel S. Cohen《Computer Algebra and Symbolic Computation》（两卷）|
| C++ | Stroustrup《A Tour of C++》（第 3 版）；cppreference.com；C++ Core Guidelines |
| 可参考的开源实现（读思路，注意许可证）| NumWorks Epsilon（整体架构，许可证 [待核实]）；SymPy（BSD）；QUADPACK（公有领域）|

## 6. 风险登记

| 风险 | 可能性 | 影响 | 对策 |
|---|---|---|---|
| 范围蔓延 | 高 | 高 | MVP 边界 + “不做清单” |
| GUI 吞掉大量时间 | 高 | 中 | 拆分 2a 和 2b |
| 浮点语义出乎意料 | 中 | 高 | 实验 + 边界语义表 + golden 测试 |
| 架构过度设计 | 中 | 中 | YAGNI；有两个实现才抽象 |
| AI 代写太多，导致理解不够 | 中 | 高 | 第 4 节的协作循环 + 学习笔记 |
| 进入硬件阶段时技能断层 | 高 | 中 | 尽早交叉编译 + 在开发板上实测 |
| 本机 ASan 不可用 | 已经发生 | 低 | 在 CI 上跑；更新命令行工具后复查 |

## 7. 下一步

你确认这三份文档后，从 **T0.1 仓库清理** 和 **T0.2 CMake 骨架** 开始。
