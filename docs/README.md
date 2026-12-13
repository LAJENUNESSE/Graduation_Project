# 项目文档

首次构建和运行请从 [项目 README](../README.md#build) 开始。

### SPH 研究结案（2026-12-13）

本项目结束 WCSPH 性能低谷与粒子空间布局研究，以及连续仿真中的局部性维护研究。前者保留已测场景下的性能观察，低谷的微架构成因仍未确定。后者在所测两张显卡和三条轨迹上均未优于 Full Hot 基线。

结合已有研究和本项目的实验结果，目前没有找到值得继续投入、能稳定超过基线的新方法。两条路线停止追加实验，保留代码、原始数据与复现记录。引擎进入维护阶段，毕业论文保持定稿。

| 任务 | 入口 |
| --- | --- |
| 构建并运行引擎单元测试 | [测试指南](TEST_GUIDE.md) |
| 启动局域网双玩家演示，验证网络同步 | [网络同步测试](server/testing.md)、[服务器架构](server/architecture.md)、[网络协议](server/protocol.md) |
| 启用 Vulkan，了解后端功能覆盖 | [Vulkan 后端使用指南](vulkan-migration/README.md) |
| 运行流体计算基准，汇总实验结果 | [流体计算基准](../benchmark/README.md)、[实验规范](fluid-compute-benchmark-spec.md) |
| 生成 Windows 安装包 | [安装器构建](../installer/README.md) |
| 生成论文配图或预览讲解视频 | [论文图表](thesis/figures/scripted/README.md)、[Remotion 视频工程](../remotion/README.md) |
| 阅读引擎教材 | [教材大纲](../book/OUTLINE.md)、[教材编写指南](../book/WRITER_GUIDE.md) |
| 查阅设计背景与项目历史 | [架构决策](decisions/README.md)、[Vulkan 迁移路线图](vulkan-migration-roadmap.md)、[Vulkan 迁移记录](vulkan-migration/SPEC.md)、[AI 辅助开发档案](ai-dev-history/README.md) |
| 查阅早期测试引入记录 | [首批测试的 PR 说明](archive/unit-test-bootstrap-pr.md) |
| 查阅学校论文模板与表格 | [学校模板归档](archive/thesis-templates/) |
