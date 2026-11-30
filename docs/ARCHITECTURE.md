# 资产、几何与渲染约定

默认的 `--scene geometry` 在一块 10 m 见方的地面上绘制一个立方体、一个球和一个倾斜椭球。球和椭球共用一份索引网格，各自提供模型矩阵与颜色。可从同一视角检查轮廓和遮挡、表面朝向、观察空间深度。[演示场景](../src/demo_scene.cpp)

`--scene assets` 打开 WaterBottle。加载器在 CPU 上解析选定的 glTF 场景，随后上传网格和纹理，在相同的轨道相机与窗口框架中显示八种材质输入视图或 Lit、Direct Diffuse、Direct Specular、F0。

`--scene pbr` 从固定正面相机显示 25 个球，也可切换单球编辑底色、金属度与感知粗糙度。[展厅](../src/pbr_scene.cpp)

## 一、哪些模块构成场景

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
5. 普通帧在三维绘制之后提交 ImGui，然后检查 GL 错误并交换缓冲。Smoke 的最后一帧跳过面板，在交换前执行采样。窗口提前关闭将使 smoke 失败。逐帧 GL 错误检查服务于本阶段画面诊断。[帧循环](../src/renderer.cpp) · [绘制入口](../src/demo_scene.cpp)

资产场景的同一帧由 `AssetScene::draw` 提供相机 View/Projection，并将眼睛的世界位置、灯光、当前视图和法线贴图开关传给 `AssetGpu::draw`。后者按节点实例设置 Model、normal matrix，再逐 primitive 绑定该材质可用的纹理与因子，提交索引绘制。Base Color 与 Emissive 预览在片段末尾执行一次显示编码，其他数据视图直接输出约定的数值。Lit、Direct Diffuse、Direct Specular 先由 `HdrTarget::begin` 绑定完整浮点 FBO 和深度状态。场景绘制结束后 `Presenter::draw` 绑定默认后缓冲、关闭 framebuffer sRGB，按 EV、Reinhard（或 Clamp 对照）和分段 sRGB 的顺序处理。ImGui 在显示 Pass 之后合成。[每帧的调用点](../src/renderer.cpp) · [材质绘制](../src/asset_gpu.cpp) · [显示转换](../assets/shaders/material.frag)

## 三、谁持有资源，何时销毁

`Buffer`、`VertexArray`、`ShaderProgram` 各独占一个 GL 对象。构造函数取得资源，析构函数释放资源，复制操作禁用。移动后源句柄清零，移动赋值先释放目标原句柄，自移动保留原对象。三角形和 Mesh 通过构造取得这些成员，省去了对同一实例反复初始化的入口。[所有权接口](../src/gpu.hpp) · [三角形](../src/triangle.cpp)

`ShaderProgram` 从运行时资源目录读取两个 Shader，输出驱动编译/链接日志及文件路径。临时 Shader 使用局部所有者。出错时栈展开释放已创建的对象。几何 program 在构造时缓存六个必需 uniform，缺失即报错。可选查询容许位置 −1。Uniform 持有 program 身份的弱引用，身份随 program 移动，原所有者析构后引用过期。上传前验证身份和生命周期，使用 OpenGL 4.1 的 `glProgramUniform*` 明确指定写入目标。[Shader 实现](../src/gpu.cpp)

程序化几何的临时 `MeshData` 在上传完成后即可销毁。每个 Mesh 的 VAO 保存顶点属性与索引缓冲绑定，两个 Buffer 分别持有顶点和索引。Scene 在 context 成为 current 后构造。退出帧循环时，先关闭 ImGui 的 OpenGL/GLFW 后端并销毁 ImGui context，再销毁场景的 VAO、缓冲和 program。最后销毁 GLFW 窗口及其 context、终止 GLFW。部分构造失败也遵循已构造成员逆序销毁的规则。[GPU 实现](../src/gpu.cpp) · [窗口作用域](../src/renderer.cpp)

`AssetScene::Model` 持有 `AssetData` 和 `AssetGpu`。CPU 侧仅保留项目自有的数组、字符串、矩阵和下标。图片解码缓冲通过 `stbi_image_free` 释放。GPU 侧同一 mesh 的多个节点共用顶点/索引缓冲与 VAO，场景内用图像身份、颜色语义、min/mag filter、wrapS/T 共同判定能否复用 `Texture2D`。WaterBottle 的 AO 和 Metallic-Roughness 共用其 ORM 图与采样器。用户切换模型时，先构造新模型并完成取景，然后替换场景所有者，失败会保留上一个模型和相机。所有场景 GL 对象先于 context 销毁。[场景所有者](../src/asset_scene.hpp) · [Texture2D 与上传路径](../src/asset_gpu.cpp)

PbrScene 持有一份已上传的 Mesh、材质程序、相机、灯光、单球材质及行列选择。每帧根据选择提交 1 或 25 次索引绘制。`drawFrames` 持有 HDR 目标与显示程序，移动目标时 FBO、颜色纹理、深度 renderbuffer 的所有权一起转移。同尺寸同格式复用，重分配时先验证新附件，完成后替换。不可绘制时释放目标并等待窗口事件。场景和 HDR 资源都在 GLFW 窗口作用域内释放。[球网格与材质数据](../src/pbr_scene.hpp) · [HDR 所有权](../src/hdr.cpp) · [帧循环](../src/renderer.cpp)

## 四、怎样验证

CPU 测试检查索引、绕序、退化三角形、接缝、顶点范围，使用已知点坐标验证 TRS、视图、投影和相机限制。法线用变换后三角形两条边的叉积给出独立参考。[几何与数学测试](../tests/geometry_tests.cpp)

GPU smoke 复用场景的 program 和绘制路径，在窗口默认 framebuffer 上画专用于采样的几何。遮挡夹具将 3 m 和 7 m 的方片以两种顺序绘制，分别读取重叠区和外围的颜色与真实深度，再验证线性灰度。法线夹具以旋转和非均匀缩放的斜面检测世界空间方向，以不同顶点法线检查片段插值后的归一化。受控负例包括禁用深度测试和上传直接模型矩阵。用户手动检查相机手感、窗口行为及展示场景。实测日志和状态单独记录。[GPU 夹具](../src/geometry_smoke.cpp) · [M1 验证](validation/M1.md)

M0 回归通过 `--scene triangle` 加载三顶点的彩色三角形。Triangle 持有独立 program、VBO、VAO，逐帧调用 `glDrawArrays` 并显示插值顶点色。末帧在窗口后缓冲检查背景和红绿蓝三个内点。[M0 绘制](../src/triangle.cpp) · [M0 验证](validation/M0.md)

M2 的无窗口测试读取确定性 glTF/GLB、WaterBottle 和临时输入变体，对照已知节点、索引、像素和材质，并检查错误输入的诊断。真实窗口在 `AssetScene::draw` 后先读取当前展示场景的真实深度样本。指定随附的 `diagnostic.glb` 与 Base Color 时，使用正常取景相机投影六个预先写定的世界位置，直接检查四象限、第二材质和缩小的节点实例。随后使用固定矩阵进一步检查 sRGB/Linear、因子和 UV/TBN。全部采样发生在交换默认后缓冲之前。[CPU 资产回归](../tests/asset_tests.cpp) · [展示画面验证](../src/asset_scene.cpp) · [GPU 材质回归](../src/asset_smoke.cpp)

M1-R3 已修正。geometry 与 material 两条路径均将逆转置变换后的法线直接传给光栅器，在片段内归一化。将同一份 `varying.gltf` 放在非均匀缩放与变化顶点法线下，两条着色路径的中心实测均为 RGB (163,128,250)。分别把顶点阶段的过早归一化注回临时 geometry 和 material shader 时，对应像素断言必须拒绝。M1-R1 的对象移动、uniform 所属及寿命、部分场景上传失败后的释放由仓库中的实机探针覆盖，M1-R2 对常规展示路径的验证要求由上述资产场景六个像素点覆盖。[着色器负例驱动](../tests/run_gpu_checks.py) · [所有权探针](../src/ownership_smoke.cpp) · [设备与完整验证记录](validation/M2.md)

M3 的双精度参考用投影斜率分布和独立的 Smith 遮蔽表达式验证已知值、非对称角度、掠射与强度边界。GPU 夹具从生产材质程序的 HDR 附件读回 GL_FLOAT，分开检查漫反射、镜面、F0 和合成值，再从默认后缓冲读回 8 位显示结果。驱动故意改动临时 Shader 中的 BRDF、点源衰减、HDR 或显示编码，要求命中相应的像素断言。资源探针检查附件状态、尺寸切换、移动和失败回收。固定展厅与 WaterBottle 的普通场景在交换之前采样，人工验收单独记录。[双精度参考](../src/brdf_reference.hpp) · [GPU 数值读回](../src/pbr_smoke.cpp) · [HDR 资源探针](../src/hdr_smoke.cpp) · [故障驱动](../tests/run_pbr_checks.py) · [M3 验证](validation/M3.md)
