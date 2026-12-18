# CLAUDE.md

Claude Code 在本仓库工作时遵守的项目规则。Codex 的规则在 `AGENTS.md`，两份的 Git 流程相同。

## 同一时间只让一个 AI 工具改这个仓库

Claude Code（规则在 `CLAUDE.md`）和 Codex（规则在 `AGENTS.md`）都会改这个仓库，并且都直接推送到 `main`。两个工具同时改，就和两个程序同时写一份存档一样：后写的会覆盖或打乱先写的，而且谁也不会发现。所以：

- 开始改文件之前，先运行 `git status` 和 `git log --oneline -5`，按实际看到的状态工作，不凭记忆假设。
- 有不是在这次对话里做的未提交改动或未跟踪文件（可能是 Codex 做到一半的工作，也可能是用户自己的），先停下来问用户；不提交、不覆盖、不丢掉它们。
- 用户说 Codex 正在工作时，不改文件。

## 从哪里接着做

- 计划和进度在 `docs/07-mac-app.md`：§2 是各步，§6 是交接，写着正在做哪一步、哪些部分做完了、怎么验证。每次提交都让 §6 和代码一致，换一个 AI 工具也能接着做。
- Mac App 的代码说明在 `apps/mac/README.md`：文件分工、构建、测试、截图、踩过的坑。
- 用户的要求：一定要好用；每一步结束时把新的 App 装进“应用程序”（`ditto build/release/apps/mac/Calc.app /Applications/Calc.app`），由用户试用。

## 调试和验收由 AI 来做

用户要求减少手动调试（2026-12-08，`docs/05-development-plan.md` §1）。

- 出了问题（测试失败、程序或工具的行为不对、构建出错），先自己查：复现，读输出、日志和系统日志，缩小范围，修好，再告诉用户原因和结果。不把排查步骤交给用户去做。
- 只有必须用户本人做的事才请用户做：系统的权限或密码弹窗、只能在图形界面里点的操作、TI-84 真机、同学试用。请用户做时，一次把要做的事说完，每件写清楚怎么做、要把什么贴回来。
- 验收：只看 `calc` 的输出和文件就能判断的检查，写成 transcript 测试（`tests/transcripts/`，格式见 `docs/tests.md`）或其他自动测试，自己运行，不要求用户手动跑命令来验证。用户只做 05 文档验收表里标“你”的检查；结果按用户说的照实记进 `docs/tests.md`。
- 改了 `calc` 的输出时，transcript 测试会失败并列出差别。确认新的输出是有意的，再用 `CALC_UPDATE_TRANSCRIPTS=1 ctest --preset debug -R transcript` 更新，并读一遍 `git diff`。

## Git 自动同步

远程仓库：https://github.com/Gavin20080521/AS_CSC_FINAL（公开，默认分支 `main`）。

每完成一个独立的功能或 Bug 修复，按顺序自动执行「验证 → 提交 → 推送」。不用等用户提醒，也不用再征求同意。

**什么算完成**

- 一个任务达到 `docs/03-roadmap.md` 里的完成标准，或者一项独立的修复、文档或配置改动做完，或者用户明确说这一项完成了；并且下面的验证全部通过。
- 用户还在写、没写完的代码不提交。拿不准算不算完成时，先问用户。
- 一个提交只做一件事。不提交半成品，也不把一件事拆成琐碎的小提交。

### 1. 验证（全部通过才能提交）

在仓库根目录运行。

1. 编译和测试
   - 有 `CMakePresets.json` 之后（T0.2 起）：

     ```bash
     cmake --preset debug
     cmake --build --preset debug
     ctest --preset debug
     ```

   - 在那之前：对本次改动的每个 `.cpp` 文件做编译检查，要求零错误、零警告：

     ```bash
     clang++ -std=c++23 -Wall -Wextra -Wpedantic -fsyntax-only <文件>
     ```

2. 代码检查
   - 暂存之后运行 `git diff --cached --check`，不能有空白错误或冲突标记。
   - 有 `.clang-format` 之后（T0.3 起）：对改动的 C++ 文件运行 `clang-format --dry-run --Werror <文件>`。本机的 clang-format 在 `/opt/homebrew/opt/llvm@21/bin/`，不在 PATH 上。
3. 敏感信息检查（暂存之后）
   - 用 `git diff --cached --stat` 看文件清单：不能有 `.env*`、`*.pem`、`*.key`、证书、凭据文件，或其他不该公开的文件。
   - 下面的命令必须没有输出：

     ```bash
     git diff --cached | grep -nE 'PRIVATE[ ]KEY|gh[pousr]_[A-Za-z0-9]{36}|github_pat_[A-Za-z0-9_]{20,}|sk-[A-Za-z0-9_-]{20,}|AKIA[0-9A-Z]{16}'
     ```

     （`PRIVATE[ ]KEY` 这样写，是为了让这一行本身不被自己匹配。）
   - 再读一遍暂存的 diff，确认没有密码、令牌或不应公开的个人信息。

任何一步失败：不提交、不推送。先修复；修不好就停下来，把失败的命令和输出告诉用户。

### 2. 提交

- 按路径暂存本次改动的文件：`git add <路径>…`。不用 `git add -A` 或 `git add .`，不用 `-f` 强行加入被忽略的文件。
- 与本次改动无关的修改和未跟踪文件保持原样，在汇报里说明。
- 提交信息用英文，准确描述这次改动：
  - 标题用祈使句，首字母大写，结尾不加句号，不超过 72 个字符。例如 `Add number literal lexer with table-driven tests`、`Fix right associativity of ^ in the Pratt parser`。
  - 空一行后写正文：为什么改、改了什么、跑了哪些验证。
  - 末尾保留 Claude Code 的 `Co-Authored-By` 署名行。
  - 不写 `update`、`fix bug`、`wip`、时间戳这类含糊的信息。
- 总是新建提交。已经推送的提交不 amend、不 rebase、不 squash。

### 3. 推送

- 先运行 `git fetch origin`，再用 `git status -sb` 确认当前分支和远程的关系。
- 只把当前分支推送到 `origin` 上的同名分支：已有上游时用 `git push`，新分支用 `git push -u origin <当前分支>`。
- 推送被拒（远程有新提交）时：用 `git pull --rebase` 把本地还没推送的提交接到远程之后，重新验证，再推送。有冲突就停下来报告，不替用户决定保留哪边的代码。
- 推送成功后，在汇报里写出提交的短哈希和链接 `https://github.com/Gavin20080521/AS_CSC_FINAL/commit/<哈希>`。

### Worktree

- 判断方法：`git rev-parse --git-dir` 的输出里有 `/worktrees/`，就是在 worktree 里。按桌面端目前的设置，新会话的 worktree 建在 `.claude/worktrees/` 下，分支名形如 `claude/<名字>`。
- 在 worktree 里：只提交、推送这个 worktree 自己的开发分支（`git push -u origin <分支>`）。不切换到 `main`，不合并到 `main`，不推送到 `main`。
- 要合并到 `main` 时先问用户。用户同意后，按用户选的方式合并，例如开 Pull Request，由用户在 GitHub 上合并。
- 不在 worktree 里、当前分支是 `main` 时：直接推送到 `origin/main`。

### 禁止

- 强制推送（`--force`、`-f`、`--force-with-lease`、以 `+` 开头的 refspec）、删除远程分支、`git push --mirror` 和 `git push --prune`。
- 提交密钥、令牌、密码、`.env` 文件、私钥和证书，以及不应公开的个人信息。
- 未经用户同意：合并到 `main`；推送到当前分支以外的远程分支；删除、重置或强制移动其他分支；运行 `git reset --hard`、`git clean`、`git checkout -- .` 等会丢掉未提交改动的命令。
- 认证失败时，不在命令或文件里写入令牌。先用 `gh auth status` 检查；需要重新登录时，请用户自己运行 `gh auth login`。

### 权限配置

`.claude/settings.local.json`（只在本机，不提交）配好了对应的权限：上面流程里的常规 Git 命令不再弹确认；强制推送、删除远程分支、`git add -f` 被 deny 规则直接拦下；合并、rebase、`reset --hard`、删除分支、`commit --amend` 每次都要用户确认。`.worktreeinclude` 让新建的 worktree 自动复制这个文件。
