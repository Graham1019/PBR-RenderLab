# M1 架构与渲染约定

默认场景在一块 10 m 见方的地面上绘制一个立方体、一个球和一个倾斜椭球。球和椭球共用一份索引网格，各自提供模型矩阵与颜色。可从同一视角检查轮廓和遮挡、表面朝向、观察空间深度。[演示场景](../src/demo_scene.cpp)

## 一、哪些模块构成场景

| 模块 | 职责 |
| --- | --- |
| 几何数据与生成器 | 在 CPU 上生成顶点和三角形索引。每个顶点含局部位置、单位法线、UV。每三个 32 位无符号索引描述一个正面逆时针三角形。[geometry.hpp](../src/geometry.hpp) · [geometry.cpp](../src/geometry.cpp) |
| 变换与轨道相机 | 从物体姿态计算模型和法线矩阵，从相机位置、目标和实际像素宽高计算观察与投影矩阵。[scene_math.cpp](../src/scene_math.cpp) |
| GPU 对象 | 编译链接 GLSL、查询 uniform、上传顶点和索引、配置 VAO 并绘制。几何 program 复用于日常渲染和图形 smoke。[gpu.cpp](../src/gpu.cpp) |
| 固定场景 | 持有相机、视图模式、物体姿态，以及地面、立方体、球的 GPU 网格。椭球的中心高度取变换后球面在世界 Y 轴上的半径，使其底端落在地面。[demo_scene.cpp](../src/demo_scene.cpp) |
| 应用与窗口 | 选择场景和资源目录，创建并绑定 GLFW context，加载 GLAD，查询设备和实际 depth attachment，处理输入和帧循环，绘制 ImGui 诊断面板。[cli.cpp](../src/cli.cpp) · [renderer.cpp](../src/renderer.cpp) |

### 几何布局

- 立方体的边长参数以米为单位。六个面各有四个顶点和一条恒定面法线，共 24 个顶点、12 个三角形。棱边两侧各使用所在面的法线。
- 地面位于原点处的 XZ 平面，正面法线为 +Y，四个顶点组成两个三角形。
- UV 球体以半径、经度分段数 `s` 和纬度分段数 `t` 定义。每个中间纬圈有 `s+1` 个顶点，其中 U=0 与 U=1 处的位置、法线相同。每个极点按扇区分配极点顶点，U 取相邻两条经线的中点，每个扇区在每个极冠各贡献一个三角形。总计 `(t−1)(s+1)+2s` 个顶点、`2s(t−1)` 个三角形。默认分段 48×24。
- 长度/半径接受 [0.0001, 10000] m。球体经度范围为 [3, 512]，纬度范围为 [2, 256]。UV 作为顶点属性上传，首次贴图采样安排在 M2。[几何生成](../src/geometry.cpp)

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
worldNormalAtVertex     = normalize(N × localNormal)
worldNormalAtFragment   = normalize(interpolatedWorldNormal)
```

观察矩阵显式使用 `lookAtRH`。透视投影显式使用 `perspectiveRH_NO`，近、远裁剪面分别映射至 OpenGL NDC 深度 −1、+1。窗口深度范围为 [0, 1]，清除值 1，比较函数 `GL_LESS`，深度写入开启。请求 24 位深度缓冲，启动时通过默认 framebuffer 的 `GL_DEPTH` attachment 查询实际位数。[相机实现](../src/scene_math.cpp) · [窗口状态](../src/renderer.cpp)

| 视图或缓冲 | 数值来源与读法 |
| --- | --- |
| Unlit | 片段直接输出物体的诊断 RGB。 |
| World Normal | 片段将归一化世界法线编码为 `0.5 × n + 0.5`。向上的地面约为 RGB (128, 255, 128)。 |
| Linear Depth | 顶点产生眼空间深度 `d = −viewPosition.z`，片段将透视正确插值后的 `d` 映射为 `clamp((d − 1 m) / 14 m, 0, 1)`。1 m 为黑，15 m 为白。该灰度写入颜色缓冲。 |
| Depth attachment | 光栅化和深度测试使用窗口深度。对透视 near=n、far=f 和眼空间距离 d，其值为 `f/(f−n) − f×n/((f−n)×d)`。Smoke 通过 `glReadPixels(GL_DEPTH_COMPONENT, GL_FLOAT)` 直接读回。 |

诊断绘制关闭 framebuffer sRGB 转换，颜色和法线编码直接进入窗口颜色缓冲。HDR、曝光和输出色彩管理安排在后续阶段。[顶点 Shader](../assets/shaders/geometry.vert) · [片段 Shader](../assets/shaders/geometry.frag)

## 二、一帧在哪里执行

1. 主线程的 `drawFrames` 处理 GLFW 事件并查询逻辑窗体和 framebuffer 像素尺寸。最小化或零尺寸时等待事件，清除上一帧的时间点和拖动状态。诊断面板以 `steady_clock` 显示相邻可绘制帧的墙钟间隔，其中包括事件处理与交换等待。
2. 普通帧启动 ImGui 新帧，依据鼠标/键盘捕获标志分发相机操作。视口内右键拖动改变 yaw/pitch，滚轮改变距离，R 或按钮恢复初始姿态。失焦和松键撤销拖动。Escape 与系统关闭事件由窗口处理。
3. 轨道目标为 (0, 0.8, 0) m。初始 yaw 20°、pitch 19°、距离 8 m，pitch 限于 ±85°、距离限于 [1.5, 30] m。垂直 FOV 为 48°，裁剪面为 0.1 m 和 100 m。视口和投影均依据实际 framebuffer 像素尺寸更新。
4. `beginSceneFrame` 设置视口、深度写入、比较函数、正面绕序和剔除状态，清除颜色及深度。随后 `DemoScene::draw` 计算各物体的矩阵并调用 `GeometryProgram::draw`。Program 上传 uniform 后绑定，Mesh 绑定 VAO 并发出 `glDrawElements(GL_TRIANGLES, …, GL_UNSIGNED_INT, …)`。
5. 普通帧在三维绘制之后提交 ImGui，然后检查 GL 错误并交换缓冲。Smoke 的最后一帧跳过面板，在交换前执行采样。窗口提前关闭将使 smoke 失败。逐帧 GL 错误检查服务于本阶段画面诊断。[帧循环](../src/renderer.cpp) · [绘制入口](../src/demo_scene.cpp)

## 三、谁持有资源，何时销毁

`Buffer`、`VertexArray`、`ShaderProgram` 各独占一个 GL 对象。构造函数取得资源，析构函数释放资源，复制操作禁用。移动后源句柄清零，移动赋值先释放目标原句柄，自移动保留原对象。三角形和 Mesh 通过构造取得这些成员，省去了对同一实例反复初始化的入口。[所有权接口](../src/gpu.hpp) · [三角形](../src/triangle.cpp)

`ShaderProgram` 从运行时资源目录读取两个 Shader，输出驱动编译/链接日志及文件路径。临时 Shader 使用局部所有者。出错时栈展开释放已创建的对象。几何 program 在构造时缓存六个必需 uniform，缺失即报错。可选查询容许位置 −1。上传前验证 uniform 所属 program，使用 OpenGL 4.1 的 `glProgramUniform*` 明确指定写入目标。[Shader 实现](../src/gpu.cpp)

程序化几何的临时 `MeshData` 在上传完成后即可销毁。每个 Mesh 的 VAO 保存顶点属性与索引缓冲绑定，两个 Buffer 分别持有顶点和索引。Scene 在 context 成为 current 后构造。退出帧循环时，先关闭 ImGui 的 OpenGL/GLFW 后端并销毁 ImGui context，再销毁场景的 VAO、缓冲和 program。最后销毁 GLFW 窗口及其 context、终止 GLFW。部分构造失败也遵循已构造成员逆序销毁的规则。[GPU 实现](../src/gpu.cpp) · [窗口作用域](../src/renderer.cpp)

## 四、怎样验证

CPU 测试检查索引、绕序、退化三角形、接缝、顶点范围，使用已知点坐标验证 TRS、视图、投影和相机限制。法线用变换后三角形两条边的叉积给出独立参考。[几何与数学测试](../tests/geometry_tests.cpp)

GPU smoke 复用场景的 program 和绘制路径，在窗口默认 framebuffer 上画专用于采样的几何。遮挡夹具将 3 m 和 7 m 的方片以两种顺序绘制，分别读取重叠区和外围的颜色与真实深度，再验证线性灰度。法线夹具以旋转和非均匀缩放的斜面检测世界空间方向，以不同顶点法线检查片段插值后的归一化。受控负例包括禁用深度测试和上传直接模型矩阵。用户手动检查相机手感、窗口行为及展示场景。实测日志和状态单独记录。[GPU 夹具](../src/geometry_smoke.cpp) · [M1 验证](validation/M1.md)

M0 回归通过 `--scene triangle` 加载三顶点的彩色三角形。Triangle 持有独立 program、VBO、VAO，逐帧调用 `glDrawArrays` 并显示插值顶点色。末帧在窗口后缓冲检查背景和红绿蓝三个内点。[M0 绘制](../src/triangle.cpp) · [M0 验证](validation/M0.md)

## M2 计划输入

M2 需要选定模型格式、支持子集、带许可证和预期画面的测试资产，明确导入时的单位、手性、UV 和贴图通道语义。CPU 端可将导入几何转换为已有的 `Vertex`、`MeshData` 与项目坐标，再复用索引上传、相机和法线调试。材质、纹理与导入器列于路线图的 M2 计划。[阶段路线](ROADMAP.md)
