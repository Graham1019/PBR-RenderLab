# 静态环境 IBL

展厅和 WaterBottle 可用同一套世界空间照明。离线资源为 Sergej Majboroda 拍摄的 **Studio Small 09**。仓库保留 Poly Haven 的原始 1K Radiance RGBE 和 CC0 许可。stb_image 读取线性浮点 RGB，输入限制为 -Y +X 排列、2:1、最大 2048×1024、编码文件不超过 32 MiB。每通道必须是 [0,60000] 内的有限值，以便转换成 half 存储。随附摄影图分辨率 1024×512，stb 使用 RGBE 尾数区间中点解码，最大线性通道为 526。[摄影资源及 SHA-256](../assets/environments/SOURCE.md) · [解码](../src/panorama.cpp)

读取像素时使用带边界检查的 stb 输入回调。原始 RGBE 像素或 RLE 行缺少必需字节会报告截断；CPU 回归也检查这两种排列的完整文件。[读取回归](../tests/panorama_tests.cpp)

## 坐标与旋转

世界为右手系，+Y 向上。源图首行是北极，读取后保持该行序。对单位方向 d，采样横坐标为 `0.5 + atan2(d.z,d.x)/(2π)`，纵坐标为 `acos(d.y)/π`。U 环绕、V 钳边。+X 在水平中线中央，+Z 向右四分之一圈，−X 位于水平接缝。生成每一张 cube 面时，令 s、t 为 framebuffer NDC，依次增加到右方、上方；将表中的向量单位化。

| 目标面 | 世界方向 |
| --- | --- |
| +X / −X | (1,−t,−s) / (−1,−t,s) |
| +Y / −Y | (s,1,t) / (s,−1,−t) |
| +Z / −Z | (s,−t,1) / (−s,−t,−1) |

UI 正旋转表示环境绕 +Y 转动。世界方向采样前乘对应逆旋转。漫反射使用 N，镜面使用 reflect(−V,N)，背景使用世界视线。背景视线只使用相机旋转和投影；平移相机时远景保持在同一方向。转换、卷积和采样使用相同的 cube 面约定。[逐面 Shader](../assets/shaders/ibl_bake.frag)

## 烘焙

OpenGL 4.1 的一只临时 FBO 逐次连接单个颜色附件。全屏三角形覆盖一面或一张二维表。普通配置依次绘制六面环境、六面漫反射、七层各六面的镜面、一次 LUT，共 55 次 draw。GLSL 410 内生成 256 个 Hammersley 点，按每个目的像素积分。每次改变附件都检查 framebuffer 完整性。

| 纹理 | 默认尺寸与格式 | 内容 |
| --- | --- | --- |
| 环境 radiance | 128² × 6，8 层，RGBA16F | 第 0 层由经纬图转换。后续级由普通 mipmap 生成，用于积分的输入采样范围。 |
| 漫反射 irradiance | 16² × 6，RGBA16F | 存储 E/π。按余弦加权半球采样，对输入辐亮度取均值，恒定输入 C 得 C。 |
| 镜面 prefiltered | 64² × 6，7 层，RGBA16F | 各层真实 GGX 卷积。第 l 层感知粗糙度 r = 0.1 + 0.9l/(L−1)，L=7。 |
| 双通道 BRDF LUT | 64²，RG16F | 横坐标 N·V，纵坐标原始感知粗糙度。每个 texel 在中心求积分。R=A、G=B。 |

镜面卷积令 V=N，按 GGX 分布取 H，令 L=reflect(−V,H)。用 N·L 为权重归一化辐亮度。保持 M3 参数化，`rEff=clamp(r,0.1,1)`、`alpha=rEff²`，运行时对预过滤纹理使用三线性 LOD `(L−1)(rEff−0.1)/0.9`。镜面重要性采样的出射方向 PDF 为 D × (N·H) / (4 × V·H)，在 V=N 时简化为 D/4。漫反射 PDF 为 (N·L)/π。按每样本立体角 1/(样本数×PDF) 和近似源 texel 立体角 4π/(6×cube尺寸²) 的比值取半倍 log2 来选输入 LOD，下限为 0。方向上的真实 texel 立体角与此均值有差异。

LUT 取 V=(sqrt(1−nv²),0,nv) 后同样采样 H。对上半球 L，权重 W=4×Vis×(N·L)×(V·H)/(N·H)，Vis 使用与 M3 相同的高度相关 Smith-GGX。令 Fc=(1−V·H)⁵，累加 ((1−Fc)W,FcW) 并除以总样本数。这样运行时可用线性组合 `F0*A+B` 重建镜面系数。漫反射 Fresnel 以正入射 F0 近似，split-sum 独立求环境和 BRDF 两部分。掠射方向的各向异性采样形状、微表面多次散射和镜面遮蔽属于本模型的限制。[预积分实现](../assets/shaders/ibl_bake.frag) · [Filament 的 IBL 模型](https://google.github.io/filament/main/filament.html)

## 一帧、所有权和成本

四个输出纹理由 `Environment` 独占，支持移动。初始化完成后释放输入纹理、烘焙 program、FBO 和 VAO。烘焙保留此前的 framebuffer、program、VAO、viewport、材质单元绑定、pixel unpack 与光栅状态。实际显示只绑定输出并查表，调整环境旋转和亮度复用既有输出。[所有权与烘焙](../src/environment.cpp)

物体表面的漫反射环境项为 (1−F0)(1−m)c×irradiance×AO，镜面环境项为 prefiltered×(F0×A+B)。环境强度作用于辐亮度。自发光与直接光沿用各自的 M3 求和，直接光、漫反射环境、镜面环境及背景分别可控。所有光照贡献在线性 HDR 求和后统一曝光和显示。[运行时材质着色器](../assets/shaders/material.frag)

按实际分配各层像素累计，普通配置的四张纹理共 1,339,360 字节（约 1.28 MiB）。1024×512 摄影输入在上传时占 4 MiB 临时 RGBA16F 存储，CPU 线性 RGB 浮点数据为 6 MiB。驱动管理与编译缓存另计。每次创建环境时记录 CPU 墙钟的烘焙调用时长，含驱动命令提交和可能的同步；GPU 计时另行测量。实际首次运行成本、方向和常量夹具、LUT 对照读数见 [M4 验证](validation/M4.md)。
