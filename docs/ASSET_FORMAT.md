# M2 静态资产导入

`importAsset(path)` 在没有 OpenGL context 的进程中读取、校验并解码资产。返回值拥有顶点、索引、RGBA8 像素、材质和节点矩阵。解析器及源文件字节在返回时释放。渲染线程随后上传网格与纹理。[CPU 数据接口](../src/asset.hpp) · [导入器](../src/asset.cpp)

## 支持矩阵

| 输入 | M2 约定 |
| --- | --- |
| 容器 | glTF 2.0，扩展名 `.gltf` 或 `.glb`。GLB 接受版本 2、JSON 块及可选 BIN 块，检查容器长度、块长度和填充。 |
| 资源 | 允许资产文件所在目录及其子目录中的 buffer、PNG、JPEG。GLB 可将第一个 buffer 嵌入 BIN 块，图片可存入具备匹配 MIME 的未交错 bufferView。 |
| Scene | 使用显式默认 scene，省略时选择 `scenes[0]`。必须有可绘制网格。数据结构按当前场景遍历顺序编号，只解码被引用的材质与图像。 |
| 层级 | 父节点先于子节点，保留 parent、local、world 和可选 mesh 引用。局部矩阵来自 matrix 或 TRS，其中 rotation 使用 xyzw 单位四元数，world = parentWorld × local。每个世界矩阵需有限、可逆、正行列式。局部 matrix 需为可分解的仿射 TRS，层级组合保留完整矩阵。 |
| 几何 | 静态 TRIANGLES，允许多 mesh、多 primitive 和复用 mesh 的多个节点。索引为无归一化的 u8/u16/u32，禁用保留的 primitive restart 索引。有索引时检查范围，无索引时显式生成 0 到 n−1。 |
| 顶点 | 必须有 FLOAT VEC3 POSITION 与单位 NORMAL。可选 FLOAT VEC4 TANGENT、TEXCOORD_0。UV 接受 FLOAT VEC2 或 normalized u8/u16 VEC2。贴图材质要求对应 UV。支持合法的 accessor offset、bufferView offset 及交错 byteStride，检查对齐、跨度和顶点属性数量。 |
| 材质 | 核心 metallic-roughness、单面 OPAQUE、五个标准贴图槽和其因子。每个 primitive 指向自己的材质，未指定时绑定共享的 glTF 默认材质。通道和采样器默认值见[材质约定](MATERIAL_CONVENTIONS.md)。 |
| 图片 | PNG/JPEG 解码为首行在前的 RGBA8。PNG 检查块界限、CRC、IEND。JPEG 要求 SOI 与末尾 EOI。外部图像可以由内容识别，声明 MIME 时须匹配。解码后由 stb_image 对应函数释放临时像素。 |
| 拒绝 | 动画、skin、morph、稀疏或无 bufferView 的 accessor、镜像或奇异世界变换、第二套 UV、COLOR_0、其他顶点属性、双面与透明材质、场景相机/灯光、材质变体、压缩几何或纹理。任何声明的 required 或 used extension 均报告名称并拒绝。 |

先验证全部 bufferView 与 accessor 的字节范围及对齐，再调用 cgltf 的结构校验。仅在成功后将持有的原始 buffer 绑定到解析对象。逐顶点使用 cgltf accessor 接口并检查位置、法线、切线和 UV 有限，逐索引比较实际顶点数。解析层无效的引用报告文件与 cgltf 阶段。场景转换失败的诊断进一步给出 node、mesh、primitive、material、图像等可定位信息。此矩阵覆盖本阶段使用的子集。完整的 glTF schema 和 conformance 测试超出本阶段范围。[glTF 2.0 规范](https://registry.khronos.org/glTF/specs/2.0/glTF-2.0.html)

## 文件与分配上限

原生 `std::filesystem::path` 和二进制文件流读取实际字节，cgltf/stb_image 在内存中解析。URI 使用 UTF-8 相对路径，允许子目录、文字空格与中文。百分号编码、data URI、URL、盘符、网络共享、绝对路径、反斜杠、查询、片段、设备名及 `..` 分量均拒绝。解析符号链接后再次核对最终位置在资产根内。路径检查适用于外部 buffer 和图像。

| 资源 | 上限 |
| --- | --- |
| 单个输入文件 / 所有读取字节累计 | 64 / 128 MiB |
| JSON / 解析器累计分配 / JSON 嵌套 | 8 MiB / 64 MiB / 128 层 |
| buffer 数 / node 数 / 场景层级深度 | 512 / 4096 / 从根深度 0 起至 128 |
| 场景网格 | 100 万个结果顶点、300 万个索引。相同 mesh 的实例共享一次导入。单 primitive 用 MikkTSpace 的角点上限为 100 万。 |
| 图像 | 宽高各至多 8192，单图 RGBA8 至多 64 MiB，场景累计至多 192 MiB。stb 临时缓冲及其输出合计至多 256 MiB/解码线程。 |

范围判断先比较剩余空间，再以除法验证最后一个元素的跨度。读取外部 buffer 时比对实际长度和声明长度。GLB BIN 允许对应 buffer 后的至多三个填充字节。

## 切线与资源复用

CPU 保留合法源切线的单位方向与 ±1 手性。采样法线图又缺少 TANGENT 时，MikkTSpace 在源 UV 上生成 per-corner 切线。相同原始顶点只有在输出四个切线分量一致时才共享，新方向或新手性分配单独顶点。生成路径遇到 UV 面积行列式绝对值小于 1e−12 的三角形时报告错误。真实资产已提供切线时，这类三角形改用几何法线，分离其顶点并在内部存储 w=0，计入 `PrimitiveData::geometricNormalFaces`。有有效 UV 面积的三角形要求角点手性一致。非单位或近乎平行于 N 的源切线拒绝。最终正交化在片段阶段执行。[切线生成和退化面处理](../src/asset_tangents.cpp)

WaterBottle 的 4510 个三角形中有 80 个 UV 面积为零且手性混合，源切线最大 |dot(N,T)| 约 0.2562。几何法线降级将这 80 个面的 82 个顶点单独编号，2549 个源顶点得到 2631 个上传顶点。其余面保留法线贴图采样。[模型归属](ASSET_LICENSES.md)

同一文件来源或同一内嵌 bufferView 的图片在场景中共享解码结果。纹理绑定以图片编号、颜色语义和 glTF sampler 区分 GL 纹理。同一个源 mesh 被多个节点引用时，其 primitive 和上传网格共享，各实例分别传入世界矩阵。[CPU 资产类型](../src/asset.hpp) · [GPU 场景](../src/asset_gpu.cpp)
