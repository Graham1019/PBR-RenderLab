# 单方向光深度阴影

使用 `--scene pbr --shadow` 可在展厅比较材质球在接收平面上的投影。面板可关闭阴影、切换硬阴影与 3×3 PCF、改变分辨率及 bias、显示深度图。用 `--scene assets --view lit --shadow` 可查看导入网格的自遮挡。配合 `--ibl` 可观察投影中保留的环境光。

## 光空间与场景边界

方向光存储世界空间中的光线传播方向 d。着色点指向光源的方向为 −d，光栅化深度则沿 d 增大。投影由所有投射物与接收物的世界 AABB 决定；相机的平移或旋转不会改变这个投影。同一份模型矩阵驱动深度和材质着色，两者共享导入节点的层级变换与网格索引。[拟合实现](../src/shadow_fit.cpp) · [资产绘制](../src/asset_gpu.cpp)

令 C 为包围盒中心，h 为世界轴向半尺寸。先取正交基 s=normalize(d×up)、t=s×d、d，up 默认为 +Y，|d.y|>0.98 时改选 +Z。对每个基向量 a，投影半长为 dot(|a|,h)+pad，该轴的 NDC 坐标为 dot(a,world−C)/半长。pad 取 0.0001 米、0.1×最大半尺寸、64×float 机器精度×max(|C|) 的最大值。平面或单点仍有有效厚度。拟合在 double 中计算后转换为 float，沿用阶段资产坐标约束，每轴允许 ±10000 米；非有限、反向或超界输入会报错。各分量绝对值的最大值 ≤1e−8 的方向在拟合中选 −Z；光照着色另外按有效方向决定贡献。[CPU 边界用例](../tests/shadow_tests.cpp)

## 深度图与过滤

`ShadowMap` 独占单采样 2D `GL_DEPTH_COMPONENT24` 纹理、depth-only FBO、深度与预览 program 及预览 VAO。新分辨率先创建临时资源，检查完整性、尺寸、实际深度位数和 draw/read buffer，成功后才替换。相同尺寸复用资源，移动后仅新对象保留所有权。UI 和 CLI 可选 256、512、1024、2048。实现检查 GL_MAX_TEXTURE_SIZE，并接受 32–4096 范围内的二次幂供代码调用。按每深度样本四字节估算，默认 1024² 占 4 MiB，UI 上限 2048² 占 16 MiB。改分辨率时旧图与新图短暂共存，驱动可能另有开销。[深度目标](../src/shadow.cpp)

每个启用阴影或预览的光照帧先绘制深度。纹理单元 9 解除采样，再绑定阴影 FBO，读写颜色 buffer 均为 GL_NONE。viewport 等于阴影图尺寸。清除深度至 1，使用 LESS、开启深度写入，关闭 scissor、blend、输出 sRGB、polygon offset 和背面剔除，以覆盖开口表面与单面接收物。之后 HDR pass 重新绑定自己的附件，恢复 framebuffer 实际像素 viewport、深度、CCW 与背面剔除状态。深度图仅在材质、预览阶段作为采样纹理使用。[帧调度](../src/renderer.cpp) · [HDR 状态](../src/hdr.cpp)

材质中将光空间的 clip.xyz 除以 w，再乘 0.5 加 0.5 得到 UV 和归一化深度。超出三维 [0,1] 范围的接收点直接受光。硬阴影使用最近 texel，receiverDepth−bias ≤ storedDepth 时通过。3×3 PCF 对周围九个独立比较结果取算术平均，落在纹理外的 tap 计为受光。bias 是归一化深度单位，默认 0.001，允许 [0,0.02]。给定深度跨度时，对应世界距离为 bias×该跨度。过小可产生表面自遮挡条纹，过大会使阴影脱离物体。PCF 的固定核只柔化一圈 texel，光源的真实角尺寸和随距离变化的半影未建模。[接收端比较](../assets/shaders/material.frag)

可见度只调制这一盏方向光的直接 diffuse、specular。点光源、环境漫反射、环境镜面及 emissive 独立求和。预览读取同一深度附件的实际数值，以近黑远白的线性灰度写入默认 framebuffer，曝光和显示映射只作用于场景颜色，ImGui 最后合成。[预览着色器](../assets/shaders/shadow_preview.frag)

## 验证

`--scene pbr --shadow --view shadow-depth` 打开深度预览，`--scene pbr --shadow --shadow-filter hard --shadow-size 512` 可复现固定过滤和分辨率。CPU 拟合覆盖边界角点、近垂直光轴和退化范围；真实 GPU 用例直接读取深度和 HDR 颜色，在同一组几何上比较遮挡物移动、关闭、PCF、bias 和其他光照贡献。配置、源码 SHA、实测数值与截图集中在 [M5 验证记录](validation/M5.md)。
