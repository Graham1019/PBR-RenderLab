# M0 架构与源码入口

M0 的绘制数据只有三个二维顶点。每个顶点包含裁剪空间位置和 RGB 颜色。顶点 Shader 写 gl_Position 并传递颜色，光栅化阶段进行插值，片段 Shader 把所得颜色写入窗口颜色缓冲。

## 新增功能和所有者

| 文件 / 对象 | 职责与关键数据 |
| --- | --- |
| [main.cpp](../src/main.cpp)、[cli.cpp](../src/cli.cpp) | 主线程解析参数，处理 help/错误，确定资源根，进入 runRenderer。显式相对路径相对于启动目录，默认路径相对于程序自身。 |
| [renderer.cpp](../src/renderer.cpp) 的 runRenderer | 持有 GLFW 会话和窗口。创建请求的 Core context，绑定后加载 GLAD，再从驱动查询版本、profile、设备与诊断能力。 |
| 同文件的 drawFrames 和 DiagnosticPanel | drawFrames 持有三角形、面板、相邻绘制帧时间点和 smoke 计数。面板持有 ImGui context 与两个后端的初始化状态。 |
| [triangle.cpp](../src/triangle.cpp) 的 Triangle 和 Shader | CPU 顶点数组提供 GLM 向量的位置、颜色；VBO 保存上传数据，VAO 保存顶点输入描述，program 保存成功链接的程序。临时 Shader 在组装程序的作用域内释放。 |
| [triangle.vert](../assets/shaders/triangle.vert)、[triangle.frag](../assets/shaders/triangle.frag) | GLSL 410 core 的两个阶段。位置与颜色使用显式 attribute location；片段输出位于 location 0。 |

## 一帧在哪里执行

1. `drawFrames` 在主线程调用 `glfwPollEvents`。窗口关闭或 Escape 可结束循环。
2. 分别查询逻辑窗口尺寸和 framebuffer 像素尺寸。framebuffer 有零边或窗口已最小化时，通过 `glfwWaitEventsTimeout` 等待事件，恢复后重新查询。
3. 用 `steady_clock` 记录相邻可绘制帧的墙钟间隔。该值可包含事件、刷新同步与恢复等待。VSync 状态来自对交换间隔 1 的请求结果。
4. 以 framebuffer 像素尺寸设置 `glViewport` 后清屏。`Triangle::draw` 绑定 program 和 VAO，调用 `glDrawArrays(GL_TRIANGLES, 0, 3)`。
5. 普通帧通过 ImGui 的 GLFW/OpenGL3 后端提交面板。Smoke 的最后一帧跳过面板，读取交换前的后缓冲，对一个背景点和三个三角形内点做颜色容差检查。
6. 检查 GL 错误并交换缓冲区。普通模式继续处理下一帧，smoke 达到指定帧数时退出。

## 初始化失败和退出

GPU 资源在 context 已设为 current 且 GLAD 加载成功后创建。面板与三角形对象先构造、再初始化，因而构建中途抛出异常也会触发析构。先关闭已成功初始化的 ImGui OpenGL 和 GLFW 后端、销毁 ImGui context，再释放 VAO、VBO 和 program。正常路径在窗口仍然有效时检查收尾 GL 错误。随后销毁窗口及其 context，最后终止 GLFW。初始化窗口失败时只释放已经取得的资源。

## 怎样验证

CPU 测试从参数解析与资源目录选择进入。图形 smoke 则使用同一个应用入口、同一套 GLSL 和 GPU 绘制路径。普通模式的窗口交互、异常 Shader 的退出码和实机像素值见 [M0 验证记录](validation/M0.md)。相机、模型格式、材质和颜色约定列在 [后续计划](ROADMAP.md)。
