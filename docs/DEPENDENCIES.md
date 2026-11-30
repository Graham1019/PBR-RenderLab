# 依赖与生成记录

M0 从上游发布标签解析出 commit，再将源码归档 URL 固定到完整 commit。三个构建依赖由 CMake FetchContent 获取，并在解包前校验 SHA-256。GLAD 的 C 源码、头文件和许可随仓库提交。版本选择与归档校验值见 [cmake/Dependencies.cmake](../cmake/Dependencies.cmake)。

| 组件 | 标签 | commit | M0 用途 | 许可与原始文件 |
| --- | --- | --- | --- | --- |
| GLFW | 3.4 | [`7b6aead9fb88b3623e3b3725ebb42670cbe4c579`](https://github.com/glfw/glfw/tree/7b6aead9fb88b3623e3b3725ebb42670cbe4c579) | 窗口、上下文、事件和 GL 函数地址 | [zlib/libpng](https://github.com/glfw/glfw/blob/7b6aead9fb88b3623e3b3725ebb42670cbe4c579/LICENSE.md) |
| GLM | 1.0.1 | [`0af55ccecd98d4e5a8d1fad7de25ba429d60e863`](https://github.com/g-truc/glm/tree/0af55ccecd98d4e5a8d1fad7de25ba429d60e863) | 顶点数据中的向量，按 header-only 使用 | [Happy Bunny 或 MIT](https://github.com/g-truc/glm/blob/0af55ccecd98d4e5a8d1fad7de25ba429d60e863/copying.txt) |
| Dear ImGui | v1.92.5 | [`6d910d5487d11ca567b61c7824b0c78c569d62f0`](https://github.com/ocornut/imgui/tree/6d910d5487d11ca567b61c7824b0c78c569d62f0) | 核心库及 GLFW、OpenGL3 后端，绘制诊断面板 | [MIT](https://github.com/ocornut/imgui/blob/6d910d5487d11ca567b61c7824b0c78c569d62f0/LICENSE.txt) |
| GLAD 生成器 | v2.0.8 | [`73db193f853e2ee079bf3ca8a64aa2eaf6459043`](https://github.com/Dav1dde/glad/tree/73db193f853e2ee079bf3ca8a64aa2eaf6459043) | 一次性生成 C 加载器，构建时直接编译生成物 | [生成器与 Khronos 输入许可](https://github.com/Dav1dde/glad/blob/73db193f853e2ee079bf3ca8a64aa2eaf6459043/LICENSE) |

可用 `git ls-remote --tags <上游 Git URL> 'refs/tags/<标签>' 'refs/tags/<标签>^{}'` 复核。GLFW 的 3.4 为附注标签，上表使用其剥离后的 commit。离线配置支持显式指定与上述提交一致的已解包源码目录，路径和配置方式见[构建说明](BUILD.md)。设置 `FETCHCONTENT_SOURCE_DIR_*` 后，调用者负责核对源码来源与版本。

## 复现 GLAD

从仓库根目录执行以下命令。这里使用 Python 3.9、Jinja2 3.1.6 和 MarkupSafe 3.0.3。所有操作均在临时构建目录内完成，最后比较生成结果。

```sh
mkdir -p build/glad-repro/source
curl -fL https://codeload.github.com/Dav1dde/glad/tar.gz/73db193f853e2ee079bf3ca8a64aa2eaf6459043 \
  -o build/glad-repro/generator.tar.gz
echo '33dbeae44d8315ece57e14eba4b1b4a02ac5406d1c4f49cd20048c91522a6b9a  build/glad-repro/generator.tar.gz' | shasum -a 256 -c -
tar -xzf build/glad-repro/generator.tar.gz -C build/glad-repro/source --strip-components=1
python3 -m venv build/glad-repro/venv
build/glad-repro/venv/bin/python -m pip install Jinja2==3.1.6 MarkupSafe==3.0.3
PYTHONPATH=build/glad-repro/source build/glad-repro/venv/bin/python -m glad \
  --reproducible --api gl:core=4.1 --extensions GL_KHR_debug,GL_ARB_debug_output \
  --out-path build/glad-repro/output c
diff -ru third_party/glad/include build/glad-repro/output/include
diff -ru third_party/glad/src build/glad-repro/output/src
```

`--reproducible` 使用该提交内的 Khronos XML 和平台头文件。两个扩展仅供运行时选择调试回调。加载器通过 GLFW 提供的地址查询函数初始化。ImGui 的 OpenGL3 后端保留该发布版自带的私有加载器。

| 生成文件 | SHA-256 |
| --- | --- |
| `include/glad/gl.h` | `3f2056ac1b919515c7b2711a449d3e9020119f66b975c7966f1481c7b39b0eb0` |
| `include/KHR/khrplatform.h` | `7b1e01aaa7ad8f6fc34b5c7bdf79ebf5189bb09e2c4d2e79fc5d350623d11e83` |
| `src/gl.c` | `12d75167acdeb32277dce4a7e46311e140d3c1ad90bc7facda92bfe0fa9b107a` |

生成的 `gl.h` 和 `gl.c` 保留上游 SPDX 标识 `(WTFPL OR CC0-1.0) AND Apache-2.0`。平台头文件保留原始 Khronos 声明。仓库内附[上游许可说明](../third_party/glad/LICENSE)、[CC0 1.0 正文](../third_party/glad/CC0-1.0.txt)和 [Apache 2.0 正文](../third_party/glad/Apache-2.0.txt)。生成代码的许可选择见 [GLAD 上游说明](https://github.com/Dav1dde/glad/blob/73db193f853e2ee079bf3ca8a64aa2eaf6459043/README.md#license)。
