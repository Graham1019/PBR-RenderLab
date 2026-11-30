# PBR-RenderLab 运行包

先将整个 ZIP 解压到本地目录，再从该目录启动。可执行文件旁的 `assets/` 包含生产 Shader、模型和摄影 HDR，默认配置离线运行。程序需要原生 OpenGL 4.1 Core 图形驱动。macOS 产物面向 Apple Silicon，Windows 产物面向 x64。

```sh
# macOS arm64
./pbr_renderlab --scene pbr --ibl --shadow
./pbr_renderlab --scene assets --ibl
./pbr_renderlab --version
./pbr_renderlab --help
```

```powershell
# Windows x64
.\pbr_renderlab.exe --scene pbr --ibl --shadow
.\pbr_renderlab.exe --scene assets --ibl
```

右键拖动环绕，滚轮改变距离，R 复位，Escape 退出。面板中可调灯光、曝光、单球材质、环境分量与旋转、阴影过滤和深度预览。`--scene triangle`、`--scene geometry` 与 `--scene assets` 分别打开历史展示。资源路径错误时检查整个 assets 目录与程序是否同级，或传 `--assets "绝对路径"`。

在可写目录中运行下例可得到一次固定 800×600 性能实验的 JSON 与 CSV。使用 Release 运行包作性能比较。

```sh
./pbr_renderlab --benchmark shadow-pcf --warmup 24 --samples 96 --output experiment.json
```

`runtime-manifest.json` 列出构建配置、源码版本、包内文件与 SHA-256。组件许可在 `assets/licenses`，WaterBottle 原始许可在 `assets/models/WaterBottle`，摄影 HDR 来源与许可在 `assets/environments`。macOS 本地产物供开发验证，Windows 真机图形状态及人工验收进度见仓库。
[完整构建说明](https://github.com/Graham1019/PBR-RenderLab/pull/5) · [集成分支验收清单](https://github.com/Graham1019/PBR-RenderLab/blob/feat/m3-m7-autonomous/docs/USER_REGRESSION.md)
