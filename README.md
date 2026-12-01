# PBR-RenderLab

C++20 / OpenGL 4.1 Core 材质与光照实验。用同一套 Cook–Torrance 材质着色器观察 25 个参数已知的球体和真实 glTF 模型。线性光照写入浮点附件，再经过曝光、Reinhard 和分段 sRGB 转换显示。

![Apple M5 Pro 实机上的静态摄影环境、方向光阴影和 ImGui](docs/validation/M5-window.jpg)

## 在 macOS 上运行

```sh
cmake --preset mac-debug
cmake --build --preset mac-debug --parallel
app=./build/mac-debug/bin/Debug/pbr_renderlab
"$app" --scene pbr
"$app" --scene assets --view lit
"$app" --scene pbr --ibl --shadow
"$app" --scene assets --ibl
```

展厅从左向右增加粗糙度，从下向上增加金属度，每步 0.25。原始粗糙度为 0 的第一列以 0.1 求值。切换 **View** 比较 Direct Diffuse、Direct Specular 或 F0，勾选 **Single test sphere** 可编辑一个球。展开 **Direct lights** 可调整一盏方向光和四个点光源。曝光只影响光照视图。在面板外右拖环绕、滚轮缩放，R 恢复当前场景预设。

WaterBottle 使用微软发布的 CC0 模型及其原始材质贴图。可在 **Enable normal map** 观察贴图对光照的影响。仅直接光预设下，纯金属区域在高光之外可能很暗。加上 `--ibl` 可观察真实摄影环境在金属表面的反射。[资产归属](docs/ASSET_LICENSES.md)

| 阅读或操作 | 入口 |
| --- | --- |
| 环境配置、Windows MSVC、仓库外启动、CLI | [构建与运行](docs/BUILD.md) |
| 微表面模型、范围、灯光单位和数据诊断 | [PBR 模型](docs/PBR_MODEL.md) · [材质约定](docs/MATERIAL_CONVENTIONS.md) |
| 两次绘制、资源所有权和像素域 | [HDR 管线](docs/HDR_PIPELINE.md) · [架构](docs/ARCHITECTURE.md) |
| double 对照、实机浮点读回、故障注入、十二项验收 | [M3 验证](docs/validation/M3.md) |
| 静态 HDR 环境、阴影图、数值与画面 | [IBL](docs/IBL.md) · [实机 IBL](docs/validation/M4.md) · [方向光阴影](docs/SHADOWS.md) |
| 固定实验、GPU 时间与内存改进 | [测量口径](docs/PERFORMANCE.md) · [Release 数值](docs/validation/M6.md) |
| 安装包、平台验证、人工操作 | [运行包](docs/RUN_PACKAGE.md) · [M7 验证](docs/validation/M7.md) · [22 项回归](docs/USER_REGRESSION.md) |
| glTF 子集、依赖、历史与后续计划 | [资产格式](docs/ASSET_FORMAT.md) · [依赖](docs/DEPENDENCIES.md) · [路线图](docs/ROADMAP.md) |

无参数启动保留 M1 几何场景。`--scene triangle` 打开 M0 三角形，`--scene assets` 默认为 M2 Base Color。使用 `--model assets/models/diagnostic/diagnostic.glb --view uv` 可查看确定性夹具。程序从可执行文件相邻的 assets 目录读取内置资源。

## 第一版交付

下载累计 Draft PR 对应的 Actions 运行制品，解压 Mac 或 Windows 的运行包，按随包 RUN_PACKAGE.md 启动。每个包附源码版本、构建配置和逐文件 SHA-256。本轮范围冻结在 M7。M3–M7 用户验收均为 Pending。[累计 Draft PR](https://github.com/Graham1019/PBR-RenderLab/pull/5) · [逐阶段证据](docs/AUTONOMOUS_PROGRESS.md)
