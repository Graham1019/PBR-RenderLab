# 阶段路线

以 macOS 为主开发设备，以 Windows/MSVC 复核可移植性。M0、M1、M2 已合并。用户于 2026-11-30 报告 M1 八项和 M2 十项 Mac 人工验收全部通过。M3 在独立的阶段分支交付。此次 M3–M7 按用户授权从已验证的前一阶段继续，在直接指向 main 的累计 Draft PR 中逐阶段审查。[M1 验证记录](validation/M1.md) · [M2 验证记录](validation/M2.md)

| 阶段与状态 | 交付目标 | 验证入口 |
| --- | --- | --- |
| M0 · 已合并 | 独立工程、锁定依赖、窗口与三角形、设备诊断、最小 CI | Debug/Release 构建，CPU 测试，真实 context 像素 smoke，窗口交互验收 |
| M1 · 已合并 | 轨道相机、TRS、索引立方体/球/地面、GPU 资源所有权、世界法线和线性深度视图 | CPU 拓扑与数学测试、真实后缓冲像素/深度采样和故障负例、八项主设备人工验收 |
| M2 · 已合并 | 静态 glTF/GLB、PNG/JPEG、层级实例与材质输入、Texture2D、sRGB/Linear、UV/TBN、八种诊断视图 | 无窗口导入回归、两条 shader 的非均匀缩放插值、实际导入场景颜色与深度、资源所有权和十项主设备人工验收 |
| M3 · Draft PR 阶段 | 5×5 材质球、单球与导入模型共用 Cook–Torrance 直接光照。浮点 HDR 通过曝光、Reinhard 和 sRGB 提交显示 | 双精度参考、真实浮点附件及窗口字节、故障注入、资源与 resize、十二项 Mac 人工验收。[M3 验证](validation/M3.md) |
| M4 · 集成 Draft | 一套静态 HDR 环境，漫反射环境项、预过滤镜面项及必要查找表，用 OpenGL 4.1 兼容路径预计算 | 查看环境预计算结果和镜面粗糙度变化 |
| M5 · 集成 Draft | 一盏方向光，阴影贴图、基础过滤、偏移控制和调试视图，阴影作用于对应光照贡献 | 检查深度图、阴影边缘及其他光照贡献 |
| M6 · 集成 Draft | 中间结果查看、固定场景/相机/参数、截图、CPU/GPU 性能采样、必要的画面回归 | [实测计时与内存](validation/M6.md) |
| M7 · 第一版冻结 / Draft | 运行包、构建与运行说明、资产与第三方说明、已知限制 | [运行包及平台验证](validation/M7.md) · [用户清单](USER_REGRESSION.md) |

## 阶段约定与后续计划

- M1 已记录右手系、米制单位、列向量、世界法线及深度映射。[坐标与渲染约定](ARCHITECTURE.md)
- M2 已记录五种纹理槽、glTF 缺省值、贴图通道、采样颜色空间、UV 和法线方向。[材质约定](MATERIAL_CONVENTIONS.md)
- M3 的 BRDF 求值令 rEff=max(0.1,r)，alpha=rEff²。采用 GGX 分布、高度相关 Smith 可见性和 Schlick Fresnel，线性直接光照加表面自发光写入 HDR 附件。[光照模型](PBR_MODEL.md) · [显示管线](HDR_PIPELINE.md)
- M4 从 CC0 摄影环境建立 cubemap，逐面逐 mip 预计算漫反射、GGX 镜面预过滤和 BRDF LUT。[M4 硬件证据](validation/M4.md)
- M6 固定实验资产、相机、光照、分辨率、VSync、预热与采样条件，并记录软硬件版本。

每个阶段记录新增功能、帧内调用、数据所有者和验证方法。M1、M2、M3 的四条源码线索见 [架构与渲染约定](ARCHITECTURE.md)。M0 的实机记录见 [三角形验证](validation/M0.md)。

M7 之后再规划 Unity URP 与 UE 的独立实践。届时可共享算法说明、测试资产、参数和实验方法。
