# 材质输入与诊断显示

从 glTF 2.0 的 OPAQUE metallic-roughness 材质读取下列输入。采样、材质因子组合和显示编码都在真实的 OpenGL 4.1 Core 路径上运行。实现见 [CPU 材质与槽位](../src/asset.hpp)、[Texture2D 与场景上传](../src/asset_gpu.cpp)、[片段着色器](../assets/shaders/material.frag)。[glTF 2.0 材质规范](https://registry.khronos.org/glTF/specs/2.0/glTF-2.0.html#materials)

| 槽位与纹理单元 | GPU 内部格式 | 输入值与 glTF 默认值 |
| --- | --- | --- |
| Base Color · 0 | GL_SRGB8_ALPHA8 | RGB 在采样时解码为线性，A 保持线性。采样 RGBA 逐分量乘以 baseColorFactor，缺图时乘数为 1，默认因子为 (1,1,1,1)。OPAQUE 绘制覆盖整个表面。 |
| Metallic-Roughness · 1 | GL_RGBA8 | B × metallicFactor 和 G × roughnessFactor，缺图时各通道为 1，两个因子的默认值均为 1。粗糙度保留 glTF 的感知粗糙度。 |
| Normal · 2 | GL_RGBA8 | RGB × 2 − 1，XY 乘 normalScale，默认 1。通过 TBN 转到世界空间后归一化。缺图、关闭法线贴图或采样得到零向量时使用几何法线。 |
| Occlusion · 3 | GL_RGBA8 | R 为遮蔽，输出 mix(1, R, occlusionStrength)。默认强度为 1，缺图时输出 1。 |
| Emissive · 4 | GL_SRGB8_ALPHA8 | 线性 RGB 逐通道乘 emissiveFactor，默认因子为 (0,0,0)，缺图时纹理乘数为 1。 |

## 从图片到窗口像素

解码器保存源图行序，每像素 4 字节。OpenGL 的首个上传行对应最小 V，因而 glTF 的 (0,0) 直接采样源图首行首列。导入、上传和片段着色器都保留这一约定。历史程序化几何仍使用 M1 的无贴图视图，其 UV 没有经过 glTF 导入路径。

颜色纹理在硬件采样时完成 RGB 的 sRGB 解码。因子均在线性空间应用。窗口绘制显式关闭 GL_FRAMEBUFFER_SRGB。Base Color 和 Emissive 预览采用以下分段函数对每个线性 RGB 分量编码一次。

```text
display(x) = 12.92 × x                         (x ≤ 0.0031308)
           = 1.055 × x^(1 / 2.4) − 0.055       (x > 0.0031308)
```

Metallic、Roughness、AO 和 UV0 直接输出数据值。UV0 用 R/G 显示 UV 的小数部分。世界法线、切线和副切线用 0.5 × direction + 0.5 编码到 RGB。LinearBaseColor 直接写入线性 RGB，BaseAlpha 将线性 alpha 复制到三个颜色通道，便于在 OPAQUE 的普通窗口中读回。例如 byte 128 经 sRGB RGB 采样为约 0.216，经未编码的线性诊断输出约为 byte 55。同一字节作为线性数据时约为 0.502，读回约为 byte 128。F0 直接输出三个线性反射率分量。这些数据视图均绕过场景曝光。

## 光照分量与调试视图

展厅、导入模型和数值夹具使用同一个材质程序。原始粗糙度出现在 Roughness 视图，直接光与环境光均沿用 `rEff = clamp(r, 0.1, 1)` 和 `alpha = rEff²`。法线图启用时，所有表面光照都使用同一世界空间贴图法线。阴影深度由实际三角形位置产生。F0 采用 `mix(vec3(0.04), linearBaseColor, metallic)`。[直接光 BRDF](PBR_MODEL.md) · [材质 Shader](../assets/shaders/material.frag)

| 面板视图 | 进入相应显示路径的值 |
| --- | --- |
| Lit / Combined | 各光源的直接漫反射与镜面反射、漫反射 IBL、镜面 IBL 和表面 emissive 相加，结果为线性 HDR。 |
| Direct Diffuse / Direct Specular | 各光源相应的实际出射贡献，包含入射颜色、强度、距离衰减（点光源）与 N·L。启用阴影时，方向光的这两项乘以深度比较或 PCF 得到的可见度。 |
| Diffuse IBL | `(1−F0) × (1−m) × c × irradianceOverPi × AO × environmentIntensity`。卷积在当前 context 初始化时执行一次。纹理存 E/π，运行时按世界空间法线查表。 |
| Specular IBL | 按反射方向与有效粗糙度取预过滤环境，再乘 `(F0 × LUT.r + LUT.g) × environmentIntensity`。该项保留完整环境镜面贡献；首版未实现镜面遮蔽。 |
| F0、Base Color、Emissive 及其他输入视图 | F0 显示线性反射率，Base Color 与 Emissive 预览显示编码后的颜色，其余遵循各输入的数据语义。 |

前四行中的光照视图均通过曝光、色调映射和一次 sRGB 输出编码。材质输入视图走默认 framebuffer。启用环境时，Lit 的远景与表面照明共用逆向 Y 轴旋转；背景开关只控制远景绘制。阴影只调制对应方向光的直接贡献。AO 只进入漫反射 IBL。全部直接和环境照明关闭时，表面仅保留 emissive，零发射材质为黑色。[HDR 显示](HDR_PIPELINE.md) · [环境积分](IBL.md) · [方向阴影](SHADOWS.md)

## 切线与非均匀缩放

顶点保留 glTF 的 tangent.xyz 和手性 tangent.w。需要法线贴图但缺少切线时由 MikkTSpace 生成，角点有不同基时保留各自的顶点属性。世界变换的线性部分记为 L。顶点阶段传递 inverse-transpose(L) × normal 和 L × tangent.xyz，保留长度，将两个方向交给光栅器作透视正确插值。手性在每个三角形内固定。UV 退化且由导入器标记为降级的面使用独立角点和内部手性 0，贴图法线视图直接返回几何法线。此时副切线诊断取 cross(N,T) 便于显示单位轴。内部标记由导入器产生，源 glTF 的 TANGENT.w 仍要求为 ±1。[顶点着色器](../assets/shaders/material.vert)

片段先将插值后的法线归一化为 N，然后计算 T = normalize(t − N × dot(N,t))，B = cross(N,T) × tangent.w。对于无源切线且默认方向恰好平行于 N 的诊断几何，着色器从不平行的参考轴构造可视化切向。正交 TBN 定义了缩放后表面的局部坐标架。非均匀缩放时，此方法保持几何法线与表面切平面的关系。对极端但有限的 normalScale，片段以正比例缩放后的切线空间向量求单位方向，保护大值与零向量。任意仿射变换下的微表面斜率传输超出这个约定。[阈值和回退条件](PBR_MODEL.md#数值边界)

## 上传、共享与析构

AssetGpu 按 CPU 图片实体、sRGB/Linear 语义和实际 min/mag/wrapS/wrapT 四项设置共享纹理。同一图片在 Base Color 和 Emissive 可复用同一 sRGB 对象，在 MR 和 AO 可复用一个线性对象。两类格式分别上传。资源表限于单个资产实例。模型纹理存储上限 512 MiB，按有效格式、采样器副本、每级 mip 的 RGBA8 尺寸累计。上传计划另查当前模型与候选模型的纹理和 VBO/EBO 总字节，上限 640 MiB。预算超限在候选上传之前报告。每个 mesh primitive 上传一次，多个节点的绘制仅改变模型矩阵和法线矩阵。

缺省 sampler 使用 LINEAR_MIPMAP_LINEAR、LINEAR 和两个方向的 REPEAT。显式 minFilter 支持最近、线性及四种带 mipmap 的组合，magFilter 支持最近和线性，wrap 支持 REPEAT、MIRRORED_REPEAT、CLAMP_TO_EDGE。仅需要 mipmap 时生成整条链。上传期间临时解除 pixel unpack buffer，设置 alignment=1、row length/skip=0，结束后恢复先前的 unpack 参数、缓冲以及活动单元的二维纹理绑定。导入模型的五个材质槽使用单元 0–4，绘制结束后解绑这些槽并返回活动单元 0。环境漫反射图、镜面预过滤图、BRDF LUT 分别使用单元 5、6、7，天空用 8，方向光深度图用 9。阴影 pass 开始前解除单元 9 的深度纹理绑定。

Texture2D 独占一个纹理名。构造成功取得所有权，上传途中出错由构造委托完成清理。移动赋值释放旧名，自移动保留原对象。Uniform 记录 program 实例的弱身份，随 program 移动继续有效。所属 program 析构后，上传会被拒绝，即使驱动随后复用了数字名称。GPU 对象在创建它们的 context 仍为 current 时逆序释放。可复现的所有权、采样器共享、部分构造失败和销毁检查见 [硬件回归](../src/ownership_smoke.cpp)。

`AssetMetadata` 保留展示所需的材质、图像尺寸、计数和包围盒。上传结束释放 CPU 解码像素、顶点与索引；已上传对象继续共享纹理和网格。模型切换先构建候选资源并计算取景和灯光，成功后替换显示模型。[内存预检与元数据](../src/asset_memory.cpp) · [生产上传](../src/asset_gpu.cpp) · [资源切换验证](../src/memory_smoke.cpp)
