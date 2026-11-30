# PBR-RenderLab

C++20 / OpenGL 4.1 Core 材质输入实验。在 **Assets** 场景中可以加载静态 glTF/GLB，逐项查看颜色、金属度、感知粗糙度、遮蔽、自发光、几何法线、贴图法线和 UV0。随仓库提供的 Microsoft WaterBottle 使用真实的金属度/粗糙度材质和四张纹理。直接光照与 HDR 输出在 M3 计划中。

## 在 macOS 上观察材质

从仓库根目录运行。首次配置需要 CMake 3.25+、C/C++ 编译器、Python 3（CPU 测试），以及三个固定构建依赖或其离线源码。

```sh
cmake --preset mac-debug
cmake --build --preset mac-debug --parallel
./build/mac-debug/bin/Debug/pbr_renderlab --scene assets
```

在 **View** 选择预览，展开 **Material inputs** 查看因子、图片尺寸与颜色语义。选择 **Mapped World Normal** 后切换 **Enable normal map** 可比较贴图和几何法线。面板外右键拖动环绕、滚轮缩放，按 R 或 **Reset camera** 恢复该资产的取景。Escape 或系统关闭按钮退出。

```sh
app=./build/mac-debug/bin/Debug/pbr_renderlab
"$app" --model assets/models/diagnostic/diagnostic.glb --view uv
"$app" --scene geometry
"$app" --scene triangle
ctest --preset mac-debug
```

无参数启动保留 M1 geometry。指定 `--scene assets` 默认加载 WaterBottle，指定 `--model` 自动选择资产场景。运行时从可执行文件相邻的 assets 读取着色器与内置模型。

![WaterBottle 的几何世界法线与贴图细节可通过面板切换](docs/validation/M2-mapped.jpg)

| 内容 | 入口 |
| --- | --- |
| 构建、部署、双平台预设和真实 GPU 回归 | [构建与运行](docs/BUILD.md) |
| glTF 子集、资源限制、图片和切线生成 | [资产格式](docs/ASSET_FORMAT.md) |
| 纹理通道、线性输入、显示编码与 TBN | [材质约定](docs/MATERIAL_CONVENTIONS.md) |
| 源码调用关系、数据所有者 | [架构](docs/ARCHITECTURE.md) |
| 上游来源和 SHA-256 | [依赖清单](docs/DEPENDENCIES.md) · [模型许可](docs/ASSET_LICENSES.md) |
| M2 实机读回、截图、故障注入、十项人工验收 | [M2 验证](docs/validation/M2.md) |
| 阶段历史与计划 | [M0 验证](docs/validation/M0.md) · [M1 验证](docs/validation/M1.md) · [路线图](docs/ROADMAP.md) |
