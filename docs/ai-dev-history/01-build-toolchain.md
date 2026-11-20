# 构建、依赖与工具链：问题-决策记录

> **覆盖时间段**：2026-02-27 → 2026-08-29（语料内最早命中 2026-02-27 的「我已完成手动编译」，最晚 2026-08-29 的 MSBuild `Path/PATH` 冲突复现）
> **语料来源**：`.tmp/ai-history-corpus/topics/01-build-toolchain-part1.md`（**593 条**）与 `-part2.md`（**412 条**），合计 **1005 条**命中；其中 `codex` 873 条、`claude-code` 132 条。交叉检索 `.tmp/ai-history-corpus/messages.jsonl`（15681 条）、git 提交历史，以及仓库**现值**文件（`CMakePresets.json`、`CMakeLists.txt`、`cmake/*.cmake`、`.github/workflows/*.yml`、`AGENTS.md`、`CLAUDE.local.md`）。
> **体例**：每条含 **现象 / 根因 / 决策 / 原因 / 引证**。引证 ID 原样抄自分片标题（`来源/会话前8位/序号`），并标注大致日期。凡语料未直接证实、由仓库文件或提交历史推断的结论，统一标注「（推测）」。
> **重要前提**：本项目 2026-02 主要走 **Linux/VM + Ninja + vcpkg**；2026-02-27 才第一次把工程搬到 Windows 手动编译（用「VS 生成工具 2022 Release-amd64」），此后才逐步长出 `default` / `vs2022-cuda` / `vs2022-vulkan` / `vs2022-benchmark` 这套 preset。**构建命令与路径一律以 `AGENTS.md`、`CLAUDE.local.md` 现值为准**——语料里出现的 `clion` preset 已经不存在（现值只有 `clion-debug` / `clion-release`）。
>
> **关于文中的提交哈希**：本文引用的哈希**原样抄自语料**。其中一部分（`e6d48b4`、`f97a7b1`、`94a9659`、`9709f8c`、`67f54b3`、`9d5d453`）在**当前仓库里已经解析不到**——因为 2026-07-19 做过一次「24 个提交说明重写 + 重建」（语料 `codex/019f7ab6/0026` 记录：「已完成从 `29f4e564...` 开始的全部 24 个提交说明重写…新起始提交：`cad70c4`…新旧文件树哈希完全一致，代码内容未变化」）。这些哈希的价值在于**定位当时那次会话的动作**，而不是 `git show`。仍能解析的哈希（`dce9827`、`924f40b`、`74aa1d8`、`108fa70`、`6aae7da`、`bb374a7`、`760c4d5`、`c8513d3`、`5530b5d`、`e71ea47` 等）已逐个核对存在。

---

## 目录

- [一、Windows 工具链定位：「不许搜索路径」是怎么变成硬纪律的](#一windows-工具链定位不许搜索路径是怎么变成硬纪律的)
- [二、preset 体系：从「写死本机」到 `VCPKG_ROOT` + 分层继承](#二preset-体系从写死本机到-vcpkg_root--分层继承)
- [三、MSBuild 的 `Path/PATH` 冲突：一条贯穿半年的环境债](#三msbuild-的-pathpath-冲突一条贯穿半年的环境债)
- [四、生成器差异与编译提速](#四生成器差异与编译提速)
- [五、中文字面量、编码与乱码](#五中文字面量编码与乱码)
- [六、依赖双轨：vcpkg manifest + git submodule](#六依赖双轨vcpkg-manifest--git-submodule)
- [七、CMake target 与源文件注册纪律](#七cmake-target-与源文件注册纪律)
- [八、编译 / 链接错误档案](#八编译--链接错误档案)
- [九、警告策略与 sanitizer](#九警告策略与-sanitizer)
- [十、CI：从「只有 Windows」到矩阵化，再到主动砍矩阵](#十ci从只有-windows到矩阵化再到主动砍矩阵)
- [十一、脚本、IDE 集成与打包](#十一脚本ide-集成与打包)
- [十二、遗留问题](#十二遗留问题)

---

## 一、Windows 工具链定位：「不许搜索路径」是怎么变成硬纪律的

### 1.1 cmake 不在全局 PATH，必须用 VS Build Tools 内置绝对路径

**现象**
模型在 Windows 上第一次要编译时直接报「当前环境没有 `cmake` 命令，无法在这里完成编译验证」；普通 PowerShell 里 `cmake` 也不在 `PATH`。

**根因**
这台机器的 cmake 是**随 Visual Studio Build Tools 安装的组件**，藏在 `...\Visual Studio\2022\BuildTools\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe`，安装器从不把它加进系统 `PATH`。用户此前一直在 Linux 开发，Windows 只是「过来编译测试做性能分析」的临时环境，所以没配过 PATH。

**决策**
在 `CLAUDE.local.md` / `AGENTS.md` 里把**唯一正确路径**写死，直接完整路径调用：

```bash
"C:/Program Files (x86)/Microsoft Visual Studio/2022/BuildTools/Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/cmake.exe" --preset default
"C:/Program Files (x86)/Microsoft Visual Studio/2022/BuildTools/Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/cmake.exe" --build build --config RelWithDebInfo --target Editor
```

**原因**
这是被「每次编译都要试好几次」逼出来的。用户原话：「这个图片上面的东西是我自己编译的时候用的，我现在还需要确认一下在终端，也就是你编译的时候，是如何进行的…**因为每次编译的时候都要尝试好几次**」。

**引证**
- `claude-code/9a7822ea/0005`（2026-03-04，「每次编译的时候都要尝试好几次」）
- `claude-code/9a7822ea/0007`（2026-03-04，给出 `C:\Dev\Tools\vcpkg` 路径）
- `codex/019cbc0c/0090`（2026-03-05，「当前环境没有 `cmake` 命令」）
- `codex/019ce580/0075`（2026-03-13，「普通 PowerShell 里没有 `cmake`，我改用已知的 VS 自带路径再验证一次，不额外改环境」）
- `claude-code/4edd477c/0001`（2026-05-17，用户任务描述里已写「构建命令（cmake/clang-format 不在 PATH，必须用完整路径）」——5 月已是共识）

---

### 1.2 「禁止 find / where 搜索 cmake」：搜索会把审批流拖死

**现象**
模型为找 cmake 写了一条兜底搜索：

```bash
ls "/c/Program Files (x86)/Microsoft Visual Studio/2022/"*/Common7/.../cmake.exe 2>/dev/null \
  || ls /c/Users/*/scoop/apps/cmake/*/bin/cmake.exe 2>/dev/null \
  || ls /c/msys64/ucrt64/bin/cmake.exe 2>/dev/null \
  || find /c/ -maxdepth 5 -name "cmake.exe" -type f 2>/dev/null | head -5
```

用户当场反问：「我们这里不是已经写的很清楚了吗？为什么还是有上面那种需要我批准的权限需求？」

**根因**
`find /c/ -maxdepth 5` 这种全盘扫描会被权限/沙箱策略判定为越界读，**每触发一次就要人点一次批准**；而且搜出来的可能是 scoop / msys64 里另一份 cmake，版本与 MSVC 工具集不匹配，反而制造新的错配。

**决策**
`AGENTS.md` / `CLAUDE.local.md` 现值写成显式禁令：

> **⚠️ 禁止使用 `find`/`ls`/`where`/`which` 等命令搜索 cmake 路径。** 下方路径是唯一正确路径，直接复制使用即可。

同规则适用 clang-format：`".../VC/Tools/Llvm/bin/clang-format.exe" -i path/to/file.cpp`。

**原因**
这条规则的本质不是「怕麻烦」，而是**把不确定性从运行时挪到文档里**：既然只有一份 cmake 是对的，就让文档承担「定位」，模型只负责「复制」。副作用是审批次数显著下降。

**引证**
- `claude-code/1ce36bb0/0000`（2026-03-04，贴出 `ls ... || find /c/` 命令并质疑为何还要批准）
- `claude-code/429dca76/0005`（2026-03-04，「广播一下 cmake 不在全局 PATH 中，需使用 VS Build Tools 内置路径」）
- `claude-code/429dca76/0004`（2026-03-04，「广播一下 Windows 的编译是如何实现的」）
- `claude-code/9a7822ea/0010`（2026-03-04，「像这种编译的权限可以开发给 Claude code 吗？」）

---

### 1.3 MINGW Bash 里 `CMAKE="..." && "$CMAKE"` 会展开成空字符串

**现象**
用户在 Git Bash(MINGW) 里习惯先赋变量再调用（`CMAKE="C:/Program Files.../cmake.exe"`）。配合 `&&` 与管道（如 `2>&1 | tail -30`）时变量展开为空，最终表现为 `: command not found`——冒号前是空的，正是「变量值为空」的指纹。

**根因**
MINGW 下变量赋值与命令组合、「赋值 + `&&` + 管道」的解析时机不一致，赋值只在当前命令环境里生效，不延续到同一行后续命令；再叠加路径里的空格与括号，问题被放大。

**决策**
现值规范明文禁止：

> **⚠️ 禁止使用 `CMAKE="..." && "$CMAKE"` 变量模式。** MINGW Bash 中变量赋值 + `&&` + 管道会导致变量展开为空字符串（`command not found`），必须直接写完整路径。

**原因**
一次踩坑、永久写进规范。用户在同一时期反复用这条变量写法分享编译命令，而一旦真的执行就空——所以选择最笨但最稳的做法：**每条命令都写完整路径**。

**引证**
- `claude-code/429dca76/0005`（2026-03-04，用户广播的正是 `CMAKE="..."` 写法）
- `claude-code/73b020b9/0004`（2026-03-04，CUDA 路径 + 同样的 `CMAKE="..."` 写法）
- 规则文本本身见仓库现值 `AGENTS.md`、`CLAUDE.local.md`

---

### 1.4 从「口头广播」到「写进仓库规范」的分层

早期这些约束只存在于对话里（用户说「广播一下」），每次新开会话模型都要被重新纠正一遍。决策是沉淀到仓库文件并**分层放**：`AGENTS.md` 放完整构建命令/禁令/target 列表（所有 agent 读）；`CLAUDE.md` 的 Windows 段指向 `CLAUDE.local.md`；`CLAUDE.local.md`（**不入库**）放本机私有路径与个人偏好；工作流类约定（提交前 clang-format、频繁提交）进 `CLAUDE.md`。

分层的关键理由是：「这台机器上 cmake 在哪」属于机器人人异的信息，正好由不入库文件承接；而「禁止 find」「禁止变量模式」这类**通用反模式**必须进 `AGENTS.md` 才能被所有 agent 看到。这条分层自 2026-03 之后没再变。

**引证：** `codex/019cbc0c/0001`（2026-03-05，用户 IDE 里同时开着 `CLAUDE.md` 与 `CLAUDE.local.md`）、`codex/019d1f4d/0222`（2026-03-24，「更新一下 AGENTS.md，说明一下如何编译，具体参考 CLAUDE.md 看看，**更新之前尝试一下编译指令**」）、`codex/019d1f4d/0236`（2026-03-24，先跑一遍编译确认产物到 `build/Editor/RelWithDebInfo/Editor.exe`，再更新 `AGENTS.md`）

---

## 二、preset 体系：从「写死本机」到 `VCPKG_ROOT` + 分层继承

### 2.1 vcpkg 是从「手动装包失败」倒逼出来的

**现象**
2026-02-28 为接音频库，先后试 `scoop install openal-soft`（找不到 manifest）、手动下载又太慢，最后才讨论「改 CMake 用 vcpkg 或 find_package」。

**根因**
Windows 上没有系统级包管理（这台机器当时连 `winget`/`choco`/`scoop` 都不齐），`openal-soft` 这类库既没有官方安装包也不好手工放。

**决策**
引入 vcpkg，但**目录不放项目里**（用户明确「`C:\Dev\Tools` 这个文件夹，别放 `C:\Dev\vcpkg`」）；依赖用 **manifest 模式**（`vcpkg.json`）声明，不靠临时 `vcpkg install`。

**原因**
manifest 的好处是「配置即安装」：`cmake --preset ...` 一跑，vcpkg 按 `vcpkg.json` 自己装。代价是**不能临时装单个包**——2026-03-26 想补 Vulkan 时踩到了：「`vcpkg` 是 manifest 模式，不能临时装单包。我要把 `vcpkg.json` 增加 `vulkan` 依赖，再跑一次 preset，让 CMake 自动触发安装。」

**引证**
- `claude-code/cf7da334/0019`（2026-02-28，「改 CMake 用 vcpkg 或 find_package — 需要先装 vcpkg？…还是和我原来一样，直接从 Github 拉下来？」）
- `claude-code/cf7da334/0021`（2026-02-28，「`C:\Dev\Tools` 这个文件夹，别放 `C:\Dev\vcpkg`」）
- `claude-code/9a7822ea/0006`（2026-03-04，「我记得之前是 VS 2022 的 build tools 来着，后面添加新功能了就换的 vcpkg？」）
- `codex/019d290b/0340`（2026-03-26，manifest 模式不能临时装单包的结论）

---

### 2.2 把机器绑定从共享 preset 里赶出去（`VCPKG_ROOT`）

**现象**
`CMakePresets.json` 里直接写死 `C:/Dev/Tools/vcpkg/scripts/buildsystems/vcpkg.cmake`——这个**入库文件**于是只能在这台机器上用。

**根因**
最初「能跑就行」，把本机路径写进了共享 preset，典型技术债。

**决策**
两条路摆出来，用户选了「先配 `VCPKG_ROOT` 环境变量，再改共享 preset」：

```powershell
[Environment]::SetEnvironmentVariable("VCPKG_ROOT", "C:\Dev\Tools\vcpkg", "User")
```

然后把 4 处硬编码（`default` / `clion` / `clion-release` / `clion-debug`）统一换成 `"CMAKE_TOOLCHAIN_FILE": "$env{VCPKG_ROOT}/scripts/buildsystems/vcpkg.cmake"`。

**原因**
另一条路（生成不入库的 `CMakeUserPresets.json` 承接本机路径）更「局部安全」，但用户选了更标准的那条——**同机其他项目也能复用这个环境变量**。前提是环境变量真生效，所以先让用户验证 `$env:VCPKG_ROOT` 与 `Test-Path "$env:VCPKG_ROOT\scripts\buildsystems\vcpkg.cmake"`。此前出现过一次 MINGW 误判：用户在 Git Bash 里敲 `$env:VCPKG_ROOT` / `Test-Path` 得到 `bash: :VCPKG_ROOT: command not found`、`bash: Test-Path: command not found`——**那只是 PowerShell 语法敲进了 Bash**，不是环境变量没配。这条误判几乎导致「改走 CMakeUserPresets」的错误决策。

**引证**
- `codex/019cc166/2152`（2026-03-09，MINGW 里敲 PowerShell 语法导致的 `command not found`）
- `codex/019cc166/2153`（2026-03-09，看到 PowerShell 结果后判定「你本机没有配置 `VCPKG_ROOT`」并要求用户选方案）
- `codex/019cc166/2155`（2026-03-09，两方案对比，当时推荐 `CMakeUserPresets.json`）
- `codex/019cc166/2156`（2026-03-09，用户选「先配置 `VCPKG_ROOT`，再改共享 preset」）
- `codex/019cc166/2158`（2026-03-09，`$env:VCPKG_ROOT` → `C:\Dev\Tools\vcpkg`、`Test-Path` → `True`）
- `codex/019cc166/2162`（2026-03-09，「把硬编码 `C:/Dev/Tools/vcpkg/...` 全部替换成 `$env{VCPKG_ROOT}/...`」）
- `codex/019cc166/2167`（2026-03-09，明确只改这 4 处）；`codex/019cc166/2168`（同日，用户确认 `cmake-build-clion` 正常）；提交 `760c4d5`（2026-03-09，`build: 使用 VCPKG_ROOT 解除共享预设的机器绑定`）

### 2.3 共享 preset 改成分层继承（2026-03-16）

**现象**
preset 涨到十几个后，每个都重复写 `generator` / `binaryDir` / toolchain，改一处要改十处。

**决策**
抽出隐藏基类（`quality-defaults` / `quality-sanitizers` / `vcpkg-base` / `system-deps-base` / `ninja-relwithdebinfo` / `windows-vs2022`），具体 preset 只 `inherits` + 覆盖差异字段；同时「移除明显的 IDE 模板残留」。

**原因**
原话：「把共享 preset 改成分层继承，移除明显的 IDE 模板残留，并补一个 Linux 的 ASAN/UBSAN CI 分支。根 CMake 也会默认打开严格 warning 策略，这样不依赖特定 CI 参数。」——即**让质量门槛由构建系统承担，而不是由某条 CI 参数承担**。

**引证**
- `codex/019cf4b7/0093`（2026-03-16，分层继承 + 移除 IDE 模板残留 + 补 Linux ASAN/UBSAN 分支）
- `codex/019cf4b7/0157`（2026-03-16，提交 `9709f8c`，改动含 `CMakePresets.json` / `cmake/ProjectWarnings.cmake` / `Engine/CMakeLists.txt` / `.github/workflows/build.yml`）

---

### 2.4 preset 清单（仓库现值，不是语料值）

现值 `CMakePresets.json`（version 3）共 **6 个隐藏基类 + 10 个可用 preset**：

| preset | 生成器 / 目录 | 关键 cache 变量 | 说明 |
|---|---|---|---|
| `default` | VS 17 2022 / `build/` | 继承 `quality-defaults` + `vcpkg-base` | Windows 开发与 CI 默认 |
| `vs2022-vulkan` | 同上 | `ENGINE_ENABLE_VULKAN=ON` | 需 Vulkan SDK 1.4+ |
| `vs2022-cuda` | 同上 | `ENGINE_ENABLE_CUDA=ON`、`CMAKE_CUDA_ARCHITECTURES=86` | 标注「实验性」 |
| `vs2022-benchmark` | 同上 / **`build-benchmark/`** | Vulkan + CUDA + `VULKAN_SDK` 环境变量 | 论文实验专用，不入 CI |
| `linux-default` | Ninja / `build/` | `RelWithDebInfo` | Linux CI |
| `linux-sanitize` | Ninja / `build/` | `ENGINE_ENABLE_ASAN=ON` + `ENGINE_ENABLE_UBSAN=ON` | Linux 质量门槛 |
| `linux-system` | Ninja / `build/` | `CMAKE_MODULE_PATH=cmake/` | 用系统 FFmpeg/OpenAL |
| `macos-default` | Ninja / `build/` | 同上 | 保留但 CI 不跑 |
| `clion-debug` | Ninja / `cmake-build-debug/` | `CMAKE_BUILD_TYPE=Debug` | CLion |
| `clion-release` | Ninja / `cmake-build-release/` | `CMAKE_BUILD_TYPE=RelWithDebInfo` | CLion |

> 两处「语料 ≠ 现值」：① 早期语料里的 `clion` 预设已不存在；② 早期语料提到的 `windows-ninja` preset **至今没落地**（见 §12）。

**引证：** 仓库现值 `CMakePresets.json`（全部 16 条的 `name`/`inherits`/`binaryDir`/`cacheVariables`）；语料侧对照见 §2.2（`codex/019cc166/2167`，改 preset 时「名字、二进制目录、构建类型都没改」）与 §2.3（`codex/019cf4b7/0093`，分层继承改造）

---

### 2.5 论文实验为什么要有独立 `build-benchmark/`

**现象**
开发用的 `Editor.exe` 一直开着，重新编译时 MSBuild 无法覆盖可执行文件。

**决策**
给论文三后端实验单独一个 preset `vs2022-benchmark`，输出到 `build-benchmark/`。

**原因**
原话：「为了不打断你正在运行的编辑器…这样开发构建和三后端实验构建互不覆盖，也更适合后续反复跑矩阵。」同一条决策顺手解决了 `LNK1168`（无法覆盖正在运行的 exe）。

**引证**
- `codex/019f791d/0217`（2026-07-19，独立 `build-benchmark/` 的理由）
- `codex/019f791d/0226`（2026-07-19，独立目录首次配置识别到 CUDA 13.1 / Vulkan SDK 1.4.341 / vcpkg 依赖）
- `codex/019f791d/0255`（2026-07-19，独立目录完整构建成功，「没有再受到正在运行的开发版 Editor 锁定影响」）
- `codex/019f791d/0151`（2026-07-19，`LNK1168`：`Editor.exe` 正在运行导致产物无法覆盖）

---

## 三、MSBuild 的 `Path/PATH` 冲突：一条贯穿半年的环境债

### 3.1 现象、原始错误与处置

**现象**
构建「已进入 MSBuild」但真正编译前就失败：

```text
MSB6001
System.ArgumentException: 已添加项。字典中的关键字:“Path”所添加的关键字:“PATH”
```

**根因**
进程环境里**同时存在 `Path` 与 `PATH`**（Windows 环境变量名大小写不敏感，但 .NET 字典按大小写敏感处理），MSBuild 拉起 `CL.exe` 前读环境字典就抛异常。这是**宿主环境注入**的结果，不是项目配置问题；后来进一步定位到「用户级、系统级都重复」。

**决策**
不修机器配置，而是**在构建进程里做一次无副作用的环境去重**再跑同一条命令。先后试过：同进程内移除重复项、`cmd /c` 包一层规避 PowerShell 大小写冲突、`[System.Diagnostics.ProcessStartInfo]` + `ArgumentList` 显式构造、`cmd /c ""<VsDevCmd.bat>" -arch=x64 && "<cmake>" ..."` 先进开发者环境，最后稳定成 `Start-Process ... -Environment @{ Path = $env:PATH }`。

**原因**
「环境噪音」和「代码问题」必须分开，否则每轮修复都没法判断真伪。原话：「这不等于代码本身的编译错误」「构建已经进到 MSBuild 了，说明工具链路径没问题」。

**引证**
- `codex/019cc166/0156`（2026-03-06，第一次遇到，改用 `cmd /c` 排除大小写冲突干扰）
- `codex/019cc166/0168`（2026-03-06，「卡在环境问题：`MSB6001`（`Path/PATH` 重复键冲突），不是代码语义错误」）
- `codex/019cc166/0177`（2026-03-06，「不再是 `LNK2019`，而是你环境外的 `PATH/Path` 变量冲突导致的 `MSB6001`」）
- `codex/019cc166/1986`（2026-03-09，首个错误不是源码编译错误，而是 `MSB6001` + `已添加项。字典中的关键字:“Path”…`）
- `codex/019cc166/1990`（2026-03-09，同一现象复述，并明确「这轮我不打快照」）
- `codex/019d1f4d/0215`（2026-03-24，「用户级、系统级都重复」）
- `codex/01a03733/0062`（2026-08-25，同一现象仍在，是 `Path/PATH` 最早与最晚两次命中的后一次）

---

### 3.2 它对工作流造成的真实损失

多个会话里模型明确写下「这轮我不打快照」「没法给你可信的构建结果」，把验证责任交回用户手动。由此定下纪律：**环境问题导致的构建失败不等同于代码失败**，此时要 ① 明确写出阻塞原因与可复现命令，② 允许「静态自检 + 交给用户本机编译」作为降级路径，③ 在提交信息/pipeline 里如实记录「未完成构建验证」。

这条纪律是为了防止「构建失败但硬着头皮提交」，把坏中间态当成可回滚快照。

**引证：** `codex/019cc166/1990`（2026-03-09，「已经做到『待你本机编译验证』的状态了，还不能打快照」）、`codex/019cf474/0158`（2026-03-16，把超时与编译错误区分开：「编译已经越过 `Engine`，进入 `Editor` 源文件编译了，只是 120 秒超时不够」）、`codex/019cf4b7/0107`（2026-03-16，用户问「不行我手动编译，之后给你结果呢？」→ 降级路径被正式接受）、`codex/019ce580/0075`（2026-03-13，「我改用已知的 VS 自带路径再验证一次，不额外改环境」）

---

## 四、生成器差异与编译提速

### 4.1 VS 生成器必须 `--config`，输出路径多一层

**现象**
Linux/Ninja 下 `cmake --build build --target Editor` 就够；Windows/VS 生成器下不加 `--config` 会报错或产出到意料之外的目录。

**决策**
`AGENTS.md` 现值写成显式注意：「Linux/Ninja 输出路径无配置子目录，Windows/VS 生成器输出路径含 `RelWithDebInfo/` 子目录。两个 preset 的输出目录相同（`build/`），切换 preset 后需重新配置但构建/运行路径不变。」

即：`build/Editor/Editor`（Linux）↔ `build/Editor/RelWithDebInfo/Editor.exe`（Windows）。

**原因**
这套 preset 有意让 Windows 与 Linux 共用 `build/`，路径心智负担小；代价是**必须记住配置子目录这一层差异**，否则会「编译成功但跑的是旧 exe」——语料里真出现过「我好像一直跑的是 6 号的那个程序」。

**引证**
- `codex/019d1f4d/0236`（2026-03-24，产物落在 `build/Editor/RelWithDebInfo/Editor.exe`）
- `codex/019d1f4d/0230`（2026-03-24，「Windows 构建改为固定 `cmake.exe` 全路径写法」「明确 VS 生成器必须带 `--config RelWithDebInfo`」）
- `claude-code/553427b2/0010`（2026-03-05，用户怀疑「我跑的其实是原来那个程序」）

---

### 4.2 `/MP`：Windows 上真正吃到收益的那一项

**现象**
用户抱怨「编译很慢，能不能开多核编译？」；在 VS Code + CMake Tools 下观察到「构建很慢，CPU 占用也不高」。

**根因**
项目只有 `Engine` 开了 `target_precompile_headers`（PCH），**没有 `/MP`**；`vcxproj` 里看不到 `MultiProcessorCompilation`。

**决策**
`CMakeLists.txt` 加开关并默认开启：

```cmake
option(ENGINE_ENABLE_MSVC_MP "Enable /MP for MSVC C/C++ compilation" ON)
if(MSVC AND ENGINE_ENABLE_MSVC_MP)
    add_compile_options($<$<COMPILE_LANGUAGE:C>:/MP> $<$<COMPILE_LANGUAGE:CXX>:/MP>)
endif()
```

**原因**
`/MP` 纯收益且无语义风险。验证方式很硬：**直接检查生成的 `Engine.vcxproj` / `Editor.vcxproj` 有没有 `MultiProcessorCompilation=true`**，而不是看 CPU 占用。

**引证**
- `codex/019d29aa/0041`（2026-03-26，体检：`/MP` 没开、PCH 开了、本地 sccache/ccache 没开但 CI 开了）
- `codex/019d29aa/0061`（2026-03-26，「`vcxproj` 已确认出现 `MultiProcessorCompilation=true`，说明 `/MP` 已生效」）
- `codex/019d29aa/0065`（2026-03-26，提交 `94a9659`，新增两个开关）
- `claude-code/46fd98fb/0000`（2026-03-11，「我怀疑他不是并行构建的项目，是单线程构建的」）

---

### 4.3 sccache / ccache：装了，但 VS 生成器下不生效（未收口）

**现象**
装上 sccache 0.14.0（scoop）、`CMakeCache.txt` 也写进了 launcher，但 `sccache --show-stats` 始终为 0，`SCCACHE_ERROR_LOG` 不产生日志。

**根因**
当前用 `Visual Studio 17 2022` 生成器，**它不会稳定触发 compiler launcher**（`CMAKE_CXX_COMPILER_LAUNCHER` 在这套 MSBuild 流程里实际没被调用）。

**决策**
保留自动探测（`find_program(ENGINE_COMPILER_CACHE_PROGRAM NAMES sccache ccache)`，只在用户未手动指定 launcher 时写入）；**明确不把 sccache 命中率当作「优化是否生效」的判据**，`/MP` 才是主收益；提出后续方案「加一个 `windows-ninja` preset 切到 Ninja」才能稳定吃到缓存。

**原因**
原话：「工具已安装成功，但在当前 VS 生成器流程下缓存并未生效」——为不自欺，把「已安装 ≠ 已生效」写清楚，而不是继续调参数。这也是 §12 里仍挂着的遗留项。

**引证**
- `codex/019d29aa/0002`（2026-03-26，内存盘讨论：HDD 1.5~3x、SATA SSD 10%~30%、NVMe 0~15%，建议优先编译链优化）
- `codex/019d29aa/0004`（2026-03-26，「通常没必要折腾内存盘…更值得优先做的是：1. 开并行编译（`/MP`）2. 用预编译头（`PCH`）3. 上 `sccache/ccache`」）
- `codex/019d29aa/0072`（2026-03-26，本机无 `sccache` 也无 `winget/choco/scoop` → 改走官方发布包/scoop）
- `codex/019d29aa/0111`（2026-03-26，「CMake 能检测到 sccache，但你当前用的 `default`（`Visual Studio 17 2022`）生成器实测没有真正调用到 sccache」）
- `codex/019d29aa/0113`（2026-03-26，整理成「上下文 / 做过的优化 / 验证结果 / 如何使用」四段，并建议切 Ninja）

---

### 4.4 PCH 的现状

`PCH` 目前只在 `Engine`（`target_precompile_headers`）和测试的 `EngineTestCore` 上启用，`Editor` 没有。早期 `AGENTS.md` 有一句相关约束：「`engpch.h` 由构建系统注入，除非必要不要手动补 include」——即 PCH 被视为**构建系统职责**，业务代码不感知。

**引证：** `codex/019d29aa/0013`（2026-03-26，「确实没有 `/MP` 和编译缓存设置」）、`codex/019d29aa/0018`（2026-03-26，「`PCH` 目前只在 `Engine` 上启用」）、`codex/019d29aa/0041`（2026-03-26，最终结论）、`codex/019cc1f9/0000`（2026-03-06，`AGENTS.md` 里「`engpch.h` 由构建系统注入」的原始条目）

---

## 五、中文字面量、编码与乱码

### 5.1 `/utf-8`：必须按语言限定，否则会喂给 nvcc

**现象（第一层）**
2026-03-16 把默认严格 warning 打开后，VS + CUDA 构建直接失败——`/W4 /WX` 被透传进 `nvcc` 成了非法参数。

**决策（第一层）**
`cmake/ProjectWarnings.cmake` 按 `C / CXX / CUDA` 分流，CUDA 走 `-Xcompiler` 包装：`$<$<COMPILE_LANGUAGE:CUDA>:-Xcompiler=/W4>`。

**现象（第二层）**
修完 warning 后，`InteropDemo/CMakeLists.txt` 里 `/utf-8` 没有限定语言，同样被传给 `nvcc` 成为非法参数。

**决策（第二层）**
同样改成只对 C++ 生效。**现值** `CMakeLists.txt` 能看到演进结果：

```cmake
# MSVC: treat source and execution charset as UTF-8 so Chinese literals work correctly
target_compile_options(Engine PRIVATE $<$<COMPILE_LANGUAGE:CXX>:/utf-8>)
$<$<COMPILE_LANGUAGE:CUDA>:--compiler-options=/utf-8,/Zc:preprocessor,/wd4505>
```

**原因**
`/utf-8`、`/Zc:preprocessor`、`/W4`、`/WX` 都是**宿主编译器**参数，`nvcc` 不认识；必须要么用 `-Xcompiler=` 打包，要么用生成器表达式限定语言。这条是从「整条 CUDA 构建链被打红」里学到的。

**引证**
- `codex/019cf4b7/0110`（2026-03-16，「`/W4 /WX` 被直接透传进了 `nvcc` 命令行，导致 CUDA 编译参数非法」）
- `codex/019cf4b7/0117`（2026-03-16，「warning 规则按 `C/CXX/CUDA` 分流」）
- `codex/019cf4b7/0122`（2026-03-16，「把 `utf-8`、`/Zc:preprocessor` 和已知的 `C4505` 屏蔽合并到同一条 `nvcc -> host compiler` 透传里」）
- `codex/019d290b/0348`（2026-03-26，「`InteropDemo/CMakeLists.txt` 里 `/utf-8` 没有限定语言，导致传给 `nvcc` 成了非法参数」）
- 仓库现值：`CMakeLists.txt`、`Editor/CMakeLists.txt`

---

### 5.2 `u8"中文"` 在 C++20 是 `char8_t[]`：语料无引证，只有仓库主张

**现象（诚实记录）**
任务清单提到「`u8"中文"` 在 C++20 是 `char8_t[]`」。但我在 **1005 条主题分片 + 15681 条 `messages.jsonl` 全量**里检索 `char8_t`、`u8"`、`u8R"`、`std::u8`、`执行字符集`、`C2001`、`C4819`，**零命中**；仓库 `Engine/`、`Editor/`、`Sandbox/`、`Server/`、`tests/` 源码里也**没有任何 `u8"` 字面量**。

**目前能证实的只有两件事**
1. 仓库现值 `CMakeLists.txt` 的注释明确写着「MSVC: treat source and execution charset as UTF-8 so Chinese literals work correctly」，且 `Engine` / `Editor` / `ImGuiColorTextEdit` 都加了 `/utf-8`；
2. `docs/ai-dev-history/README.md` 的「高频复用结论 Top 10」第 3 条声称：「`u8"中文"` 在 C++20 是 `char8_t[]`，项目统一用 MSVC `/utf-8` + 普通字符串字面量」。

**结论**
「项目统一用普通字符串字面量 + `/utf-8`」**有代码与 CMake 证据**；而「因为 `u8` 会变成 `char8_t[]` 所以禁止用 `u8`」这条因果链**目前只见于仓库自己写的总结，语料里没有对应的踩坑记录**。本文只承认前半句，后半句标注为「仓库文档主张，语料未直接证实」。（推测：这条约束来自 agent 的知识陈述，被用户接受并写进 README，而不是一次真实的编译报错。）

**引证**
- 仓库现值：`CMakeLists.txt`（`/utf-8` 与注释）、`Editor/CMakeLists.txt`
- `docs/ai-dev-history/README.md` §高频复用结论 Top 10 第 3 条
- 语料侧间接证据：`codex/019cc1f1/0000`（2026-03-06，`AGENTS.md` 写「Windows + MSVC 场景需确保 `/utf-8` 编译选项有效」）
- `codex/019cc1f9/0000`（2026-03-06，「保持 `/utf-8` 生效（如 CMake 已统一处理，不重复改动）」）

---

### 5.3 早期 Windows 控制台的 GBK 乱码（保留原样）

**现象**
中文日志在控制台/构建输出里变成乱码。语料保留两类原始样本。

场景打开失败的终端日志（用户粘贴，原样保留）：

```text
[17:05:46] ENGINE: TerrainMeshGenerator: 鐢熸垚瀹屾瘯, 楂樺害鍥?256x256, 3 绾?LOD
[17:05:48] APP: Failed to load scene from 'C:\Dev\Workspace\C++\Graduation_Project\assets\scenes\缁帒鐡欏ù瀣槸.scene': bad file
```

MSBuild 输出（用户粘贴，原样保留）：

```text
[build] 閫傜敤浜� .NET Framework MSBuild 鐗堟湰 17.14.40+3e7442088
[build] C4100: 'transform': 鏈�寮曠敤鐨勫弬鏁� [...\Engine.vcxproj]
```

> 说明：这些乱码是 **UTF-8 字节被按 GBK 解码**（或反向）产生的，不是源码里真的写成了这些字符。按本系列体例保留原样，不做「通顺化」。

**根因与决策**
早期构建/运行终端用 GBK 代码页，而日志文本按 UTF-8 输出；模型后来用 `chcp 65001` 做单次探测。决策是不把「控制台乱码」当功能缺陷修（明确「可见的小问题只有日志中文编码乱码（非功能问题）」），但**源码/资源文件的编码必须对齐**（`/utf-8` 保证编译器按 UTF-8 读源码），PowerShell 脚本则要单独确认字节编码（§11.2）。

**引证**
- `codex/019cc166/0276`（2026-03-06，「可见的小问题只有日志中文编码乱码（非功能问题）」）
- `codex/019cc166/2540`（2026-03-10，用户贴出 `鐢熸垚瀹屾瘯` / `缁帒鐡欏ù瀣槸.scene` 原始日志）
- `claude-code/4d6135bb/0001`（2026-03-23，用户贴出 `閫傜敤浜� .NET Framework MSBuild 鐗堟湰` 原始构建输出）
- `codex/019cd7a1/0011`（2026-03-10，探测命令里显式 `chcp 65001 > $null` 后再跑 `rg`/`nvcc --version`）

---

### 5.4 中文路径打不开场景：`YAML::LoadFile(path.string())`

**现象**
`文件 -> 打开场景` 选中文文件名的 `.scene` 时打不开，日志 `Failed to open scene file '...\缁帒鐡欏ù瀣槸.scene': bad file`。

**根因（两层）**
① `FileDialogs.cpp` 返回的是**窄字节路径**，后续 `SceneSerializer` 当成 UTF-8 / `std::filesystem::path` 用，中文就断了；② 即使路径正确，`SceneSerializer` 还在用 `YAML::LoadFile(path.string())`，这条在 Windows 中文路径下不稳。

**决策**
把整条链改成「宽路径 / UTF-8 归一化」：`PathUtils` 补 UTF-8 ↔ Windows 路径转换（`ResolvePath()` 对 `std::string` 不再走错误的窄字节构造）；`SceneSerializer::Deserialize()` 改为 `std::ifstream(resolvedFilepath)` + `YAML::Load(input)`；`tinyfiledialogs` 在 Windows 下显式保持 `tinyfd_winUtf8 = 1`；`AssetBrowserPanel` 的 Windows Shell 调用改宽字符路径。

**原因**
这条被归类为**构建/工具链问题而不是渲染问题**，因为根因是「字符集边界没对齐」，属于同一类债。

**引证**
- `codex/019cc166/2540`（2026-03-10，用户报告「打开场景有问题…而且打不开」+ `clion-asan-debug` 预设也编译不了）
- `codex/019cc166/2546`（2026-03-10，「问题在 `FileDialogs.cpp` 返回的是窄字节路径」）
- `codex/019cc166/2564`（2026-03-10，「`SceneSerializer` 还在用 `YAML::LoadFile(path.string())`」）
- `codex/019cc166/2600`（2026-03-10，四处改动清单 + 验证方法）
- `codex/019cc166/2606`（2026-03-10，「`tinyfiledialogs` 在 Windows 下显式保持 `tinyfd_winUtf8 = 1`」）
- `codex/019cc166/2618`（2026-03-10，提交 `924f40b`）

---

### 5.5 窗口标题乱码：`PropertiesPanel` 的「属性」

属性面板窗口标题显示为乱码，直接把标题改回 `属性`。这类「UI 文案被编码污染」在 2026-03 的批量文本替换里出现过多次（与 §7.3 同源），属于编辑器批量修改的副作用，改回去即可。

**引证：** `codex/019cc166/2421`（2026-03-09，「`PropertiesPanel` 的窗口标题乱码已经改回 `属性`」）

---

## 六、依赖双轨：vcpkg manifest + git submodule

### 6.1 为什么是「双轨」

**现状（仓库现值）**

| 来源 | 依赖 |
|---|---|
| `vcpkg.json`（manifest，`builtin-baseline` 锁定） | `asio`（override 1.32.0）、`ffmpeg`、`openal-soft`、`lua` |
| `.gitmodules`（多数 `shallow = true`） | `glfw`（指向 fork）、`glm`、`spdlog`、`entt`、`yaml-cpp`、`imguizmo`、`stb_image`、`imgui`（`branch = docking`）、`assimp`、`bullet3` |

**决策**
数学/基础库走 vcpkg（能二进制缓存、能锁 baseline）；需要**改源码或跟进分支**的库走 submodule 源码包含（assimp / bullet3 属编译期深度参与，imgui 要 docking 分支）。

**原因**
被现实逼出来的折中：一边是 vcpkg 的 ffmpeg / openal-soft 二进制省事，一边是 assimp/bullet3 必须跟源码走。代价被师兄一句话点破（§6.3）。

**引证**
- `claude-code/cf7da334/0019`（2026-02-28，起点：vcpkg 还是直接从 GitHub 拉）
- `codex/019cc1f9/0000`（2026-03-06，`AGENTS.md` 写「首次拉取或三方缺失时先执行 `git submodule update --init --recursive`」）
- `codex/019cd6e2/0021`（2026-03-10，用户指出「`Engine` 还是静态库，再被 `Editor` 和 `Sandbox` 链接」的边界事实）

---

### 6.2 子模块初始化与 `git -C <绝对路径>` 约定

**现象**
`vendor/assimp` 长期处于「脏状态」，几乎每个会话都要先声明「我不会动它」，否则很容易把用户未提交的改动卷进提交；跨目录执行 git 命令又会受当前工作目录影响。

**决策**
首次拉取统一 `git submodule update --init --recursive`（CI 加 `--depth 1` 浅克隆提速）；涉及子模块状态查询时用 **`git -C <仓库绝对路径>`**，不依赖 `cd`。

**原因**
「脏状态」是事实常态（用户会临时改 vendor 做实验），所以工作流选择**显式隔离**而不是要求用户清理。`git -C` 则为了绕开「当前目录失效/被移动」这类偶发问题——2026-08 真出现过一次工作目录失效，排查建议第一条就是 `git -C "C:\Dev\Workspace\C++\Graduation_Project" status`。

**引证**
- `codex/019cc166/0136`（2026-03-06，开分支时刻意避开用户已有的 `vendor/assimp` 脏状态）
- `codex/019cc166/0994`（2026-03-06，「工作区现在只剩你原本的 `vendor/assimp` 脏状态」）
- `codex/01a03c58/0018`（2026-08-26，终端启动失败排查第一条即 `git -C "C:\Dev\..." status`，并给出 `safe.directory` 兜底）
- 交叉检索 `messages.jsonl`：`git -C vendor/assimp status --short`（2026-03-13 起）、`git -C 'C:\Dev\...' status --short`（2026-03-23 起大量使用）
- 仓库现值：`.github/workflows/*.yml` 的 `git submodule update --init --recursive --depth 1`

---

### 6.3 依赖膨胀被质疑，以及当时的回应

**现象**
2026-03-15 用户转述师兄的批评：「看看你那 `vcpkg.json`：ffmpeg, openal-soft, 还有 submodule 里的 assimp, bullet3… 这哪是游戏引擎，这分明是包管理器全明星阵容。**新成员 clone 下来先跑 `setup.ps1`，然后祈祷网速给力**，否则一整天就耗在下载编译上了。万一哪个库版本更新 break 了 API，你这项目直接瘫痪…」

**决策（当时的应对方向）**
① 用 vcpkg 的 `builtin-baseline` 锁版本（此前已做，CI 也靠它修）；② 提供 `setup.ps1` 一键脚本 + README 免责声明（「首次构建需下载约 x GB 依赖库，建议使用高速网络或代理」）；③ 承认 submodule 侧**没有等价的版本锁定机制**，是真实缺口。

**原因 / 争议点**
vcpkg 有 baseline，submodule 只有 commit pin（gitlink），升级靠人肉 `git submodule update --remote`——所以「assimp 更新了你跟进吗」这个问题当时**没有被真正解决**，只被记录。

**引证**
- `claude-code/1c3ecf93/0000`（2026-03-15，师兄的批评原文 + 「看看这玩意咋处理」）
- `claude-code/1c3ecf93/0002`（2026-03-15，「你可以在 README 里加个免责声明：本项目依赖 xxx，首次构建需下载约 x GB 依赖库…」）
- `claude-code/fbb8e1fe/0000`（2026-03-15，「在 Alpine 上这些库可能全是静态链接 musl 版本…运行时直接 Illegal instruction」→ 引出 `ldd` 校验）
- `codex/019cf132/0101`（2026-03-15，提交清单里 `b52404a`/`9d5d453`「CI 添加 ccache 编译缓存」「CUDA 配置去硬编码 + CI ccache 加速」）

---

### 6.4 `builtin-baseline` 是 CI 修出来的

最早的 vcpkg manifest 没写 `builtin-baseline`，CI 上 vcpkg 不知道用哪个 registry 快照，直接失败；补 `builtin-baseline`，并在 CI 里按 `hashFiles('vcpkg.json')` 缓存 `build/vcpkg_installed`。

**引证：** 提交 `c8513d3`（2026-03-11，`fix: vcpkg.json 添加 builtin-baseline 修复 CI`）；仓库现值 `vcpkg.json`（`builtin-baseline: 62159a45e18f3a9ac0548628dcaf74fcb60c6ff9`）与 `.github/workflows/build.yml` 的 `Cache vcpkg packages` 步骤

---

## 七、CMake target 与源文件注册纪律

### 7.1 `LNK2019` 的真正原因：GLOB 漏收源文件

**现象**
新增 `CrashHandler.cpp` 后链接失败：`LNK2019: 无法解析的外部符号 CrashHandler::Install`。编译器日志里**根本没有编这个文件**。

**根因**
`Engine/CMakeLists.txt` 当时用 `file(GLOB_RECURSE ...)` 收源文件。已有 `build/` 树时 CMake 只在配置期重新 glob；新文件加进来**没有触发重新配置**，于是它既不在 `Engine.vcxproj` 里，也就不会被编译。

**决策**
① 立刻把该文件**显式**追加进 `Engine/CMakeLists.txt`；② 随后废弃整个 `GLOB_RECURSE` 体系，`Engine` 与 `Editor` 都改成**显式源文件清单**。

**原因**
原话：「问题不是 `CrashHandler` 代码本身，而是它没被 `Engine` 目标稳定收进来（GLOB + 已有 build tree 导致）」；彻底方案则是「把源码清单显式写死，避免以后『加文件但没注意构建变更』继续靠 GLOB 混过去」。

**引证**
- `codex/019cc166/0170`（2026-03-06，「根因是 `CrashHandler.cpp` 没被当前生成的 `Engine.vcxproj` 收进去（日志里也没编它）」）
- `codex/019cc166/0177`（2026-03-06，确认修改后 `LNK2019` 消失）
- `codex/019cc166/0183`（2026-03-06，提交 `f97a7b1` 显式追加源文件）
- `codex/019cc166/0995`（2026-03-06，「把 `Engine` 和 `Editor` 的 `GLOB_RECURSE` 收掉，改成显式源文件列表」）
- `codex/019cc166/1001` / `1004`（2026-03-06，只动两个 `CMakeLists`，重新配置编译确认没漏源文件）
- `codex/019cc166/1521`（2026-03-08，`GLOB_RECURSE` 已去掉，代表提交 `dce9827`）
- 提交 `dce9827`（2026-03-06，`重构：改用显式源文件列表替代 GLOB_RECURSE`）

---

### 7.2 「新源文件必须显式注册」成了固定动作

**现象**
后续每次「新增控制器 / 平台层文件 / 测试文件」都会撞同一件事：忘了加进 `CMakeLists.txt` 就编不过，或者 IDE 波浪线报错但编译能过。

**决策**
把「新增源文件要进 `CMakeLists.txt`」当成每个重构小步的收尾动作，提交前确认生成工程里真的包含它。

**典型案例**
`EditorSceneSession.cpp` 新增后立刻「构建接入新源文件：`Editor/CMakeLists.txt`」，并用 `list(APPEND EDITOR_SOURCES ...)` 保底；`EditorSceneContextController.cpp` 把「`.cpp`、`EditorLayer` 接线和 CMake 源列表一次补齐」；`VulkanExternalRuntime.cpp` 落地后「接到 `Engine/CMakeLists.txt`」并「重试把测试文件注册进 `tests/CMakeLists.txt`」；`tests/src/TestSDFMath.cpp` 没进 `EngineTests` 源列表 → VS Code `configurationProvider` 拿不到该 TU 的 include/define，报「已针对此翻译单元禁用波形曲线」。

**引证**
- `codex/019cc166/0241`（2026-03-06，新增 `EditorSceneSession` 并接入 CMake）
- `codex/019cc166/0300`（2026-03-06，「把新文件显式加入 `Editor/CMakeLists.txt`，保证不用重新生成也能编进去」）
- `codex/019d290b/0751`（2026-03-27，新增三个平台层文件并接到 `Engine/CMakeLists.txt`）
- `codex/019d290b/0781`（2026-03-27，把测试文件注册进 `tests/CMakeLists.txt`）
- `codex/019cfc20/0010`（2026-03-17，`TestSDFMath.cpp` 未在 `add_executable(EngineTests ...)` 里 → IntelliSense 报错）
- `codex/019cfc20/0006`（2026-03-17，确认顶层已开 `CMAKE_EXPORT_COMPILE_COMMANDS`，VS Code 用 cmake-tools 的 `configurationProvider`）

---

### 7.3 编辑器批量文本替换留下的「字面量换行」

**现象**
多次出现「编译报语法错误」但 diff 看不出问题——实际是替换脚本把换行写成了**字面量** `` `r`n ``，文件里真的出现了反引号 + `r` + `n` 三个字符。

**决策**
每次批量替换后先看 `git diff`，发现字面量立刻修；重要文件避免超长 patch，改「整文件重写」。

**原因**
这不是编码问题，而是**文本生成工具链**的问题。语料里同类事故至少 5 次（`EditorShell` 落盘、`Window.h`、`AssetBrowserPanel`、`SceneSerializer.cpp`、`PropertiesPanel` 系列）。

**引证**
- `codex/019cbc0c/0111`（2026-03-05，「PowerShell 替换把换行写成了字面量 `` `r`n ``，这会导致编译错误」）
- `codex/019cc166/0209`（2026-03-06，「我刚才做替换时把一处换行转义成了字面量」）
- `codex/019cc166/0510`（2026-03-06，「碰到了 PowerShell 对换行字面量的坑」）
- `codex/019cc166/0554`（2026-03-06，「`CMakeLists.txt` 被我那次字符串替换写进了反引号字面量」）
- `codex/019cc166/2590`（2026-03-10，「`SceneSerializer.cpp` 里有一处替换脚本留下了字面量换行符」）
- `codex/019d290b/0759`（2026-03-27，「改用一次性写入方式落盘，避免补丁器在超长 patch 上失败」）

---

### 7.4 target 边界：Engine 静态库 + 四个可执行体

**现象**
`Editor` 长期直接 `#include` `Engine/src` 内部头，并把 `Engine/src` 挂进自己的 include path，「Engine 的 usage requirements」形同虚设。

**决策**
分两步收：① 让 `Engine` 自己声明 `target_include_directories(... PUBLIC ...)` 与链接依赖，`Editor` 少直接扒 `Engine/src`；② `EditorLayer.h` 做编译期瘦身（从直接 include 17 个头 → 只留 `Core/Base.h`、`Core/Layer.h` + 一票前置声明，重成员改 `Scope<T>`，析构留在 `.cpp`）。

**原因**
收益是「降编译耦合 + 让它不容易再长回去」，风险远低于继续动运行时。

**引证**
- `codex/019cc166/2486`（2026-03-10，「`EditorLayer.h` 现在直接 `#include` 了 17 个头」）
- `codex/019cc166/2640`（2026-03-10，`EditorLayer.h` 不再 include 聚合头 `Engine.h`，只留 `Core/Base.h` / `Core/Layer.h` / `std::string`）
- `codex/019cc166/2641`（2026-03-10，瘦身余波：`Application::Get().Close()` 需显式补 `#include "Core/Application.h"`）
- `codex/019cc166/2511`（2026-03-10，「范围只限项目自有 target 和 preset，不碰 `vendor/`」）
- 仓库现值 `AGENTS.md`：**Build targets** = `Engine`（静态库）、`Editor`、`Sandbox`、`Server`（headless）、`EngineTests`

---

### 7.5 根 CMake 现在是 `LANGUAGES C CXX`

Linux CI 一开始编不过，根因是顶层 `project()` 没启用 C 语言，而 vcpkg 拉下来的依赖里有纯 C 代码（zlib 等）。改成 `project(GameEngine LANGUAGES C CXX)` 后通过。

**引证：** 提交 `108fa70`（2026-03-15，`修复：CMakeLists 启用 C 语言支持，修复 Linux Ninja 构建`）、`codex/019cf132/0101`（2026-03-15，同一修复在提交清单中列为第 19 条）、仓库现值 `CMakeLists.txt` 第 2 行

---

## 八、编译 / 链接错误档案

按「错误码 → 当时根因 → 当时处置」列，便于以后按码查。

| 错误码 / 现象 | 时间 | 根因 | 处置 |
|---|---|---|---|
| `C2672`（`entt::basic_storage_view` …） | 2026-03-06 | `size_hint()` 在当前 EnTT 配置（`swap_and_pop` 策略）下不可用 | 全改遍历计数；提交 `e6d48b4` |
| `LNK2019`（`CrashHandler::Install`） | 2026-03-06 | `GLOB_RECURSE` + 已有 build tree → 新文件未进 `Engine.vcxproj` | 显式追加（`f97a7b1`），随后全面改显式清单（§7.1） |
| `MSB6001` + `已添加项。字典中的关键字:“Path”` | 2026-03-06 → 2026-08-25 反复 | 进程环境同时存在 `Path` 与 `PATH` | 进程内环境去重 / `cmd /c` / `ProcessStartInfo`（§3） |
| 编译参数非法（`/utf-8`、`/W4 /WX` 传给 `nvcc`） | 2026-03-16 / 2026-03-26 | 宿主编译器 flag 未按语言限定 | 生成器表达式 + `-Xcompiler=` + `--compiler-options=` |
| `C4505` 被 `/WX` 升级为 error | 2026-03-16 | CUDA 13.1 头触发该 warning | CUDA sidecar 局部 `-wd4505` |
| `C1041`（无法打开程序数据库 `Engined.pdb`） | 2026-03-16 | Debug 并行编译多进程争用同一 PDB | MSVC `C/CXX` 显式加 `/FS` |
| `C4100` / `C4996` / `C4127` / `C4189` 一片 | 2026-03-16 | 打开 `/WX` 后现存 warning 债被升级成 error | 收回默认 `/WX`（staged rollout，§9.2） |
| `LNK1168`（无法覆盖正在运行的 `Editor.exe`） | 2026-07-19 | 开发版 Editor 一直开着 | 论文实验改用独立 `build-benchmark/`；不主动杀用户进程 |
| `0xC0000005`（访问冲突，运行期） | 2026-03-26 | InteropDemo 里 command pool 在被使用前未创建 | 调整初始化顺序 |
| 超时（120s 不足） | 2026-03-06 / 2026-03-16 | `Editor` 链偶发跑满 2 分钟以上 | 拉长超时后重跑，不视为失败 |

**引证**
- `codex/019cc166/0137`（2026-03-06，用户贴出 `Scene.cpp(591,9): error C2672`）
- `codex/019cc166/0138`（2026-03-06，定位为 `size_hint()` 与 `swap_and_pop` 不兼容）
- `codex/019cc166/0168`（2026-03-06，`e6d48b4` 修复 `size_hint`）
- `codex/019cc166/0177` / `0183`（2026-03-06，`LNK2019` → `f97a7b1`）
- `codex/019cf4b7/0119`（2026-03-16，`/WX` 作用在 CUDA 宿主阶段 + CUDA 13.1 触发 `C4505`）
- `codex/019cf4b7/0128`（2026-03-16，`C1041` 更像 PDB 竞争）
- `codex/019cf4b7/0131`（2026-03-16，给 `C/CXX` 加 `/FS`）
- `codex/019cf4b7/0140`（2026-03-16，列出 `C4100` / `C4996` / `C4127` / `C4189` / Bullet 老 warning）
- `codex/019f791d/0151`（2026-07-19，`LNK1168`）
- `codex/019d290b/0406`（2026-03-26，command pool 初始化顺序 bug）
- `codex/019cc166/1007`（2026-03-06，「构建超时了，不是失败」）
- `codex/019cf474/0158`（2026-03-16，「只是 120 秒超时不够」）

---

## 九、警告策略与 sanitizer

### 9.1 `/W4` + `/FS`，CUDA 走 `-Xcompiler`

仓库现值 `cmake/ProjectWarnings.cmake` 的 MSVC 分支给 `C`/`CXX` 各加 `/W4` 与 `/FS`，CUDA 用 `-Xcompiler=/W4`；`ENGINE_WARNINGS_AS_ERRORS` 打开时再追加 `/WX`（CUDA 为 `-Xcompiler=/WX`）。非 MSVC 分支用 `-Wall -Wextra -Wpedantic`，CUDA 走 `-Xcompiler=-Wall,-Wextra,-Wpedantic`。

`/W4` 严但可控，`/FS` 是 `/MP` 的配套（避免 PDB 争用）；CUDA 必须走 `-Xcompiler`，否则 nvcc 直接报参数非法（§5.1）。

**引证：** `codex/019cf4b7/0117`（2026-03-16，按 `C/CXX/CUDA` 分流）、`codex/019cf4b7/0131`（2026-03-16，`/FS`）、仓库现值 `cmake/ProjectWarnings.cmake`

---

### 9.2 `warnings-as-errors` 主动收回：从默认 ON 到默认 OFF

**现象**
把 `/WX` 设为默认后，主干上一大批现存 warning 全变成 error，正常构建直接打红。

**决策**
「`warnings-as-errors` 先不作为默认/共享 preset 打开…`/WX` 留作后续 warning 清债完成后的第二阶段。」

**原因**
原话：「当前主干确实还有一批现存 warning 债，强开只会把正常构建全部打红」——这是**主动的可回退决策**，不是修不好。语料还记录了另一个坑：即使 preset 关了，**VS Code 自己的配置命令又显式传了一次 `-DENGINE_WARNINGS_AS_ERRORS=ON`**，缓存里于是还开着。

**现值印证**
`quality-defaults` 里 `ENGINE_ENABLE_STRICT_WARNINGS=ON`、`ENGINE_WARNINGS_AS_ERRORS=OFF`；根 `CMakeLists.txt` 的 `option(ENGINE_WARNINGS_AS_ERRORS ... OFF)`。

**引证**
- `codex/019cf4b7/0135`（2026-03-16，「`warnings-as-errors` 先不作为默认/共享 preset 打开…`/WX` 留作后续 warning 清债完成后的第二阶段」）
- `codex/019cf4b7/0137`（2026-03-16，「把默认 `/WX` 收回成 staged rollout」）
- `codex/019cf4b7/0140`（2026-03-16，「不是 preset 本身的问题，是你这次 VS Code 配置命令里明确又传了一次 `-DENGINE_WARNINGS_AS_ERRORS=ON`」，并指出缓存位置 `build/CMakeCache.txt`）
- `codex/019cf4b7/0109`（2026-03-16，用户贴出的 VS Code 配置命令里确实带 `-DENGINE_WARNINGS_AS_ERRORS=ON`）

---

### 9.3 ASan 在 MSVC 上：从「链接期炸」改成「配置期拒绝」，再到删掉 preset

**现象**
共享 preset 里有 `clion-asan-debug`，点进去炸在链接阶段：`/fsanitize=address 不识别`、`clang_rt.asan_dynamic_runtime_thunk-x86_64.lib 找不到`。

**根因**
当前 MSVC 工具链**根本没有可用的 ASan 运行时**（缺 Visual Studio AddressSanitizer 组件）。这不是「ASan 不稳定」，是环境不具备。

**决策（两次迭代）**
① 第一版：在 `cmake/ProjectSanitizers.cmake` 里让 MSVC + `ENGINE_ENABLE_ASAN=ON` **配置阶段直接 `FATAL_ERROR`**，并提示「装 VS ASan 运行时或改用 Clang/LLVM」；② 第二版（用户反馈后）：**把这个 preset 从共享 `CMakePresets.json` 里整个删掉**，只保留底层 sanitizer 入口。

**原因**
第一版被用户判定为「坏 UX」：「『在 MSVC 上保留 `clion-asan-debug` 预设，再在配置阶段报不支持』对你来说就是坏 UX，不该让你点进去才发现不可用」。这条演进很有价值：**「明确报错」还不够，不该存在的入口就不该存在**。

**现值印证**
`cmake/ProjectSanitizers.cmake` 仍保留 MSVC 分支两条 `FATAL_ERROR`（UBSAN 与 ASan 各一条）；`CMakePresets.json` 中确实**没有** `clion-asan-debug`，但 `linux-sanitize` 仍在。

**引证**
- `codex/019cc166/2540`（2026-03-10，用户同时报告中文场景打不开 + `clion-asan-debug` 无法编译）
- `codex/019cc166/2541`（2026-03-10，「当前 MSVC 环境根本没有可用的 ASan runtime，需要改成配置期明确报错，不能让你跑到链接阶段才炸」）
- `codex/019cc166/2570`（2026-03-10，「我不准备在这里『硬把 ASan 跑起来』，那会变成环境折腾」）
- `codex/019cc166/2600`（2026-03-10，改为配置期报错，并点名两个具体症状）
- `codex/019cc166/2602`（2026-03-10，「在 MSVC 上保留预设、再在配置阶段报不支持…就是坏 UX」）
- `codex/019cc166/2606`（2026-03-10，「共享 preset 里不该继续暴露 `clion-asan-debug`」，已移除）；`codex/019cc166/2618`（同日，提交 `924f40b`，sanitizer 入口仍在 `ProjectSanitizers.cmake`）

---

### 9.4 Linux sanitizer CI：跑起来了，但失败过一次（未见修复引证）

2026-03-16 前后补了 Linux ASAN/UBSAN CI 分支；2026-03-19 的实际结果是 `Build / Linux (GCC + ASAN/UBSAN) (push) Failing after 6m`，同批 `Linux (GCC + CUDA)` 与 `Linux (GCC)` 均 Successful。

分片里只有 GitHub 的失败摘要，没有 ASan 报告正文，无法判断具体失败点。按事实标准只记录「失败存在」，不编造根因。（推测：与 `linux-sanitize` 预设下 `EngineTests` 链接 `-fsanitize=address` 的运行时查找问题同类，但**无引证**。）

**引证：** `codex/019cf4b7/0093`（2026-03-16，补 Linux ASAN/UBSAN CI 分支）、`claude-code/4941eb2b/0001`（2026-03-19，`Build / Linux (GCC + ASAN/UBSAN) (push) Failing after 6m`）

---

## 十、CI：从「只有 Windows」到矩阵化，再到主动砍矩阵

### 10.1 起点：只有 Windows job，每次 push 全量重编

**现象**
CI 每推送一次就把整棵树从头编一遍（Windows 单 job 约 9 分钟），且只在 Windows 上跑。

**决策/演进顺序**
① `paths-ignore` 跳过非代码文件（`**.md`、`docs/**`、`.gitignore` 等）；② 移除 feature 分支的 push 触发，避免与 PR 重复；③ 加 ccache；④ 加 Linux / Linux CUDA job；⑤ 把 Linux 两个 job 合并成 **matrix**；⑥ 构建后 `ldd` 校验动态链接；⑦ submodule 浅克隆（`--depth 1`）。

**原因**
用户原话：「我感觉这玩意设置的不是很合理，像我们这种提交根本不需要重新进行 Windows (MSVC) — 构建验证，是不是需要设置什么规则处理一下这玩意？」「我们只有 Windows 环境的构建，这个是不是在多端配合方面不是很合理？」

**引证**
- `claude-code/1969ae50/0007`（2026-03-15，质疑「这种提交不需要重新构建」）
- `claude-code/1969ae50/0012`（2026-03-15，「我们只有 Windows 环境的构建…是不是应该添加 Linux 和 Mac OS 的？」）
- `claude-code/1969ae50/0030`（2026-03-15，「这玩意每次 Push 都会重新从头编译，这啥情况？」）
- 提交：`84b2625`（2026-03-15，`paths-ignore`）、`a47598e`（2026-03-15，移除 feature 分支触发）、`b52404a`/`22b34a2`（2026-03-15，ccache）、`55ce31d`（2026-03-15，Linux + Linux CUDA job）、`a6cffb4`（2026-03-16，Linux 合并 matrix）、`b75839e`（2026-03-15，`ldd`/`otool`）、`aedfad6`（2026-03-15，submodule 浅克隆）

---

### 10.2 Linux CI 的三条连续失败与修复

**现象**
Linux job 起来后连续失败，三个修复提交的标题本身就写清了根因：`108fa70`「CMakeLists 启用 C 语言支持，修复 Linux Ninja 构建」、`962233d`「`ComponentMeta.h` 添加 `#include <cstdint>`，修复 GCC 编译」、`bb374a7`「Linux CI — 更新 CUDA toolkit 版本 + vcpkg bootstrap + 补齐 pkg-config」。

**决策**
顶层 `project(... LANGUAGES C CXX)`；显式 `#include <cstdint>`（不依赖预处理器巧合）；CI 里 `bootstrap-vcpkg.sh -disableMetrics || true` 并 `sudo apt-get install ... nasm autoconf automake libtool pkg-config`。

**原因**
Linux 没有 VS 那套「默认就带上」的隐式环境：头文件包含、C 语言启用、pkg-config 都得显式。这是「Windows 能过 ≠ Linux 能过」的经典样本。

**引证**
- `codex/019cf132/0101`（2026-03-15，提交清单第 18～21 条即上述三项）
- 仓库现值 `.github/workflows/build.yml`：`Install system dependencies` 与 `Bootstrap vcpkg` 步骤
- `claude-code/63d333e6/0002`（2026-07-06，「CI 失败是预存问题 把这个问题修复了」）

---

### 10.3 macOS / 其他发行版的尝试，以及「不再硬跑」的结论

**现象**
2026-03-15 一度加了 `macOS/Fedora/Alpine` 三平台 CI（提交 `e29f4b8`，同时修 ARM64 兼容性）。

**决策（后来的收敛）**
① **不通过 Alpine 偷偷验证**——用户明确要求：「写文档：在 README 里明确写『Linux 支持优先保证 Ubuntu LTS 和 Fedora 最新版，其他发行版欢迎提 PR』。这比你偷偷在 Alpine 上跑 CI 更有用。」② macOS 只做**编译验证**（OpenGL 4.1 上限，跑不了 CUDA），并给用户友好提示/指引 CrossOver。③ 现值保留 `macos-default`，但**当前 CI 不跑 macOS**。

**原因**
「Linux 世界最大的坑不是『能不能跑』，而是『换台机器还能不能跑』」——但覆盖所有发行版的成本高于收益，于是选择**写清支持边界**而不是假装全支持。

**引证**
- `claude-code/fe7dfd24/0001`（2026-03-15，要求覆盖 Debian/Ubuntu、RHEL/CentOS、musl、macOS）
- `claude-code/fe7dfd24/0002`（2026-03-15，同一诉求的完整版）
- `claude-code/fe7dfd24/0004`（2026-03-15，「为什么我没有在 `.github/workflows/cross-platform.yml` 看到 Ubuntu 和 Debian 呢？」）
- `claude-code/fe7dfd24/0013`（2026-03-15，README 写支持边界 + macOS fallback 指引）
- 提交 `e29f4b8`（2026-03-15，`feat: 跨平台 CI（macOS/Fedora/Alpine）+ 修复 ARM64 编译兼容性`）
- `claude-code/1969ae50/0013`（2026-03-15，「嗯？非 CUDA preset？我们不在 Linux 测 CUDA 吗？」）

---

### 10.4 `ldd` 校验：把「编译过」升级成「运行依赖完整」

师兄质疑「你的 CI 跑完编译后敢不敢 `ldd Editor` 看看有没有 not found？」→ CI 加一步显式检查，发现 `not found` 直接 `::error::` + `exit 1`。Linux 上「编译链接通过、运行时缺 .so」是跨平台工程最常见的事故，尤其 vcpkg triplet 与系统库混用时。

**引证：** `claude-code/fbb8e1fe/0000`（2026-03-15，师兄质疑 `ldd` 未跑）、提交 `b75839e`（2026-03-15，`ci: 构建后 ldd/otool 验证动态链接完整性`）、仓库现值 `.github/workflows/build.yml` 的 `Verify binary dependencies (ldd)` 步骤

---

### 10.5 ccache + CUDA：`CMAKE_CUDA_COMPILER_LAUNCHER` 被点名但只做了调研

用户提出「不通过 CMake 显式设置 `CMAKE_CUDA_COMPILER_LAUNCHER` 劫持 nvcc，ccache 对 `.cu` 命中率大概率是 0」，并明确「别改代码，调研就可以了」。最终 CI 只给 C/CXX 传 `-DCMAKE_C_COMPILER_LAUNCHER=ccache -DCMAKE_CXX_COMPILER_LAUNCHER=ccache`，`.cu` 的加速承认缺失。

**引证：** `claude-code/5132eca1/0000`（2026-03-15，要求只调研）、`claude-code/fbb8e1fe/0002`（2026-03-15，同一问题）、仓库现值 `.github/workflows/build.yml` 的 Configure 步骤---

### 10.6 反向操作：砍掉 CUDA 矩阵与 CodeQL

**现象/决策**
2026-04-01 有两个**减法**提交：`5530b5d ci: 移除 CI 中的 CUDA 构建矩阵`、`e71ea47 refactor: 移除 Vulkan 后端、CUDA-Vulkan 互操作、InteropDemo`（后者同时删掉了 `.github/workflows/codeql.yml`）。此前还有 `fe25304 ci: exclude vendor from CodeQL scanning`、`66059c2 ci: CodeQL 改为每周一定时扫描，不再阻塞 push/PR`。

**原因**
答辩取舍：「毕业设计可以做一定的取舍…不必将 Vulkan 构建加入 CI」。CI 矩阵从「多端全测」收敛回「Windows default + Windows Vulkan + Linux default + Linux sanitize」。

**引证**
- `codex/019f791d/0026`（2026-07-19，用户问是否砍掉「Vulkan 加入 CI / 新版本号 / 重做安装器与便携包」）
- `codex/019f791d/0027`（2026-07-19，「不必将 Vulkan 构建加入 CI」「不必统一新版本号、重新制作安装器和便携包」）
- 提交 `5530b5d`（2026-04-01）、`e71ea47`（2026-04-01）、`fe25304`（2026-03-27）
- 仓库现值 `AGENTS.md`：「当前构建矩阵为 Windows `default` 与 `vs2022-vulkan`、Linux `linux-default` 与 `linux-sanitize`…没有 CodeQL 工作流」

---

### 10.7 CI 现值快照（供对照）

仓库现值 `.github/workflows/` 只有三个文件：

| 文件 | 触发 | 内容 |
|---|---|---|
| `build.yml` | push/PR → `main`（`paths-ignore` 排除 `**.md`/`docs/**`/`.claude/**`） | 3 个 job：`Windows (MSVC)`、`Windows Vulkan (MSVC)`（装 Vulkan SDK 1.4.341.1）、`Linux (matrix: GCC / GCC + ASAN/UBSAN)`；Windows 编 `Engine`/`Server`/`Editor`；Linux 编 `Engine`/`Server`/`Editor`，sanitize 分支额外编 `EngineTests` + `ctest` + `ldd` |
| `release.yml` | tag `v*` | 校验 tag 版本 == `CPACK_PACKAGE_VERSION_*` == `installer/Editor.iss` 的 `MyAppVersion`，然后 CPack ZIP + Inno Setup + GitHub Release |
| `check-comment-language.yml` | PR 改 `*.cpp/*.h/*.glsl/*.md` | `python3 scripts/check_comments.py` |

**引证：** 仓库现值 `.github/workflows/{build,release,check-comment-language}.yml`；语料侧对照见 §10.1（矩阵演进顺序）、§10.3（macOS 不跑）、§10.6（CodeQL 已删）、§11.5（`release.yml` 的三处版本校验）

---

## 十一、脚本、IDE 集成与打包

### 11.1 `build.ps1` 的 `Green·` 事故

**现象**
一键构建脚本在**成功路径的最后一行**抛异常，导致「构建成功但脚本以失败退出」。

**根因**
`ForegroundColor` 参数被写成 `Green·`，末尾多了一个 U+00B7；PowerShell 无法绑定到 `ConsoleColor` 枚举，而脚本顶部 `ErrorActionPreference = Stop`，于是结束横线那一行直接抛错。

**决策**
删掉那个异常字符，并把这条记进代码审查结论（`P2`）。

**原因**
典型的「不可见字符污染」——与 §7.3 的字面量换行、§5.5 的标题乱码同源：**文本编辑通道引入了人类看不见的脏字符**。

**引证**
- `codex/019cf132/0100`（2026-03-15，审查结论 Finding 1：`build.ps1:147` 成功路径会在最后一行抛错）
- `codex/019cf132/0101`（2026-03-15，确认根因：`Green·` 末尾多 U+00B7）
- `codex/019cf132/0145`（2026-03-15，提交 `67f54b3`，四项修复之一即「`build.ps1` 末尾的异常字符删掉」）

---

### 11.2 `setup.ps1`：一键配置的边界，以及脚本自身的编码

**现象/演进**
① 2026-03-15 加了 `setup.ps1`（一键装依赖/初始化 submodule/配置），同期有 `build.ps1`；② 用户随即追问边界：「目前我们脚本能让『已配好环境的 Windows 开发机』基本一键把项目构建起来；但要说『任何 Windows 上一键跑起项目』，现在还差一截。对吧？」；③ 代码审查时发现 `setup.ps1` 里的中文读出来是乱码，于是做字节级验证：`[System.Text.Encoding]::UTF8.GetString($bytes[0..119])` 与 `GetEncoding(936)` 双路比对。

**决策**
承认脚本只能覆盖「工具已装齐」的机器；README 加免责声明（依赖体积/网络要求）。脚本编码问题通过**按字节判定实际编码**定位，而不是靠终端显示猜。

**引证**
- `claude-code/6a3c5bc7/0003`（2026-03-15，「Windows 添加一个一键补齐依赖关系并进行编译的脚本？」）
- `claude-code/f56d2315/0001`（2026-03-15，「要说『任何 Windows 上一键跑起项目』，现在还差一截…对吧？」）
- `codex/019cf132/0101`（2026-03-15，提交清单第 2 条 `a2c7c16 新增：setup.ps1`、第 10 条 `8cd53ac 新增：build.ps1`；以及 `setup.ps1` 中文乱码的字节级核查）
- 仓库现值：`setup.ps1`、`build.ps1` 均存在

---

### 11.3 VS Code / CLion 集成

**现象**
VS Code 里 `.cpp` 满屏红波浪线但能编译能运行（`c_cpp_properties.json` / Kit 没配好）、`CMake: Select a Kit` 找不到；CLion 里 `cmake-build-clion` 能构建但 `clion-asan-debug` 必炸（§9.3），换 preset 后需重载。

**决策**
让 CMake 导出 `compile_commands.json`（`CMAKE_EXPORT_COMPILE_COMMANDS ON`，现值仍在根 `CMakeLists.txt`），VS Code 走 cmake-tools 的 `configurationProvider`；明确「新文件没进 target → IntelliSense 报错是**配置问题不是代码问题**」；CLion 侧只保留能用的 preset。

**引证**
- `claude-code/aa509251/0000`（2026-03-04，「一直有一些报错，但是我编译的时候能通过，也能运行，是我没有设置 `.vscode/c_cpp_properties.json` 文件吗？」）
- `claude-code/aa509251/0002`（2026-03-04，「CMake: Select a Kit 这玩意没找到啊？」）
- `claude-code/441c81c1/0014`（2026-03-11，「为什么我在 VS code 构建不了呢？」）
- `codex/019cfc20/0010`（2026-03-17，未注册 TU → 波形线被禁用）
- `codex/019cc166/2601`（2026-03-10，CLion 构建输出 `Re-checking globbed directories...`，是当时还在用 GLOB 的证据）；`claude-code/5468afc1/0000`（2026-03-11，CLion 相关提问）

---

### 11.4 全量格式化 / clang-format 的落地

**现象**
`.clang-format` 存在但没人跑；一次全量格式化甚至把**两个 SPIR-V 头文件**也格式化了（二进制/生成产物不该被格式化）。

**决策**
① 在 `CLAUDE.md` / `AGENTS.md` 写死：提交前对本次改动的 `.h/.cpp` 跑 clang-format，**排除 `vendor/`**；② 批量命令固化为一条可复制命令（现值在 `AGENTS.md`）：

```bash
git diff --name-only --diff-filter=d HEAD | grep -E '\.(h|cpp)$' | grep -v '^vendor/' | xargs -r ".../VC/Tools/Llvm/bin/clang-format.exe" -i
```

③ `SortIncludes` 被单独讨论过（改了会不会影响编译）。

**原因**
格式化本身零风险，风险都在「范围」上——规则核心不是「要格式化」，而是**「只格式化你改过的、且不在 vendor 里的」**。

**引证**
- `claude-code/f00a519b/0003`（2026-03-11，「能帮我做一个 commit（如 `style: clang-format` 全量格式化）吗？」）
- `claude-code/1e574441/0000`（2026-03-17，「我的 CLAUDE.md 里面的频繁提交保存快照指令呢？补上，然后再加一条，提交代码之前使用 `.clang-format` 格式化代码」）
- `claude-code/708b5cec/0000`（2026-03-18，「调研一下如何使用 `.clang-format` 格式化代码，然后更新 CLAUDE.md 的说明」）
- `claude-code/bf78c023/0002`（2026-03-18，给出批量格式化 + 排除 `vendor/` 的命令形态）
- `claude-code/8a832c7e/0003`（2026-03-17，「`SortIncludes` 我改了，剩下的东西格式化了不会影响我代码编译运行吧？」）
- `claude-code/fd517ebb/0002`（2026-07-05，「两个 SPIR-V 头文件被 clang-format 格式化过」）
- 提交 `0d3db2e`（2026-03-11）、`b12a922`（2026-03-17）、`6b33af1`（2026-03-19）

---

### 11.5 打包：CPack + Inno Setup，以及「0.1.0 就够了」的取舍

**现象/事实**
仓库同时具备 CPack 便携 ZIP、Inno Setup 安装包（`installer/Editor.iss`）、GitHub Release 工作流。2026-07-19 复盘时确认「已有安装器、便携包、CI、发布工作流和 11 个演示场景」。

**决策**
**不**重做版本号、安装器与便携包。原话：「安装器也不是毕业设计的核心验收点。已有 `0.1.0` 安装包足以证明项目具备打包能力；答辩现场直接准备一个验证过的便携版本通常更稳。」

**现值（`release.yml` 的关键约束）**
打 tag 时必须三处版本号一致，否则直接失败：tag（去 `v` 前缀）、`CMakeLists.txt` 里的 `CPACK_PACKAGE_VERSION_MAJOR/MINOR/PATCH`、`installer/Editor.iss` 里的 `#define MyAppVersion`。然后 `cpack -G ZIP` 出便携包、`choco install innosetup` + `ISCC.exe installer\Editor.iss` 出安装包，最后 `softprops/action-gh-release` 上传两类资产。

**原因**
打包这条链的价值不在「能不能打」，而在**版本一致性校验**——它把「tag 打了但 exe 还是旧版本」这类事故挡在发布前。

**引证**
- `codex/019f791d/0024`（2026-07-19，「已有安装器、便携包、CI、发布工作流和 11 个演示场景」）
- `codex/019f791d/0026` / `019f791d/0027`（2026-07-19，取舍决定）
- `codex/019f791d/0986`（2026-07-19，收尾确认「Vulkan CI、安装器、便携包和版本号均按你的取舍没有做」）
- 仓库现值：`.github/workflows/release.yml`、`installer/Editor.iss`、根 `CMakeLists.txt` 的 install/CPack 段

---

### 11.6 CUDA 环境核实（写进 `AGENTS.md` 的那一轮）

用户要求「验证当前环境，将 CUDA 相关的内容加入 `AGENTS.md`」。不凭印象写，先实测 `nvcc --version`、`nvidia-smi`、`vswhere -latest -products * -format json`、逐个 `Test-Path` 候选 cmake/ninja 路径，然后才落笔。核实结果：CUDA Toolkit **13.1**、VS Build Tools 2022 **17.14**、MSVC **14.44.35207**、自带 CMake **3.31.6**、Ninja **1.12.1**；同时确认仓库当时**尚未启用 CUDA 语言**、没有 `.cu/.cuh`、没有 `find_package(CUDAToolkit)`。

**引证：** `codex/019cd7a1/0011`（2026-03-10，「当前 shell 里 `nvcc` 可用，但 `cmake`/`ninja` 不在 `PATH`」）、`codex/019cd7a1/0033`（2026-03-10，完整核实结论 + 在 `AGENTS.md` 三处补充 CUDA 约定）、`codex/019cd6e2/0021`（2026-03-10，用户补充：`FindCUDA` 已 deprecated，应用 first-class CUDA language / `FindCUDAToolkit`）

---

## 十二、遗留问题

按「至今仍未关闭」列，每条注明证据状态。

1. **`sccache` 在 VS 生成器下不生效，`windows-ninja` preset 至今没加。** 2026-03-26 已得出结论「切 Ninja 才能稳定吃到缓存」，并提过「我直接帮你加一个 `windows-ninja` preset」；**现值 `CMakePresets.json` 里没有这个 preset**（只有 `linux-*` 用 Ninja）。引证：`codex/019d29aa/0111`、`codex/019d29aa/0113`。

2. **`default` preset 的 description 与 cache 值自相矛盾。** 现值 `default` 的 `description` 写着「启用严格 warning 与 warnings-as-errors」，但它继承的 `quality-defaults` 里 `ENGINE_WARNINGS_AS_ERRORS=OFF`（来自 §9.2 的主动收回）。**描述没跟着改**，属于文档债。引证：`codex/019cf4b7/0135`、仓库现值 `CMakePresets.json`。

3. **`macos-default` 保留但 CI 不跑。** preset 里还写着「macOS CI 预设」，而 `build.yml` 没有任何 macOS job（`AGENTS.md` 也承认）。「保留但未验证」意味这个 preset 实际处于无人维护状态。引证：仓库现值 `CMakePresets.json` / `AGENTS.md`；`claude-code/fe7dfd24/0001`（当年确实想要 macOS 覆盖）。

4. **MSVC 上仍然没有可用的 ASan。** 现值做法是「配置期 `FATAL_ERROR` + 不提供 preset」，这是**止损**而非**解决**。真正可用需装 VS AddressSanitizer 运行时或切 Clang/LLVM，语料里没有后续动作引证。引证：`codex/019cc166/2600`、`codex/019cc166/2606`、仓库现值 `cmake/ProjectSanitizers.cmake`。

5. **`Path/PATH` 冲突从 2026-03-06 一直活到 2026-08-25。** 所有处置都是「进程内临时去重」，**从未真正清理用户级/系统级重复环境变量**。这意味着每个新会话都会重新遇到它一次。引证：`codex/019cc166/0168`（2026-03-06）→ `codex/019d1f4d/0215`（2026-03-24）→ `codex/01a03733/0062`（2026-08-25）。

6. **`u8"中文"` / `char8_t` 这条结论缺一次真实验证。** §5.2 已说明：语料零命中，只有仓库 README 的断言 + `/utf-8` 的实际配置。「不要用 `u8`」目前是信念而不是事故记录，建议要么补一条最小复现（C++20 + MSVC 下 `u8"中文"` 触发 `char8_t[]` 类型不匹配），要么把 README 那条改成更弱的表述。引证：`docs/ai-dev-history/README.md` Top 10 第 3 条；语料侧无引证。

7. **CI 里没有 CUDA job（2026-04-01 主动移除），CUDA 路径的回归只能靠本地。** 对一个「论文主实验是 CUDA sidecar」的项目，这是明显的验证缺口：CUDA 代码编不过时 CI 不会告诉你。引证：提交 `5530b5d`（2026-04-01）；`claude-code/246634fc/0001`（当年讨论过「windows-cuda 矩阵，CI +8–10 分钟」的方案 A/B，最终没做）。

8. **`linux-sanitize` 在 2026-03-19 的真实失败没有闭环记录。** 只留下 `Build / Linux (GCC + ASAN/UBSAN) (push) Failing after 6m` 一行，没有 ASan 报告正文，也没有「已修复」引证。现值 CI 里这一步仍在跑，状态未知。引证：`claude-code/4941eb2b/0001`。

9. **`/utf-8` 的「按语言限定」只在 `Engine` 上做了。** 现值 `Engine/CMakeLists.txt` 是 `$<$<COMPILE_LANGUAGE:CXX>:/utf-8>`，但 `Editor/CMakeLists.txt` 仍是裸 `target_compile_options(Editor PRIVATE /utf-8)`。当前 `Editor` 没有 `.cu` 源所以不炸，**一旦 Editor 接入任何 CUDA 源就会复现 §5.1 的非法参数问题**。（推测：这是遗留不一致，不是有意设计。）引证：仓库现值 `Engine/CMakeLists.txt` / `Editor/CMakeLists.txt`；`codex/019d290b/0348`。

10. **中文路径修复只覆盖「打开场景」这一条链，没有全量审计。** 当时修复集中在 `PathUtils` / `FileDialogs` / `SceneSerializer` / `AssetBrowserPanel`。是否还有别处用 `YAML::LoadFile(path.string())` 或窄字节路径构造（纹理、音频、脚本、视频），语料里没有系统性排查记录。（推测：其余资源加载链大概率同样脆弱，只是没被中文文件名触发。）引证：`codex/019cc166/2600`、`codex/019cc166/2618`。

11. **`vs2022-benchmark` 里写死了一个本机 Vulkan SDK 路径。** 现值该 preset 的 `environment` 是 `"VULKAN_SDK": "C:/Dev/Environments/VulkanSDK/1.4.341.1"`——这是**又一处机器绑定**，与 §2.2 刚清掉的 vcpkg 硬编码同类，只是在环境变量而不是 toolchain 上。（推测：因为该 preset 明确「不用于 CI」，暂时被接受。）引证：仓库现值 `CMakePresets.json`；`codex/019f791d/0226`。

---

## 附：本文引证的全部 ID（便于回查）

`claude-code/1c3ecf93/0000`、`claude-code/1c3ecf93/0002`、`claude-code/1ce36bb0/0000`、`claude-code/1969ae50/0007`、`claude-code/1969ae50/0012`、`claude-code/1969ae50/0013`、`claude-code/1969ae50/0030`、`claude-code/1e574441/0000`、`claude-code/246634fc/0001`、`claude-code/429dca76/0004`、`claude-code/429dca76/0005`、`claude-code/441c81c1/0014`、`claude-code/46fd98fb/0000`、`claude-code/4941eb2b/0001`、`claude-code/4d6135bb/0001`、`claude-code/4edd477c/0001`、`claude-code/5132eca1/0000`、`claude-code/5468afc1/0000`、`claude-code/553427b2/0010`、`claude-code/63d333e6/0002`、`claude-code/6a3c5bc7/0003`、`claude-code/708b5cec/0000`、`claude-code/73b020b9/0004`、`claude-code/8a832c7e/0003`、`claude-code/9a7822ea/0005`、`claude-code/9a7822ea/0006`、`claude-code/9a7822ea/0007`、`claude-code/9a7822ea/0010`、`claude-code/aa509251/0000`、`claude-code/aa509251/0002`、`claude-code/bf78c023/0002`、`claude-code/cf7da334/0019`、`claude-code/cf7da334/0021`、`claude-code/f00a519b/0003`、`claude-code/f56d2315/0001`、`claude-code/fbb8e1fe/0000`、`claude-code/fbb8e1fe/0002`、`claude-code/fd517ebb/0002`、`claude-code/fe7dfd24/0001`、`claude-code/fe7dfd24/0002`、`claude-code/fe7dfd24/0004`、`claude-code/fe7dfd24/0013`、
`codex/019cbc0c/0001`、`codex/019cbc0c/0090`、`codex/019cbc0c/0111`、`codex/019cc166/0136`、`codex/019cc166/0137`、`codex/019cc166/0138`、`codex/019cc166/0156`、`codex/019cc166/0168`、`codex/019cc166/0170`、`codex/019cc166/0177`、`codex/019cc166/0183`、`codex/019cc166/0209`、`codex/019cc166/0241`、`codex/019cc166/0276`、`codex/019cc166/0300`、`codex/019cc166/0510`、`codex/019cc166/0554`、`codex/019cc166/0994`、`codex/019cc166/0995`、`codex/019cc166/1001`、`codex/019cc166/1004`、`codex/019cc166/1007`、`codex/019cc166/1521`、`codex/019cc166/1986`、`codex/019cc166/1990`、`codex/019cc166/2152`、`codex/019cc166/2153`、`codex/019cc166/2155`、`codex/019cc166/2156`、`codex/019cc166/2158`、`codex/019cc166/2162`、`codex/019cc166/2167`、`codex/019cc166/2168`、`codex/019cc166/2421`、`codex/019cc166/2486`、`codex/019cc166/2511`、`codex/019cc166/2540`、`codex/019cc166/2541`、`codex/019cc166/2546`、`codex/019cc166/2564`、`codex/019cc166/2570`、`codex/019cc166/2590`、`codex/019cc166/2600`、`codex/019cc166/2601`、`codex/019cc166/2602`、`codex/019cc166/2606`、`codex/019cc166/2618`、`codex/019cc166/2640`、`codex/019cc166/2641`、`codex/019cc1f1/0000`、`codex/019cc1f9/0000`、`codex/019cd6e2/0021`、`codex/019cd7a1/0011`、`codex/019cd7a1/0033`、`codex/019ce580/0075`、`codex/019cf132/0100`、`codex/019cf132/0101`、`codex/019cf132/0145`、`codex/019cf4b7/0093`、`codex/019cf4b7/0107`、`codex/019cf4b7/0109`、`codex/019cf4b7/0110`、`codex/019cf4b7/0117`、`codex/019cf4b7/0119`、`codex/019cf4b7/0122`、`codex/019cf4b7/0128`、`codex/019cf4b7/0131`、`codex/019cf4b7/0135`、`codex/019cf4b7/0137`、`codex/019cf4b7/0140`、`codex/019cf4b7/0157`、`codex/019cf474/0158`、`codex/019cfc20/0006`、`codex/019cfc20/0010`、`codex/019d1f4d/0215`、`codex/019d1f4d/0222`、`codex/019d1f4d/0230`、`codex/019d1f4d/0236`、`codex/019d290b/0340`、`codex/019d290b/0348`、`codex/019d290b/0406`、`codex/019d290b/0751`、`codex/019d290b/0759`、`codex/019d290b/0781`、`codex/019d29aa/0002`、`codex/019d29aa/0004`、`codex/019d29aa/0013`、`codex/019d29aa/0018`、`codex/019d29aa/0041`、`codex/019d29aa/0061`、`codex/019d29aa/0065`、`codex/019d29aa/0072`、`codex/019d29aa/0111`、`codex/019d29aa/0113`、`codex/019f791d/0024`、`codex/019f791d/0026`、`codex/019f791d/0027`、`codex/019f791d/0151`、`codex/019f791d/0217`、`codex/019f791d/0226`、`codex/019f791d/0255`、`codex/019f791d/0986`、`codex/01a03733/0062`、`codex/01a03c58/0018`
