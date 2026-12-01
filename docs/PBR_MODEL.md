# M3 直接光照模型

## 材质与方向

`--scene pbr` 的每个球和 `--scene assets --view lit` 的每个导入 primitive 使用同一对材质着色器。导入器保留五个纹理槽，Base Color 和 Emissive 的 RGB 由 sRGB 纹理采样自动解码到线性空间，再与各自的 glTF 因子相乘。线性 Metallic-Roughness 纹理的 B、G 通道分别与金属度、感知粗糙度因子相乘。法线贴图通过 M2 的正交 TBN 变换到世界空间。[材质绑定](../src/asset_gpu.cpp) · [采样约定](MATERIAL_CONVENTIONS.md) · [glTF 2.0 材质规范](https://registry.khronos.org/glTF/specs/2.0/glTF-2.0.html#materials)

采用右手世界坐标，+Y 向上，长度单位为米。顶点传递世界位置、逆转置变换后的法线及模型线性部分变换后的切线。片段内令 N 为最后的单位着色法线，V 指向相机，L 指向光源，H 为 V+L 的单位向量。所有 RGB 光照计算在线性空间进行。点积限制在 [0,1]。N·V 或 N·L 小于等于零时，当前光源的贡献为零。[顶点着色器](../assets/shaders/material.vert) · [片段着色器](../assets/shaders/material.frag)

## 单光源 BRDF

以下量逐 RGB 通道计算。c 是组合后的线性底色，m 是金属度，r 是原始感知粗糙度。三者各分量均在 [0,1]。存储值和 Roughness 诊断视图保留原始 r。

```text
rEff  = clamp(r, 0.1, 1)
alpha = rEff²                         a² = alpha²
nv = N·V     nl = N·L     nh = N·H     vh = V·H
D   = a² / (π × (1 − nh² + a² × nh²)²)
F0  = (1 − m) × 0.04 + m × c
F   = F0 + (1 − F0) × (1 − vh)⁵
Vis = 0.5 / (nl × √(a² + (1 − a²) × nv²) + nv × √(a² + (1 − a²) × nl²))

specularBRDF = D × Vis × F
diffuseBRDF  = (1 − F) × (1 − m) × c / π
direct       = (diffuseBRDF + specularBRDF) × incidentRGB × nl
```

GGX 的 D 描述微表面法线方向分布。较低的 r 产生更窄、更高的峰。高度相关的 Smith-GGX Vis 已包含 Cook–Torrance 的几何分母。Schlick 的 F 从正入射 F0 随角度趋向掠射而上升。金属度给 F0 着色，同时减少 Lambert 漫反射，纯金属的漫反射贡献恰为零。这里使用单次散射、RGB、实时 metallic-roughness 混合近似。光谱响应、多次微表面散射和严格全角度能量守恒均超出本阶段模型。[Filament 的 GGX 与高度相关 Smith 推导](https://google.github.io/filament/main/filament.html)

实际输出为所有启用光源的 direct 之和加表面 emissive。AO 可以在独立视图查看，启用 M4 环境时它仅调制漫反射 IBL。关闭灯光后只能看见表面自己的 emissive。无环境光时，纯金属在直接高光之外可接近黑色。

## 灯光、范围与预设

- **Directional** 存储光线传播方向，片段使用其反向。线性颜色各分量可调 [0,1]，实验强度 [0,64]，与物体距离无关。方向的各分量须有限且绝对值 ≤10⁷，UI 的三个滑块在 [−1,1]。零方向贡献零。
- **Point** 的位置各分量限于 ±10⁷ m。令 delta 为光源位置减片段位置。入射为 `color × intensity / max(dot(delta,delta), minDistance²)`。每盏的 minDistance 限于 [10⁻⁶,10⁶] m，强度上限为 `64 × minDistance²`。面板显示实际位置、实验强度、上限和保护距离。光源与片段重合时贡献零。minDistance 是点源近场的数值保护。
- 两类颜色滑块均直接编辑线性 RGB。实验强度以单位距离的相对光照定义，未进行光度学校准。点源强度附带长度平方的量纲，因此场景按比例缩放 k 时，预设点源强度按 k² 缩放。
- 材质展厅以原点、5.8 m 布置灯光，单球切换为 1 m 半径的独立预设。导入模型按包围盒中心和包围球半径布光。给定中心 C 与半径 R，默认方向光强度为 2.6，两盏启用的点光源位于 `C + R × (−1.08,0.75,1.35)` 和 `C + R × (1.15,−0.05,1.10)`，强度分别为 5R²、3R²。四个点源槽的保护距离均为 0.5R。面板允许关掉全部灯光或恢复当前场景预设。[参数范围、预设和 UI](../src/lighting.cpp)

## 数值边界

1. 向量先除以最大绝对分量再单位化，使平方长度位于 [1,3]。V、L 和 V+L 的最大绝对分量 ≤10⁻⁸ 时，当前光源贡献为零。对位置差该阈值的单位为米，对方向和则为无量纲。
2. 单位向量的 `|N×H|²` 替代 GGX 分母中的 `1−nh²`，改善窄高光附近的减法消去。对正面的 V、L，着色器直接求 `Vis × nl`，把分子和分母同时除以 `max(nl,nv)`。这样 nv、nl 同时趋近零时中间值仍有界。
3. 法线贴图支持导入器接受的有限 float 法线强度。若 |normalScale|>1，在切线空间使用比例等价的 `(xy × sign(scale), z / abs(scale))`，再单位化。对轴向量单独保留符号。全零向量、关闭贴图、无贴图或未建立切线空间的面均回退到几何法线。插值抵消使几何法线全零时使用世界 +Z。切线投影平方长度 ≤10⁻¹² 时从非平行坐标轴重建切线。非有限输入在 CPU 导入阶段拒绝。
4. 浮点目标在分配前按灯光选择格式。取每通道入射上界 S，即所有启用光源各自颜色最大分量乘最大可能入射强度之和。由于 alpha≥0.01，D≤1/(π alpha²)，且 `Vis × nl ≤ 0.5 / alpha`，最终单通道 HDR 上界为 `1 + S × (1 + 0.5 / 0.01³) / π`。这包含 emissive≤1。上述上界 ≤65000 时可用 RGBA16F，保留到 65504 的舍入余量。其余情况用 RGBA32F。五盏灯的 S≤320，对应保守上界小于 5.1×10⁷。采用 32F 的实际必要性可由 r=0、H=N、nv=nl→0 的镜面构型说明，单个单位入射的出射贡献可趋近 79577。两种目标都保留大于 1 的实际光照。[格式选择](../src/lighting.cpp) · [GPU 读回与误差](validation/M3.md)

## 展厅与诊断

展厅使用同一份半径 1 m 的 UV 球 GPU 网格，绘制 25 次。默认正视相机沿 −Z 观察，从左向右的五列为 r=0,0.25,0.5,0.75,1，从下向上五行为 m 的同一序列。网格间距 2.4 m，所有球都用线性底色 (0.80,0.32,0.12)。面板可按行列查看原始值与 BRDF 下限，切换 Single test sphere 后可直接编辑底色和因子。R 键或 Front camera 恢复固定比较视角。[场景绘制](../src/pbr_scene.cpp)

| 视图 | 像素语义和显示路径 |
| --- | --- |
| Lit / Combined | 直接漫反射、直接镜面、自发光的线性和，经曝光和显示 Pass。 |
| Direct Diffuse、Direct Specular | 分别累加每盏灯的实际入射乘余弦及对应 BRDF，经相同曝光和显示 Pass。 |
| F0 | 输出线性法向入射反射率本身。在默认 framebuffer 直出，其 8 位值约为 round(255 × F0)。 |
| Base Color、Emissive | M2 的颜色预览，单次分段 sRGB 编码。 |
| Metallic、Roughness、AO、Normal、UV | M2 的数据预览，保留原数值或原向量编码，绕过场景曝光。 |
