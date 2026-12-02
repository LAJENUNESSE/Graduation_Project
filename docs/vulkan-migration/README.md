# Vulkan 后端使用指南

Vulkan 是编辑器的可选后端，运行时目标为 Vulkan 1.2。Windows 构建使用 Vulkan SDK 1.4 系列，并需要驱动支持 Vulkan 1.2。

## Windows 构建与启动

按 [项目构建说明](../../README.md#build) 准备 VS 2022 Build Tools、vcpkg 和 Git 子模块。安装 Vulkan SDK 后，确认当前终端能够读取 `VULKAN_SDK`。构建依赖 Vulkan Memory Allocator 头文件，运行时 GLSL 编译和 SPIR-V 反射分别使用 `shaderc_combined` 和 `spirv-cross-core`。

在仓库根目录的 PowerShell 中运行：

```powershell
& "C:/Program Files (x86)/Microsoft Visual Studio/2022/BuildTools/Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/cmake.exe" --preset vs2022-vulkan
& "C:/Program Files (x86)/Microsoft Visual Studio/2022/BuildTools/Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/cmake.exe" --build build --config RelWithDebInfo --target Editor
./build/Editor/RelWithDebInfo/Editor.exe --vulkan
```

`vs2022-vulkan` 与 `default` 预设共用 `build/`，切换预设后需重新配置和构建。使用带 Vulkan 支持的构建时，直接启动 `Editor.exe` 会使用默认的 OpenGL 后端。

## 功能覆盖

- 已接入编辑器视口、PBR 与 IBL、GPU 粒子、SPH 流体模拟、屏幕空间流体渲染和实体拾取。
- 地形网格绘制与 SSAO 在 Vulkan 路径中仍会跳过。需要这些功能时使用 OpenGL 后端。
- GitHub Actions 的 [Windows Vulkan 任务](../../.github/workflows/build.yml) 验证构建。运行时可通过 `ENGINE_VULKAN_VALIDATION=1` 启用验证层。

迁移期间的实现进度和设计决策见 [迁移记录](SPEC.md) 和 [原始路线图](../vulkan-migration-roadmap.md)。
