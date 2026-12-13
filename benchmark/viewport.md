# 校园视口基准

在编辑器的「渲染设置 → 帧率控制」里选择跟随视口或固定分辨率。固定模式按指定像素渲染，再等比缩放到面板。OpenGL 在分配颜色附件时核对纹理实际尺寸。「不限帧基准模式」关闭 VSync 和软件限帧，取消勾选恢复原设置。设置只在当前会话生效。

## 复测

准备本地的 hue.scene 和它引用的 OBJ、MTL。这三份资源未随 Git 分发。从仓库根目录用 PowerShell 启动已构建的 OpenGL 编辑器，运行期间不要编辑场景、最小化或切换设置。

```powershell
$env:ENGINE_VIEWPORT_BENCHMARK = 'campus'
try {
    & ./build/Editor/RelWithDebInfo/Editor.exe --scene assets/scenes/hue.scene
} finally {
    Remove-Item Env:ENGINE_VIEWPORT_BENCHMARK
}
```

程序在控制台输出本次 Performance CSV 路径，跑完自动退出。用实际路径替换下方文件名。汇总表保存在原日志旁。

```powershell
uv run --no-project python benchmark/viewport_report.py logs/perf_YYYYMMDD_HHMMSS.csv
```

相机位于 (240, 240, 340)，看向原点，Y 轴朝上。先测 180 帧 720p、144 FPS 上限，随后关闭限帧，依次测试 720p、1080p、1440p、2160p，再逆序重复。每段预热 120 帧、测 600 帧、留 8 帧回收时间戳。脚本检查帧序、分辨率、时间戳与提交量。汇总时合并两轮帧时间，平均 FPS 用总帧数除以总秒数。

## 指标

- 帧时间取主循环相邻起点差，含交换、调度及限帧等待。统计的是编辑器循环速率，无法反映显示器实际显示了多少帧。
- 性能监控面板按最近 300 帧滚动统计，分辨率变化后重置。1% Low 为最慢 1% 帧的平均耗时换算的 FPS，P95 和 P99 取最近秩。脚本按整段样本重新计算。
- Frame_GPU_ms 覆盖场景、后处理和 ImGui 的 GPU 时间戳跨度，不含呈现与软件限帧，可能包含命令间隙。OpenGL 数据延迟 8 帧，空白表示查询不可用。脚本按此延迟对齐并列出有效样本数。旧 SceneRender_GPU_ms 是分段查询，不能代替整帧时间。
