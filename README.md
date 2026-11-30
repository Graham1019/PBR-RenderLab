# PBR-RenderLab

C++20 / OpenGL 4.1 Core 渲染实验。M1 的默认场景用索引绘制地面、立方体、球体和一个倾斜的椭球。三个调试视图共用同一套几何与相机，可以在固定视角下对照物体颜色、世界空间法线和线性眼空间深度。

## 在 macOS 上启动

需要 CMake 3.25 或更高版本和 Xcode Command Line Tools。在仓库根目录执行，首次配置会下载三个固定版本的依赖。

```sh
cmake --preset mac-debug
cmake --build --preset mac-debug --parallel
./build/mac-debug/bin/Debug/pbr_renderlab
```

在场景内按住鼠标右键拖动可环绕观察，滚轮缩放，R 或 **Reset camera** 恢复初始视角。左上角面板可切换视图。**Unlit** 显示物体的诊断颜色，**World Normal** 将世界法线的 XYZ 编码为 RGB，**Linear Depth** 将眼空间 1–15 m 映射为从黑到白的灰度。按 Escape 或点击系统关闭按钮退出。

```sh
./build/mac-debug/bin/Debug/pbr_renderlab --scene triangle
./build/mac-debug/bin/Debug/pbr_renderlab --scene geometry --smoke --frames 5
ctest --preset mac-debug
```

![Apple M5 Pro 上以世界法线显示 M1 固定场景](docs/validation/M1-normal.jpg)

| 要查的内容 | 入口 |
| --- | --- |
| macOS / Windows 预设、着色器部署、命令行参数、图形回归脚本 | [构建与运行](docs/BUILD.md) |
| 一帧的调用顺序、GL 资源所有权、坐标与渲染约定 | [架构与源码](docs/ARCHITECTURE.md) |
| 实机截图、采样值、失败用例与八项主设备验收 | [M1 验证记录](docs/validation/M1.md) |
| M0 合并前记录与用户报告的六项验收 | [M0 验证记录](docs/validation/M0.md) |
| 依赖锁定、许可和 GLAD 生成参数 | [依赖清单](docs/DEPENDENCIES.md) |
| 后续模型导入与渲染阶段 | [路线图](docs/ROADMAP.md) |
