# M3 HDR 管线

| 顺序 | 写入位置 | 运算与状态 |
| --- | --- | --- |
| 场景光照 | 单采样浮点颜色纹理 + 深度 renderbuffer | 视口为实际 framebuffer 像素尺寸。清颜色及深度，LESS 深度测试、深度写入、CCW 和背面剔除开启，混合及 GL_FRAMEBUFFER_SRGB 关闭。 |
| Presentation | 默认 framebuffer 的 GL_BACK | 程序先切换读写 framebuffer 到 0，再将 HDR 颜色纹理绑定到单元 0。无顶点 buffer 的全屏三角形使用独立 VAO。关闭深度测试及写入、面剔除、混合、剪裁和 framebuffer sRGB。 |
| 诊断面板 | 已显示编码的同一个后缓冲 | ImGui 后端在 Presentation 之后绘制。最后检查 GL 错误并交换缓冲。测试帧可在提交 UI 之前捕获场景。 |

```text
linear HDR   = sum(direct diffuse + direct specular) + emissive
exposed      = linear HDR × 2^EV
mapped       = exposed / (1 + exposed)                 # Reinhard
display      = 12.92 × mapped                          # mapped ≤ 0.0031308
             = 1.055 × mapped^(1/2.4) − 0.055           # otherwise
```

EV 默认 0，可调 [−4,4]。选择 Clamp 对照时第二步之后取 min(exposed,1)。负例通过实际 RGB 读回识别少做或多做一次 sRGB 编码。全屏 Pass 结束解绑颜色纹理，下一次场景绘制时材质单元可安全重用。默认 framebuffer 实测 RGB 各 8 位，启用或关闭 sRGB 的状态也在测试中独立查询。[帧循环](../src/renderer.cpp) · [Presentation 着色器](../assets/shaders/present.frag)

## 目标、尺寸和失败路径

`HdrTarget` 独占 FBO、颜色纹理与深度 renderbuffer。内部存储对象先建好三个资源，再查询颜色存储格式、尺寸、浮点分量、线性编码、实际深度位数、采样数、读写路由和 framebuffer 完整性。请求 DEPTH_COMPONENT24，允许驱动提供 32 位深度。这个 Mac 返回 DEPTH_COMPONENT32。附件的颜色格式按当前光源的入射上界选择 RGBA16F 或 RGBA32F。[范围推导](PBR_MODEL.md) · [分配与验证](../src/hdr.cpp)

宽高均不得超过 GL_MAX_TEXTURE_SIZE 与 GL_MAX_RENDERBUFFER_SIZE 的较小者。每个目标按像素数乘 12 或 20 字节计算，预算 256 MiB，含每像素 4 字节深度预算。大小与格式一致时复用对象。重建期间旧目标和候选目标短暂并存，因此此预算允许两者合计最多 512 MiB 附件存储，驱动另有管理开销。

分配在局部所有者中进行。保存并恢复当前单元的纹理绑定、unpack buffer、renderbuffer，以及独立的 read/draw framebuffer 绑定。新目标完成检查后才替换旧目标。失败会传播至调用方并停止本次绘制。零尺寸释放目标，窗口最小化或无可绘制像素时只等待事件。恢复绘制时重新查询实际像素尺寸，按需分配。所有 GL 所有者都在 GLFW context 仍为 current 时析构。[所有权与故障注入](../src/hdr_smoke.cpp) · [AppKit 窗口回归](../tests/window_resize_macos.mm)

## 数据视图与后续阶段

Lit、Direct Diffuse、Direct Specular 走两次绘制。F0 输出线性反射率数值。Base Color 和 Emissive 预览直接对线性色值做一次 sRGB 编码。金属度、粗糙度、AO、法线、切线、UV 继续使用既有诊断编码。这些诊断与历史三角形、几何场景直接绘制到默认 framebuffer。背景清屏颜色只覆盖空像素。

M4 计划在片段材质求值后、曝光之前加入间接项，输入包括线性 HDR 环境、环境 cubemap、漫反射辐照度、按粗糙度预过滤的镜面 mip 链及 BRDF 积分 LUT，并为 AO 定义间接遮蔽约定。M5 计划在相应直接光源的贡献上应用阴影可见性。两者都可沿用显示 Pass。[阶段路线](ROADMAP.md) · [OpenGL 4.1 Core 规范](https://registry.khronos.org/OpenGL/specs/gl/glspec41.core.pdf)
