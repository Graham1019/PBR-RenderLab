# PBR-RenderLab

C++20 / OpenGL 4.1 Core 实时渲染实验。同一套 Cook–Torrance 材质着色器绘制球阵列、glTF 模型与动态刚体。时域演示支持逐帧查看运动向量、遮挡拒绝和 TAA；线性 HDR 在曝光与显示映射之前完成累积。

![Apple M5 Pro 实机上的静态摄影环境、方向光阴影和 ImGui](docs/validation/M5-window.jpg)

## 在 macOS 上运行

```sh
python3 tools/with_gpu_lock.py --mode cpu -- cmake --preset mac-release
python3 tools/with_gpu_lock.py --mode cpu -- cmake --build --preset mac-release --parallel 4
python3 tools/with_gpu_lock.py --mode gpu -- build/mac-release/bin/Release/pbr_renderlab --scene temporal
```

在 **Temporal → Antialiasing** 切换 Off、Jitter only、TAA。**Preview** 可显示运动和历史拒绝原因。在面板外右拖环绕、滚轮缩放，R 恢复当前场景预设。在 temporal 演示中按空格冻结画面，N 单步。查看真实序列中的斜边、栅栏与金属高光对照。[截图与量化结果](docs/validation/temporal/QUALITY.md)

`--scene pbr --ibl --shadow` 打开有环境光和阴影的 25 球展厅；`--scene assets --view lit --taa` 在 WaterBottle 上启用时域累积。展厅从左向右增加粗糙度，从下向上增加金属度，每步 0.25。原始粗糙度为 0 的第一列以 0.1 求值。切换 **View** 比较 Direct Diffuse、Direct Specular 或 F0，勾选 **Single test sphere** 可编辑一个球。

WaterBottle 使用微软发布的 CC0 模型及其原始材质贴图。可在 **Enable normal map** 观察贴图对光照的影响。仅直接光预设下，纯金属区域在高光之外可能很暗。加上 `--ibl` 可观察真实摄影环境在金属表面的反射。[资产归属](docs/ASSET_LICENSES.md)

| 阅读或操作 | 入口 |
| --- | --- |
| 环境配置、Windows MSVC、仓库外启动、CLI | [构建与运行](docs/BUILD.md) |
| 时域坐标、运动、重投影、质量与人工检查 | [时域契约](docs/TEMPORAL.md) · [TAA 对照](docs/validation/temporal/QUALITY.md) · [T6.1 修复、运行包与完整回归](docs/validation/temporal/T6.1.md) · [原 T6 冻结记录](docs/validation/temporal/T6.md) · [两代候选的人工验收](docs/TEMPORAL_ACCEPTANCE.md) |
| 微表面模型、范围、灯光单位和数据诊断 | [PBR 模型](docs/PBR_MODEL.md) · [材质约定](docs/MATERIAL_CONVENTIONS.md) |
| 两次绘制、资源所有权和像素域 | [HDR 管线](docs/HDR_PIPELINE.md) · [架构](docs/ARCHITECTURE.md) |
| double 对照、实机浮点读回、故障注入、十二项验收 | [M3 验证](docs/validation/M3.md) |
| 静态 HDR 环境、阴影图、数值与画面 | [IBL](docs/IBL.md) · [实机 IBL](docs/validation/M4.md) · [方向光阴影](docs/SHADOWS.md) |
| 固定实验、GPU 时间与内存改进 | [测量口径](docs/PERFORMANCE.md) · [Release 数值](docs/validation/M6.md) |
| 安装包、平台验证、人工操作 | [运行包](docs/RUN_PACKAGE.md) · [M7 验证](docs/validation/M7.md) · [22 项回归](docs/USER_REGRESSION.md) |
| glTF 子集、依赖、历史与后续计划 | [资产格式](docs/ASSET_FORMAT.md) · [依赖](docs/DEPENDENCIES.md) · [路线图](docs/ROADMAP.md) |

无参数启动保留 M1 几何场景。`--scene triangle` 打开 M0 三角形，`--scene assets` 默认为 M2 Base Color。使用 `--model assets/models/diagnostic/diagnostic.glb --view uv` 可查看确定性夹具。程序从可执行文件相邻的 assets 目录读取内置资源。

## 第一版交付

M3–M7 的基线来自 PR #5。其历史证据与用户验收记录保留在原位置。当前工作流从实际检出的提交生成对应平台运行包，包内附源码版本、构建配置和逐文件 SHA-256。[M3–M7 PR](https://github.com/Graham1019/PBR-RenderLab/pull/5) · [逐阶段记录](docs/AUTONOMOUS_PROGRESS.md) · [解压与启动](docs/RUN_PACKAGE.md)
