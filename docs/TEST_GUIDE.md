# 引擎测试指南

`EngineTests` 使用 GoogleTest，覆盖场景层级与世界变换、资源句柄与容器、事件与撤销历史、SPH 与 SDF 数学、流体基准数据，以及 CUDA 状态处理。测试目标通过仓库根目录的 CMake 配置启用，由 CTest 发现并运行。

## Windows（VS 2022）

先按 [项目构建说明](../README.md#build) 初始化子模块并配置 `VCPKG_ROOT`，然后在仓库根目录的 PowerShell 中运行：

```powershell
& "C:/Program Files (x86)/Microsoft Visual Studio/2022/BuildTools/Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/cmake.exe" --preset default -DBUILD_TESTING=ON
& "C:/Program Files (x86)/Microsoft Visual Studio/2022/BuildTools/Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/cmake.exe" --build build --config RelWithDebInfo --target EngineTests
& "C:/Program Files (x86)/Microsoft Visual Studio/2022/BuildTools/Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/ctest.exe" --test-dir build -C RelWithDebInfo --output-on-failure
```

## Linux（Ninja）

准备子模块、vcpkg 和系统依赖后，在仓库根目录运行：

```bash
cmake --preset linux-default -DBUILD_TESTING=ON
cmake --build build --target EngineTests
ctest --test-dir build --output-on-failure
```

要复现 [GitHub Actions 的 Linux sanitizer 测试](../.github/workflows/build.yml)，将配置预设换成 `linux-sanitize`，再执行同样的构建和测试命令。

## 筛选测试与排查

- 在 CTest 命令末尾加 `-N` 可列出已发现的测试，加 `-R 'SlotMap|AssetHandle'` 可筛选资源管理测试。
- 如果 CTest 未发现用例，请检查配置时是否启用了 `BUILD_TESTING`，以及 `EngineTests` 是否已为指定的构建配置成功编译。
- 首次配置测试目标时，CMake 通过 FetchContent 获取 GoogleTest。

## 网络同步与 GPU 实验

- [网络同步测试指南](server/testing.md) 提供协议冒烟和多终端演示步骤。运行协议冒烟脚本前，先用演示场景启动 `Server`。
- [流体计算基准](../benchmark/README.md) 提供 GPU 后端的运行时验证、性能矩阵与结果汇总步骤。
