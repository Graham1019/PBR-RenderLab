# 时域采样与历史契约

T0 固定坐标和帧所有权。后续各阶段的实机结论以阶段验证记录为准。已有材质取样、BRDF、IBL、阴影及显示编码继续沿用原渲染器。[原 HDR 管线](HDR_PIPELINE.md)

## 投影与运动

世界使用右手系，+Y 向上，相机朝 −Z。GLM 按列存矩阵，索引为 `m[column][row]`；`glProgramUniformMatrix4fv` 使用 `GL_FALSE` 上传。GLSL 列向量的变换顺序为局部点 → Model → View → Projection。OpenGL NDC Z 范围为 [−1,1]，窗口深度范围为 [0,1]。硬件深度用于当前帧的 LESS 测试。历史比较量是米制的上一观察空间线性深度。[矩阵上传](../src/gpu.cpp) · [相机投影](../src/scene_math.cpp)

令 p 为同一刚体表面的局部齐次点。下面两个矩阵乘积均使用各自帧的非抖动投影。

```text
Ccur  = Pcur  × Vcur  × Mcur  × p
Cprev = Pprev × Vprev × Mprev × p
uv(C) = 0.5 × C.xy / C.w + 0.5
velocity = uv(Ccur) − uv(Cprev)           [UV / 已渲染帧]
dExpectedPrev = −(Vprev × Mprev × p).z   [m]
```

材质顶点阶段把两个齐次 clip 向量和上一观察空间深度作为 smooth varying 交给片段阶段。片段插值后才除 w。这样一条透视斜面上的速度对应同一个局部点。非有限值、w≤0、上一帧在视锥外、身份失效均拒绝。上一帧的裁剪判断检查 x、y、z 三轴与 w，二维 lookup 在采样前显式检查范围。运动预览若用像素，则各分量分别乘 framebuffer 的宽、高。

纹理、窗口和 `glReadPixels` 均以左下为原点，texel (i,j) 的像素中心为 (i+½,j+½)。显示文件使用从上往下的行序时只在输出边界倒排行。投影宽高取自 `glfwGetFramebufferSize`。[帧循环与捕获](../src/renderer.cpp)

## 抖动和三种采样位置

8 相 Halton(2,3)，相位 k=0…7，使用序列索引 k+1 再逐分量减去 ½。初相为 (0,−⅙) px，下一相为 (−¼,+⅙) px。复位回到相位 0。以 clip 写法为定义，正 X 将场景投影向右移，正 Y 向上移。若修改矩阵，对 GLM 的每一列 c 应执行 `Pj[c][0] += jNdc.x * P[c][3]`，Y 同理。

```text
jUV = jPixels / framebufferSize
jNdc = 2 × jUV
Craster.xy = Ccur.xy + jNdc × Ccur.w
```

| 要采样的量 | 位置与滤波 |
| --- | --- |
| 当前颜色 | 在 canonical 输出像素中心 uv 求 rawCurrentCenter = uv + jCur。中心附近 2×2 texel 使用可分 tent，权重为两个轴的 max(0,1−像素中心距离) 的乘积，归一化。图像边缘重复最近边界 texel。 |
| 当前几何信息 | 取距 rawCurrentCenter 最近的 raw texel，即 floor(rawCurrentCenter × size)，仅限图像内。样本中心为 sampleRawUV = (texel+½)/size。速度、有效性、预期上一观察深度取自同一表面。 |
| 颜色历史 | canonical 结果以 historyColorUV = uv − velocity 双线性取样。每个输出都已经重建到相同网格。 |
| 上一帧深度 | previousRawDepthUV = sampleRawUV − velocity + jPrev − jCur。用 nearest 查询上一帧 raw jittered 深度，禁止混合轮廓两侧。 |

设当前渲染为 800×600。以**像素**表示，输出位置为 (400.5,300.5)，相位由 0→1，速度为 (+3.25,−1.5) px/帧。当前重建中心为 (400.25,300.6667)，代表 texel 中心仍为 (400.5,300.5)。颜色历史坐标为 (397.25,302.0)，上一 raw 深度坐标为 (397.5,301.6667)。静止时颜色历史坐标就等于 uv，raw 深度坐标仍随相位而异；线性斜坡在 (uv+jCur) 重建时每一相都得到同一 canonical 值。细栅栏边沿可能有多个表面落在颜色核内，最近元数据样本只能代表其中一个。

## 帧生命周期

1. `drawFrames` 在有效 framebuffer 上固定本帧相机、实例列表与时刻。每个刚体有稳定 ID 和对应的当前/上一模型。previous 来源是上一个完整写入历史的场景帧。模拟子步、UI 帧和 shadow pass 都不推进 previous。
2. Shadow pass 使用与材质相同的当前 Model。开启时域的 Lit pass 写 raw HDR、motion 与正的 raw 线性深度；清屏/天空的几何数据无效。背景使用当前颜色。
3. Resolve 从本帧输入和上一帧历史取样，写入另一个 canonical HDR 目标。颜色与 raw 深度的读写索引随完整帧一起交换。每个 draw 显式绑定 FBO、draw buffers、viewport、depth/write、blend 和 sRGB 状态；采样的图像不能同时作为当前 draw 的附件。显示阶段沿用 EV、tone map 与一次 sRGB 编码，最后绘制 ImGui。
4. 只有当前帧完成后才提交矩阵、相位、history age 和索引。初始化、明确 reset 或恢复时 previous=current 且 historyValid=false。诊断面板显示最近原因。零像素跳过分配、投影和推进。释放顺序遵守当前 GL context 的寿命。

| 事件 | 契约 |
| --- | --- |
| 启动、相机 reset/cut、突切 FOV 或投影类型 | 本帧历史权重为 0，相位复位。 |
| 连续 orbit、滚轮、合法连续 FOV，随距离变化的 near/far，稳定 ID 的刚体运动 | 保留历史，使用两帧各自的实际矩阵和 expected previous view depth。 |
| framebuffer 尺寸/目标格式变化、最小化恢复 | 新尺寸的第一帧重新建立历史，旧尺寸不会贡献。 |
| 场景/模型/拓扑更换、实例增删、材质/灯光/环境旋转变化 | 首版允许全帧 reset。 |
| TAA 开关、诊断路径、算法参数切换 | 切换后重新建立历史。Off 的抖动恒为零，Jitter Only 显示 raw 图像。 |
| EV、tone mapper、UI 捕获 | 只改变显示或输入，保留线性 HDR 历史。 |
| 模拟暂停 | 场景时刻停止，仍可按渲染帧推进样本。确定性冻结/单步模式分别固定或推进一次场景帧及相位。 |

## 资源与有效性设计

下表为 T0 设计预算。以实际 GL 格式查询、后续实现与实机记录核定最终数据。附件使用线性编码。

| 附件 | 采样域 | 目标格式 | 单像素字节 |
| --- | --- | --- | ---: |
| 当前场景 HDR | raw current | 原 HDR 策略选 RGBA16F 或 RGBA32F | 8 / 16 |
| 场景深度测试附件 | raw current，硬件深度 | DEPTH_COMPONENT24，预算含驱动的 32 位存储 | 4 |
| 速度、expected previous depth、有效性 | raw current | RGBA32F | 16 |
| 两个线性几何深度 | raw current / previous，nearest | R32F × 2 | 8 |
| 两个 HDR 历史 | canonical，读写分开 | 与当前 HDR 同格式 × 2 | 16 / 32 |
| 拒绝诊断 | canonical | R8 | 1 |

按此布局每像素合计 53 / 77 B。800×600 附件约 24.26 / 35.25 MiB，不含阴影、环境、默认 framebuffer 与驱动开销。分配前以除法检查面积和预算。整套常驻预算 256 MiB，重建峰值按旧与新相加检查 512 MiB。验证所有候选附件能力、查询实际格式和 FBO 完整性之后才切换。失败时保留上一套有效目标和所有权。应避免旧 HDR 目标与 temporal 的当前 HDR 重复常驻。

相机向前 1 m 时，原先 5 m 处的同一表面现在只有 4 m；采回的旧深度为 5 m，应与 dExpectedPrev=5 m 比较并接受。反过来，前景移开露出 5 m 处表面，上一帧纹理若为 2 m 就应拒绝。clear 深度使用无几何哨兵。容差须包含有限计算绝对误差、随距离增长的相对误差，以及 nearest 在同一斜面上至多半个 texel/轴的足迹误差；实现须记录相应上界及其对薄表面间距的影响。越界、无效、遮挡、首帧的有效 history 权重均为 0。

T4 计划在当前 3×3 邻域的线性 RGB 逐通道 min/max 内约束历史，然后使用显式 history weight h 做 `(1−h)current + h history`。零范围 box 自然落在常量上，无除法。约束只作用于历史，合法亮度可超过 1 或 65504。颜色与深度都须有限。线性 HDR 历史先于显示曝光与色调映射。

## 复现坐标错误

运行 `python3 -B tests/temporal_contract.py` 执行独立的解析预期，使用 `--json` 导出面向实机读回的固定点、相位及期望值。脚本只覆盖 CPU 数学约定。T1–T4 的实际材质与全屏 shader 仍需用独立的 attachment 读回断言逐项验证。

| 现象 | 定位入口 |
| --- | --- |
| 静止图像逐相漂移 | 比较 rawCurrentCenter、canonical 颜色历史和 raw 深度三个坐标，读回静止物体的运动。 |
| 只有运动物体拖尾 | 核对稳定实例 ID、上一 Model 和上一帧提交时刻。 |
| 相机前移导致整片拒绝 | 对照 dExpectedPrev 与采回的 raw previous 深度，记录两帧的相机 near/far。 |
| 极亮高光变暗 | 查询 current/history 的实际格式，比较线性附件与显示前后的读回。 |

Halton 与邻域历史约束参考 Karis 的时域超采样演讲；GL 插值、反馈和 timer query 以目标版本规范为准。Unity 的相机/对象速度划分可对照刚体历史语义。[Karis 讲义](https://de45xmedrsdbp.cloudfront.net/Resources/files/TemporalAA_small-59732822.pdf) · [OpenGL 4.1 Core](https://registry.khronos.org/OpenGL/specs/gl/glspec41.core.pdf) · [Unity Motion Vectors](https://docs.unity.com/en-us/engine/6000.7/manual/cameras/urp/motion-vectors/render-pass)
