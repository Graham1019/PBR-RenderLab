# 时域采样与历史契约

`--scene temporal` 默认开启 TAA。已有 PBR 与 glTF 的 Lit 路径通过 `--taa` 进入相同的生产代码。首版支持单透视相机、OPAQUE 网格及刚体变换。已有材质取样、BRDF、IBL、阴影及显示编码沿用原渲染器。[原 HDR 管线](HDR_PIPELINE.md) · [实验数据与真实序列](validation/temporal/QUALITY.md)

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

八个水平偏移依次为 `0, −1/4, 1/4, −3/8, 1/8, −1/8, 3/8, −7/16` 像素；垂直偏移依次为 `−1/6, 1/6, −7/18, −1/18, 5/18, −5/18, 1/18, 7/18` 像素。Off 使用零偏移。Jitter only 直接显示 raw 图。TAA 对齐 canonical 网格后混入通过有效性检查的历史。面板上的相位从 1 显示到 8，序列文件从 0 计数。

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
| 场景、模型、材质和照明 | 启动新的场景或模型时全新建历史。展示场景的材质、视图、布局、灯光、环境与阴影设置改变时重置。当前完成帧缺少的稳定 ID 在再次出现时独立失效。 |
| TAA 开关、诊断路径、算法参数切换 | 切换后重新建立历史。Off 的抖动恒为零，Jitter Only 显示 raw 图像。 |
| EV、tone mapper、UI 捕获 | 只改变显示或输入，保留线性 HDR 历史。 |
| 模拟暂停 | 场景时刻停止，仍可按渲染帧推进样本。确定性冻结/单步模式分别固定或推进一次场景帧及相位。 |

暂停模拟（`--still` 或 **Pause simulation**）固定场景时刻，采样相位继续推进。**Freeze render (Space)** 重显上一完整画面，历史年龄、场景时刻和相位保持；**Single step (N)** 提交一帧，随后继续冻结。未暂停模拟时，单步推进 1/60 秒。冻结中改 EV 或 tone mapper 会重新显示同一份历史。Lit、Direct Diffuse 等照明分量和 Base Color 等数据视图均支持冻结。数据视图用 RGBA8 保留已编码的场景颜色；冻结时右拖可调整下一帧相机，直到 N、解除冻结或显式切镜才提交新的场景画面。面板的 last rendered phase 是当前画面实际使用的 Halton 相位，未抖动的绘制显示 none。切镜重绘使用 1/8，下一次单步使用 2/8。面板对键盘和鼠标的捕获、窗口焦点决定快捷键和视口相机输入是否生效。

## 资源与有效性

下表列出完整 TAA 路径的逻辑附件存储。创建时检查驱动格式、尺寸、颜色及 draw buffer 能力，并验证两个深度挂载状态和两个 resolve FBO。附件使用线性编码。[资源所有者](../src/hdr.cpp)

| 附件 | 采样域 | 目标格式 | 单像素字节 |
| --- | --- | --- | ---: |
| 当前场景 HDR | raw current | 原 HDR 策略选 RGBA16F 或 RGBA32F | 8 / 16 |
| 场景深度测试附件 | raw current，硬件深度 | DEPTH_COMPONENT24，预算含驱动的 32 位存储 | 4 |
| 速度、expected previous depth、有效性 | raw current | RGBA32F | 16 |
| 两个线性几何深度 | raw current / previous，nearest | R32F × 2 | 8 |
| 两个 HDR 历史 | canonical，读写分开 | 与当前 HDR 同格式 × 2 | 16 / 32 |
| 拒绝诊断 | canonical | R8 | 1 |

按此布局每像素合计 53 / 77 B。800×600 附件约 24.26 / 35.25 MiB，不含阴影、环境、默认 framebuffer 与驱动开销。普通 Lit 是 12 / 20 B 每像素，单加运动 MRT 为 32 / 40 B 每像素。分配前以除法检查面积和预算。整套常驻预算 256 MiB，重建峰值按旧与新相加检查 512 MiB。全部候选验证通过后才交换所有权。普通窗口分配失败时展示诊断并保留旧目标，面板列出请求与保留的尺寸、格式和附件布局。同一失败请求持续显示时抑制重复分配；返回 Off 后重选同尺寸 TAA 会再次尝试。成功分配后第一帧重新建立运动、抖动与历史。

相机向前 1 m 时，原先 5 m 处的同一表面现在只有 4 m。采回的旧深度为 5 m，应与 dExpectedPrev=5 m 比较并接受。前景移开露出 5 m 处表面时，上一帧纹理若为 2 m 就应拒绝。clear／天空的 raw 深度为 0。

令 E 为上一观察空间预期深度，S 为 previous raw 深度在最近 texel 的实测值。浮点误差项取 `1e−5 m + 32 × float_epsilon × max(E,S)`，给 R32F 存储和两帧变换／插值留出余量。为覆盖斜面上的亚像素偏差，利用平面上逆深度随屏幕坐标线性变化的性质。沿 X/Y 分别取 S 两侧有效 texel 的逆深度差；仅在两侧同号时取两者较小的绝对值作为斜率。任一邻居失效、出界或两侧反向，该轴斜率归零。足迹项为 `E × S × dot(abs(lookupPixel − nearestCenter), slopes)`，其中每轴偏移最多 0.5 像素。最终接受条件为 `abs(E−S) ≤ 浮点项 + 足迹项`。极薄结构、强曲率或两表面距离接近此阈值时可能错误接受或拒绝。深度始终从最近 texel 读取。[深度判断](../assets/shaders/temporal_resolve.frag)

默认启用 3×3 raw 邻域线性 RGB 逐通道 min/max 约束，再以 `(1−h)current + h history` 合成。h 是历史权重，默认 0.88，调节范围 [0,0.98]。拒绝时输出 current，历史权重等效为 0。零范围 box 直接回到常量。历史与当前 HDR 同格式，RGBA32F 保留超过半浮点上限的有限高光。可用 `--no-history-clip` 复现同轨迹对照。实测斜边和移动细栅栏更接近空间参考，曲面尖锐高光仍有相位波动与锐度损失。[夹紧开关对照与恢复曲线](validation/temporal/QUALITY.md)

运动预览中 R 增大表示向右、G 增大表示向上，两轴 ±8 framebuffer 像素／帧对应通道端点。静止有效表面为灰色，无效接近黑色。Validity 以绿色显示有效运动。History rejection 使用绿色表示接受、蓝色表示整帧重置、灰色表示背景、黄色表示投影或数值无效、红色表示此前深度不符。[拒绝码与读回格式](validation/temporal/SEQUENCE.md)

## 复现坐标错误

运行 `python3 -B tests/temporal_contract.py` 执行独立的解析预期，使用 `--json` 导出固定点、相位及期望值。真实 GPU 测试用独立预期核对材质和全屏 shader 附件；临时副本分别翻转运动方向、禁用深度判断、移除相位差，必须在指定数值断言处失败。[运行命令](BUILD.md) · [GPU 验证入口](../tests/run_temporal_checks.py)

| 现象 | 定位入口 |
| --- | --- |
| 静止图像逐相漂移 | 比较 rawCurrentCenter、canonical 颜色历史和 raw 深度三个坐标，读回静止物体的运动。 |
| 只有运动物体拖尾 | 核对稳定实例 ID、上一 Model 和上一帧提交时刻。 |
| 相机前移导致整片拒绝 | 对照 dExpectedPrev 与采回的 raw previous 深度，记录两帧的相机 near/far。 |
| 极亮高光变暗 | 查询 current/history 的实际格式，比较线性附件与显示前后的读回。 |

Halton 与邻域历史约束参考 Karis 的时域超采样演讲；GL 插值、反馈和 timer query 以目标版本规范为准。Unity 的相机/对象速度划分可对照刚体历史语义。[Karis 讲义](https://de45xmedrsdbp.cloudfront.net/Resources/files/TemporalAA_small-59732822.pdf) · [OpenGL 4.1 Core](https://registry.khronos.org/OpenGL/specs/gl/glspec41.core.pdf) · [Unity Motion Vectors](https://docs.unity.com/en-us/engine/6000.7/manual/cameras/urp/motion-vectors/render-pass)
