# 资产、几何与渲染约定

默认的 `--scene geometry` 在一块 10 m 见方的地面上绘制一个立方体、一个球和一个倾斜椭球。球和椭球共用一份索引网格，各自提供模型矩阵与颜色。可从同一视角检查轮廓和遮挡、表面朝向、观察空间深度。[演示场景](../src/demo_scene.cpp)

`--scene assets` 打开 WaterBottle。加载器在 CPU 上解析选定的 glTF 场景，随后上传网格和纹理，在同一轨道相机与窗口框架中显示材质输入、F0、Lit 和光照分量。单独启动时显示 Base Color，加上 `--view lit` 可查看直接光，`--ibl` 和 `--shadow` 分别开启静态环境光与方向光阴影。

`--scene pbr` 从固定正面相机显示 25 个球，也可切换单球编辑底色、金属度与感知粗糙度。[展厅](../src/pbr_scene.cpp)

## 一、哪些模块构成场景

### 时域 Lit 路径

在 `drawFrames` 的 Lit 分支，帧循环选择实际 framebuffer 尺寸和 HDR 格式，处理 reset 事件，并以同一场景时刻更新刚体。Shadow 和材质绘制共享当前 Model。材质顶点阶段同时接收上一已完成帧的相机与每个实例的 Model，片段阶段从透视插值的齐次 clip 计算非抖动速度和预期上一观察深度。时域演示以稳定 ID 标识背板、斜边、红色移动板、旋转方块、两种粗糙度的金属球及 18 根实体细柱。glTF 节点与普通展厅通过同一个材质程序进入该路径。[帧循环](../src/renderer.cpp) · [演示实例](../src/pbr_scene.cpp) · [材质变换](../src/asset_gpu.cpp)

| 一帧中的调用 | 所有者与交接 |
| --- | --- |
| `TemporalFrame::begin/record` | 保存当前相机和按实例 ID 排列的 Model。在本帧材质 pass 完成前，previous 快照继续供每个 draw 读取。 |
| `HdrTarget::begin`、材质绘制 | 同一 GL 资源所有者绑定当前 HDR、硬件深度；需要运动时还绑定 RGBA32F 元数据和 R32F raw 线性深度。天空只写颜色。 |
| `TemporalResolver::draw` | 全屏三角形读 current、motion、raw depth、previous canonical color 和 previous raw depth。另一个 FBO 接收 canonical HDR 颜色与 R8 原因。检查采样输入与两份输出均为不同图像。 |
| `Presenter::drawColor` | 在线性场景颜色上应用 EV 和显示映射，编码到窗口，随后才绘制 ImGui。Velocity／Validity 和 Rejection 预览通过各自的诊断 shader 绘制。 |
| `commitHistory`、`TemporalFrame::commit` | 完整帧完成并交换窗口缓冲后，成对推进颜色和 raw 深度索引，同时推进相机、模型历史和相位。冻结画面重用上一完整结果。 |

诊断序列在历史交换前，以 `glGetTexImage` 读出实际附件。正式计时分别采样 scene、resolve、present 或 total 区间，每个进程只选择一个。重现速度符号翻转、错误深度接受和缺失抖动补偿可运行 `tests/run_temporal_checks.py`。[帧快照](../src/temporal_frame.hpp) · [GL 附件](../src/hdr.cpp) · [重投影](../assets/shaders/temporal_resolve.frag) · [数值与故障验证](../tests/run_temporal_checks.py)

### 原有几何与材质模块

| 模块 | 职责 |
| --- | --- |
| 几何数据与生成器 | 在 CPU 上生成顶点和三角形索引。每个顶点含局部位置、单位法线、UV 和四分量切线。每三个 32 位无符号索引描述一个正面逆时针三角形。[geometry.hpp](../src/geometry.hpp) · [geometry.cpp](../src/geometry.cpp) |
| 变换与轨道相机 | 从物体姿态计算模型和法线矩阵，从相机位置、目标和实际像素宽高计算观察与投影矩阵。[scene_math.cpp](../src/scene_math.cpp) |
| GPU 对象 | 编译链接 GLSL、查询 uniform、上传顶点和索引、配置 VAO 并绘制。几何 program 复用于日常渲染和图形 smoke。[gpu.cpp](../src/gpu.cpp) |
| 固定场景 | 持有相机、视图模式、物体姿态，以及地面、立方体、球的 GPU 网格。椭球的中心高度取变换后球面在世界 Y 轴上的半径，使其底端落在地面。[demo_scene.cpp](../src/demo_scene.cpp) |
| 应用与窗口 | 选择场景和资源目录，创建并绑定 GLFW context，加载 GLAD，查询设备和实际 depth attachment，处理输入和帧循环，绘制 ImGui 诊断面板。[cli.cpp](../src/cli.cpp) · [renderer.cpp](../src/renderer.cpp) |
| CPU 资产导入 | `importAsset` 用 cgltf 解析容器、buffer 和 accessor，将选定场景转换为项目自有的 node、mesh、primitive、material 和 image 数组。图片由 stb_image 在内存中解码，缺失切线的法线贴图 primitive 由 MikkTSpace 逐角生成并在需要时拆点。[CPU 数据类型](../src/asset.hpp) · [导入](../src/asset.cpp) · [解码](../src/asset_image.cpp) · [切线](../src/asset_tangents.cpp) |
| 材质与 GPU 上传 | `AssetGpu` 按 primitive 上传 Mesh。五种材质纹理槽绑定到纹理单元 0–4。Base Color 和 Emissive 使用 sRGB 格式，其他槽使用线性格式。片段 Shader 采样材质并根据视图选择输出。[GPU 上传](../src/asset_gpu.cpp) · [材质片段 Shader](../assets/shaders/material.frag) |
| 资产展示 | `AssetScene` 持有模型、材质视图与轨道相机。导入阶段用 double 合并变换后的世界包围盒，验证 GPU 坐标和相机精度。场景按包围球半径、垂直 FOV 和纵横比设定起始距离及裁剪面。[资产场景](../src/asset_scene.cpp) · [相机](../src/scene_math.cpp) |
| PBR 展厅与光源 | `PbrScene` 用同一份球网格按行列改变材质因子和模型矩阵，`MaterialProgram` 同时服务于球阵列和导入模型。两种场景都持有一组按各自尺度建立的世界空间灯光。[展厅](../src/pbr_scene.cpp) · [灯光](../src/lighting.cpp) · [材质模型](PBR_MODEL.md) |
| HDR 与显示 | `HdrTarget` 提供浮点颜色及深度附件。`Presenter` 使用全屏三角形将 HDR 转为最终窗口 RGB。[实现](../src/hdr.cpp) · [数据域及 GL 状态](HDR_PIPELINE.md) |
| 静态环境 IBL | `Environment` 将本地线性 HDR 经纬图转换为天空 cubemap、E/π 漫反射图、逐粗糙度的 GGX 预过滤图和 BRDF LUT。启动时烘焙一次，材质与背景按同一环境旋转采样。[环境预计算](../src/environment.cpp) · [环境绑定与背景](../src/ibl_lighting.cpp) · [积分约定](IBL.md) |
| 方向光阴影 | `ShadowMap` 以场景 bounds 拟合正交视锥，将相同实例网格绘制到深度纹理。材质按硬阴影或 3×3 PCF 调制方向光的直接贡献。[光空间拟合](../src/shadow_fit.cpp) · [深度目标与预览](../src/shadow.cpp) · [深度比较](SHADOWS.md) |
| 实验与计时 | `Benchmark` 围绕固定帧的渲染提交测量 CPU 时间，以有限的 GL query 池记录 GPU 时间，输出每帧数据与汇总。[采样和输出](../src/benchmark.cpp) · [固定预设](../src/cli.cpp) |
| 安装布局 | 程序通过自身可执行文件位置寻找同级 `assets/`。安装和运行包包含 Shader、模型、环境与许可。[资源路径](../src/cli.cpp) · [安装规则](../cmake/Install.cmake) · [打包工具](../tools/package_runtime.py) |

### 几何布局

- 立方体的边长参数以米为单位。六个面各有四个顶点和一条恒定面法线，共 24 个顶点、12 个三角形。棱边两侧各使用所在面的法线。
- 地面位于原点处的 XZ 平面，正面法线为 +Y，四个顶点组成两个三角形。
- UV 球体以半径、经度分段数 `s` 和纬度分段数 `t` 定义。每个中间纬圈有 `s+1` 个顶点，其中 U=0 与 U=1 处的位置、法线相同。每个极点按扇区分配极点顶点，U 取相邻两条经线的中点，每个扇区在每个极冠各贡献一个三角形。总计 `(t−1)(s+1)+2s` 个顶点、`2s(t−1)` 个三角形。默认分段 48×24。
- 长度/半径接受 [0.0001, 10000] m。球体经度范围为 [3, 512]，纬度范围为 [2, 256]。既有程序化几何继续使用 Unlit、法线与深度视图。材质贴图视图使用保留 glTF 源 UV、源图像行序的导入网格。[几何生成](../src/geometry.cpp)

### 坐标、变换和深度

世界坐标为右手系，+Y 向上，1 unit 对应 1 m。相机在观察空间朝向 −Z。正面绕序为 CCW，剔除背面。GLSL 使用列向量，矩阵按下式由右向左作用。

```text
Model         = T × Rz × Ry × Rx × S
worldPosition = Model × vec4(localPosition, 1)
viewPosition  = View × worldPosition
clipPosition  = Projection × viewPosition
ndcPosition   = clipPosition.xyz / clipPosition.w
```

`rotationDegrees.x/y/z` 分别是绕 X/Y/Z 轴的角度（度）。物体先沿局部三轴缩放，再依次绕 X、Y、Z 旋转，最后平移。每轴尺度限于 [0.0001, 10000]，平移和角度必须有限。在形成 GPU uniform 之前拒绝零尺度、镜像和非有限输入。世界空间法线使用模型矩阵线性部分的逆转置，以保持与变换后切平面的正交关系。[变换实现](../src/scene_math.cpp)

```text
N                       = transpose(inverse(mat3(Model)))
worldNormalAtVertex     = N × localNormal
worldNormalAtFragment   = normalize(interpolatedWorldNormal)
```

M1 的 Euler `Transform` 用于程序化场景。glTF node 直接保存 TRS 构造的矩阵或文件中的列主序矩阵，世界矩阵按 `parentWorld × local` 构造。材质顶点着色器另用模型矩阵线性部分变换切线，片段内归一化 N，再以 Gram–Schmidt 使 T 与 N 正交，由 `cross(N,T) × tangent.w` 得 B。非均匀缩放下使用这套正交基解释法线贴图。[资产格式](ASSET_FORMAT.md) · [材质约定](MATERIAL_CONVENTIONS.md)

观察矩阵显式使用 `lookAtRH`。透视投影显式使用 `perspectiveRH_NO`，近、远裁剪面分别映射至 OpenGL NDC 深度 −1、+1。窗口深度范围为 [0, 1]，清除值 1，比较函数 `GL_LESS`，深度写入开启。请求 24 位深度缓冲，启动时通过默认 framebuffer 的 `GL_DEPTH` attachment 查询实际位数。[相机实现](../src/scene_math.cpp) · [窗口状态](../src/renderer.cpp)

| 视图或缓冲 | 数值来源与读法 |
| --- | --- |
| Unlit | 片段直接输出物体的诊断 RGB。 |
| World Normal | 片段将归一化世界法线编码为 `0.5 × n + 0.5`。向上的地面约为 RGB (128, 255, 128)。 |
| Linear Depth | 顶点产生眼空间深度 `d = −viewPosition.z`，片段将透视正确插值后的 `d` 映射为 `clamp((d − 1 m) / 14 m, 0, 1)`。1 m 为黑，15 m 为白。该灰度写入颜色缓冲。 |
| Depth attachment | 光栅化和深度测试使用窗口深度。对透视 near=n、far=f 和眼空间距离 d，其值为 `f/(f−n) − f×n/((f−n)×d)`。Smoke 通过 `glReadPixels(GL_DEPTH_COMPONENT, GL_FLOAT)` 直接读回。 |

诊断绘制关闭 framebuffer sRGB 转换，颜色和法线编码直接进入窗口颜色缓冲。场景直接光照使用独立 HDR 路径。[顶点 Shader](../assets/shaders/geometry.vert) · [片段 Shader](../assets/shaders/geometry.frag)

## 二、一帧在哪里执行

1. 主线程的 `drawFrames` 处理 GLFW 事件并查询逻辑窗体和 framebuffer 像素尺寸。最小化或零尺寸时等待事件，清除上一帧的时间点和拖动状态。诊断面板以 `steady_clock` 显示相邻可绘制帧的墙钟间隔，其中包括事件处理与交换等待。
2. 普通帧启动 ImGui 新帧，依据鼠标/键盘捕获标志分发相机操作。视口内右键拖动改变 yaw/pitch，滚轮改变距离，R 或按钮恢复初始姿态。失焦和松键撤销拖动。Escape 与系统关闭事件由窗口处理。
3. geometry 的轨道目标为 (0, 0.8, 0) m。初始 yaw 20°、pitch 19°、距离 8 m，pitch 限于 ±85°、距离限于 [1.5, 30] m。垂直 FOV 为 48°，裁剪面为 0.1 m 和 100 m。视口和投影均依据实际 framebuffer 像素尺寸更新。
4. `beginSceneFrame` 设置视口、深度写入、比较函数、正面绕序和剔除状态，清除颜色及深度。随后 `DemoScene::draw` 计算各物体的矩阵并调用 `GeometryProgram::draw`。Program 上传 uniform 后绑定，Mesh 绑定 VAO 并发出 `glDrawElements(GL_TRIANGLES, …, GL_UNSIGNED_INT, …)`。
5. 普通帧在展示画面完成后提交 ImGui，汇总 GL 错误并交换缓冲。Smoke 的最后一帧在交换前执行采样和所选夹具，提前关闭窗口会使 smoke 失败。性能预设另行计时。[帧循环](../src/renderer.cpp) · [绘制入口](../src/demo_scene.cpp)

资产与展厅的 `usesLightingPass` 将 Lit、Direct Diffuse、Direct Specular、Diffuse IBL、Specular IBL 送入下列路径。Base Color、Emissive 预览和其他数据视图通过默认 framebuffer 绘制。前两者显式编码为 sRGB，F0、金属度、UV 及法线等按各自诊断语义输出。

1. 需要方向光投影或深度预览时，`ShadowMap::begin` 绑定深度 FBO 和阴影视口，`drawDepth` 用各实例的世界矩阵提交几何。展厅的接收板随 `--shadow` 创建，关闭阴影开关时仍参与场景绘制。[阴影流程](SHADOWS.md)
2. `HdrTarget::begin` 按实际 framebuffer 尺寸设置浮点颜色和场景深度。Lit 可先绘制仅随相机转动的环境背景。随后 `PbrScene::draw` 或 `AssetScene::draw` 通过同一材质程序求直接光与环境光，加上材质自发光。静态环境及其 LUT 在场景初始化时建立。[材质程序](../src/asset_gpu.cpp) · [着色器](../assets/shaders/material.frag)
3. `Presenter::draw` 在默认后缓冲使用 EV、Reinhard 或可选 Clamp、一次分段 sRGB 编码。选择深度图预览时，`ShadowMap::preview` 以灰度显示真实深度取代场景颜色。交互模式最后叠加 ImGui。[显示转换](../assets/shaders/present.frag) · [帧调度](../src/renderer.cpp)

性能预设使用固定 800×600 framebuffer 和相同的 25 球与接收板，完成预热后以 `Benchmark::begin/end` 包围渲染提交。采样路径单独记录 CPU 提交时长、可取得的 GPU 查询结果和相邻帧开始的墙钟间隔。像素读回、截图、ImGui 和逐帧 GL 检错在画面验证路径执行。模型内存检查通过 `--memory-check` 单独进入真实 context。[性能计时](../src/benchmark.cpp) · [模型切换探针](../src/memory_smoke.cpp)

## 三、谁持有资源，何时销毁

`Buffer`、`VertexArray`、`ShaderProgram` 各独占一个 GL 对象。构造函数取得资源，析构函数释放资源，复制操作禁用。移动后源句柄清零，移动赋值先释放目标原句柄，自移动保留原对象。三角形和 Mesh 通过构造取得这些成员，省去了对同一实例反复初始化的入口。[所有权接口](../src/gpu.hpp) · [三角形](../src/triangle.cpp)

`ShaderProgram` 从运行时资源目录读取两个 Shader，输出驱动编译/链接日志及文件路径。临时 Shader 使用局部所有者。出错时栈展开释放已创建的对象。几何 program 在构造时缓存六个必需 uniform，缺失即报错。可选查询容许位置 −1。Uniform 持有 program 身份的弱引用，身份随 program 移动，原所有者析构后引用过期。上传前验证身份和生命周期，使用 OpenGL 4.1 的 `glProgramUniform*` 明确指定写入目标。[Shader 实现](../src/gpu.cpp)

程序化几何的临时 `MeshData` 在上传完成后即可销毁。每个 Mesh 的 VAO 保存顶点属性与索引缓冲绑定，两个 Buffer 分别持有顶点和索引。Scene 在 context 成为 current 后构造。退出帧循环时，先关闭 ImGui 的 OpenGL/GLFW 后端并销毁 ImGui context，再销毁场景的 VAO、缓冲和 program。最后销毁 GLFW 窗口及其 context、终止 GLFW。部分构造失败也遵循已构造成员逆序销毁的规则。[GPU 实现](../src/gpu.cpp) · [窗口作用域](../src/renderer.cpp)

`importAsset` 返回的 `AssetData` 是一次上传所需的 CPU 暂存。上传计划按纹理的图像身份、传递函数、min/mag filter 和 wrapS/T 去重并计算各 mip、VBO、EBO 的字节。WaterBottle 的 AO 和 Metallic-Roughness 共用 ORM 图。单模型纹理上限 512 MiB，旧模型与候选模型同时驻留的纹理和网格上限合计 640 MiB。附件、驱动内部空间与 CPU 解码内存另行计算。[预检与元数据提取](../src/asset_memory.cpp)

`AssetScene::Model` 只长期持有路径、`AssetGpu` 及 `AssetMetadata`。GPU 侧共享 primitive 网格和纹理，各节点保存绘制用世界矩阵。元数据保留材质输入、图像尺寸、包围盒及统计。上传完成即释放 CPU 顶点、索引、RGBA 和节点数组。切换先导入、预检并上传候选模型，准备新相机和灯光成功后交换所有者。预算拒绝或中途失败会保留旧画面。[场景所有者](../src/asset_scene.hpp) · [候选提交](../src/asset_scene.cpp)

`PbrScene` 持有球网格、可选接收板、材质程序、相机、灯光与编辑状态。`drawFrames` 持有各 Pass 的资源，生命周期覆盖图形循环。

| 所有者 | 拥有的数据与替换时机 |
| --- | --- |
| `HdrTarget` 与 `Presenter` | HDR FBO、颜色纹理、深度 renderbuffer 随目标一起移动。相同尺寸与格式复用，重建时先验证新附件。不可绘制时释放目标。显示程序和全屏三角形 VAO 由 Presenter 持有。[HDR 实现](../src/hdr.cpp) |
| `Environment` | 持有四张完成的环境纹理。烘焙临时 FBO、输入经纬图和程序在初始化结束后释放。`IblSettings` 仅借用当前环境。背景有独立程序和 VAO。[环境资源](../src/environment.hpp) |
| `ShadowMap` | 持有深度纹理、FBO、深度程序和预览程序。调整分辨率先验证新目标再替换，场景按帧借用光空间矩阵和纹理。[深度目标](../src/shadow.hpp) |
| `Benchmark` | 独占定长查询池及帧记录，延后检查查询可用性。未完成的对象保留给原采样帧，无有效计时时记录对应状态。CPU 统计与 GPU 统计各自使用有效样本数。[查询实现](../src/benchmark.cpp) |
| 运行包 | 安装根下包含可执行文件和同级资源树，两者可一同移动。CMake 安装规则决定分发内容，运行时采用显式 `--assets` 或按程序自身位置寻址。[构建与安装](BUILD.md) |

## 四、怎样验证

CPU 测试检查索引、绕序、退化三角形、接缝、顶点范围，使用已知点坐标验证 TRS、视图、投影和相机限制。法线用变换后三角形两条边的叉积给出独立参考。[几何与数学测试](../tests/geometry_tests.cpp)

GPU smoke 复用场景的 program 和绘制路径，在窗口默认 framebuffer 上画专用于采样的几何。遮挡夹具将 3 m 和 7 m 的方片以两种顺序绘制，分别读取重叠区和外围的颜色与真实深度，再验证线性灰度。法线夹具以旋转和非均匀缩放的斜面检测世界空间方向，以不同顶点法线检查片段插值后的归一化。受控负例包括禁用深度测试和上传直接模型矩阵。用户手动检查相机手感、窗口行为及展示场景。实测日志和状态单独记录。[GPU 夹具](../src/geometry_smoke.cpp) · [M1 验证](validation/M1.md)

M0 回归通过 `--scene triangle` 加载三顶点的彩色三角形。Triangle 持有独立 program、VBO、VAO，逐帧调用 `glDrawArrays` 并显示插值顶点色。末帧在窗口后缓冲检查背景和红绿蓝三个内点。[M0 绘制](../src/triangle.cpp) · [M0 验证](validation/M0.md)

M2 的无窗口测试读取确定性 glTF/GLB、WaterBottle 和临时输入变体，对照已知节点、索引、像素和材质，并检查错误输入的诊断。真实窗口在 `AssetScene::draw` 后先读取当前展示场景的真实深度样本。指定随附的 `diagnostic.glb` 与 Base Color 时，使用正常取景相机投影六个预先写定的世界位置，直接检查四象限、第二材质和缩小的节点实例。随后使用固定矩阵进一步检查 sRGB/Linear、因子和 UV/TBN。全部采样发生在交换默认后缓冲之前。[CPU 资产回归](../tests/asset_tests.cpp) · [展示画面验证](../src/asset_scene.cpp) · [GPU 材质回归](../src/asset_smoke.cpp)

M1-R3 已修正。geometry 与 material 两条路径均将逆转置变换后的法线直接传给光栅器，在片段内归一化。将同一份 `varying.gltf` 放在非均匀缩放与变化顶点法线下，两条着色路径的中心实测均为 RGB (163,128,250)。分别把顶点阶段的过早归一化注回临时 geometry 和 material shader 时，对应像素断言必须拒绝。M1-R1 的对象移动、uniform 所属及寿命、部分场景上传失败后的释放由仓库中的实机探针覆盖，M1-R2 对常规展示路径的验证要求由上述资产场景六个像素点覆盖。[着色器负例驱动](../tests/run_gpu_checks.py) · [所有权探针](../src/ownership_smoke.cpp) · [设备与完整验证记录](validation/M2.md)

M3 的双精度参考用投影斜率分布和独立的 Smith 遮蔽表达式验证已知值、非对称角度、掠射与强度边界。GPU 夹具从生产材质程序的 HDR 附件读回 GL_FLOAT，分开检查漫反射、镜面、F0 和合成值，再从默认后缓冲读回 8 位显示结果。驱动故意改动临时 Shader 中的 BRDF、点源衰减、HDR 或显示编码，要求命中相应的像素断言。资源探针检查附件状态、尺寸切换、移动和失败回收。固定展厅与 WaterBottle 的普通场景在交换之前采样，人工验收单独记录。[双精度参考](../src/brdf_reference.hpp) · [GPU 数值读回](../src/pbr_smoke.cpp) · [HDR 资源探针](../src/hdr_smoke.cpp) · [故障驱动](../tests/run_pbr_checks.py) · [M3 验证](validation/M3.md)


M4 用常量 HDR 和非对称方向夹具对照逐面、逐 mip 输出，在 LUT 的非退化点对照独立 CPU 积分。M5 先验证光视锥边界，再读取遮挡物与接收面的深度和颜色，核对投影、偏置、过滤以及独立光照分量。两阶段都用临时修改后的 Shader 检查像素断言能否识别具体错误。[IBL 数学参考](../src/ibl_reference.hpp) · [IBL 实测](validation/M4.md) · [阴影夹具](../src/shadow_smoke.cpp) · [阴影实测](validation/M5.md)

M6 的无窗口资产测试覆盖共享、mip 预算和上传后释放，真实 GL 检查读取实际纹理各级尺寸、通道位数、缓冲字节及切换前后 HDR/深度样本。计时回归检验 JSON、CSV、预设和有效样本口径。M7 从包含中文与空格的仓库外目录启动安装结果，核对运行资源、许可和代表性 smoke。用户亲自观察与自动回归分开记录。[资产内存测试](../tests/asset_memory_tests.cpp) · [性能回归驱动](../tests/run_benchmark_checks.py) · [计时实验](PERFORMANCE.md) · [运行包](RUN_PACKAGE.md) · [人工回归清单](USER_REGRESSION.md)
