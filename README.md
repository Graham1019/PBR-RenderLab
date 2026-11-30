# PBR-RenderLab

一个面向图形学、游戏引擎与渲染开发的 C++20 实验工程。当前的 M0 在真实 OpenGL 4.1 Core 窗口中绘制一个由顶点颜色插值得到的三角形。左上角的 Dear ImGui 面板用于核对驱动、窗口、像素尺寸和帧间隔。模型、材质与 PBR 光照安排在后续阶段。

## 在 macOS 上启动

安装 CMake 3.25 或更高版本和 Xcode Command Line Tools。在仓库根目录执行以下命令。首次配置需要联网获取三个锁定版本的源码包。

```sh
cmake --preset mac-debug
cmake --build --preset mac-debug --parallel
./build/mac-debug/bin/Debug/pbr_renderlab
```

拖动窗口边缘调整大小，点击黄色按钮最小化，通过 Dock 恢复，按 Escape 或点击关闭按钮退出。在 Retina 显示器上可对照面板内的逻辑尺寸与 framebuffer 像素尺寸。

用 `--help` 查看参数。用 `--smoke --frames 5` 运行有限帧并校验像素。该命令需要图形会话。

## 工程入口

| 想做什么 | 从这里开始 |
| --- | --- |
| 在 macOS 或 Windows 构建、定位 Shader、排查启动失败 | [构建与运行](docs/BUILD.md) |
| 顺着一帧读到 GPU 绘制与退出 | [M0 架构](docs/ARCHITECTURE.md) |
| 核对依赖来源、精确版本和 GLAD 生成方式 | [依赖清单](docs/DEPENDENCIES.md) |
| 查看已执行的验证和待人工验收项 | [M0 验证记录](docs/validation/M0.md) |
| 查看 M0–M7 的目标和约定 | [阶段路线](docs/ROADMAP.md) |
