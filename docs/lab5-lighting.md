# 实验五：简单光照明模型

实验五在课程 PDF 中标注为选做。本次实现独立于二维 `Scene`/`.cgl` 文档的三维查看模式：从 OBJ 文件导入模型，用软件光栅化生成 800 × 600 像素，并逐像素计算 Lambert 或 Phong 光照。

## 需求映射

| 课程要求 | 实现 |
| --- | --- |
| 通过文件导入模型数据 | OBJ 文本格式，支持 `v` / `vn` / `f` |
| 三维模型的 Lambert 渲染 | 环境光 + 漫反射，逐像素 |
| 三维模型的 Phong 渲染 | 环境光 + 漫反射 + 镜面反射，逐像素 |
| 挑战：计算光照所需主要数据 | 缺失 `vn` 时按面积加权自动生成顶点法线；计算 N/L/V/R 向量 |
| 人机交互 | 鼠标拖动轨道旋转、滚轮缩放；菜单和侧栏切换 |

## 算法与管线

1. **模型导入**（`include/graphics3d/obj_loader.hpp`）
   - 只解析 `v`、`vn`、`f`；`vt`、`mtllib`、`usemtl`、`o`、`g`、`s` 忽略。
   - 面可为任意多边形，按扇形三角化；支持负索引、`v//vn`、`v/vt/vn`。
   - 每个面角按 `(顶点索引, 法线索引)` 去重；同一位置可以因法线不同而拆成多个渲染顶点。
   - 缺少 `vn` 或法线为零时，用三角形叉积的面积加权和生成顶点法线（挑战题）。若仍退化，回退到 `(0,0,1)`。
   - 限制：最多 200000 个顶点、200000 条法线、400000 个三角形；坐标必须有限且绝对值不超过 1000000。

2. **相机**（`camera3d.hpp`）
   - 轨道相机，Y 轴向上；`eye = target + distance * (sin(yaw)cos(pitch), sin(pitch), cos(yaw)cos(pitch))`。
   - 透视投影，垂直视场角 0.9 rad（约 51.6°），近平面 0.05，远平面 1000。
   - 导入后按模型包围球自动取景，`distance = radius / sin(fov/2) * 1.3`。
   - 鼠标横向拖动改变 yaw，纵向改变 pitch（限制 ±1.45 rad）；滚轮按 1.12 的指数缩放。

3. **光栅化**（`render3d.hpp`）
   - 世界坐标经视图矩阵进入相机空间，先在相机空间对近平面做 Sutherland–Hodgman 裁剪，再投影到 NDC 和 800 × 600 视口。
   - 屏幕空间边函数计算重心坐标；背面剔除用世界空间面法线与 `eye - p` 的点积。
   - Z-buffer 保存 NDC 深度，逐像素深度测试；世界坐标和法线按 `1/w` 做透视校正插值。
   - 三角形跨过相机近平面时裁剪成 3～4 个顶点再扇形三角化，避免投影翻转。
   - 背景色默认 `(245, 246, 248)`；不做抗锯齿、阴影、纹理和多光源。

4. **光照**（`lighting3d.hpp`）
   - 单方向光；`towardLight` 表示从表面指向光源的方向，默认 `(0.35, 0.72, 0.60)`。
   - 环境光为白色，系数 `ka`；漫反射 `kd * max(N·L, 0) * lightColor`。
   - Lambert：`base * (ka + kd * max(N·L,0) * light)`。
   - Phong：在 Lambert 基础上加 `ks * max(R·V, 0)^shininess * light`，其中 `R = 2(N·L)N - L`。
   - 材质默认橙色 `(222,146,82)`，`ka=0.18`、`kd=0.82`、`ks=0.45`、`shininess=48`。
   - 结果为线性颜色直接量化到 0～255，未做 gamma 校正。

## 交互

### 鼠标与侧栏

- 左侧工具列表新增“三维模型”；选中后进入三维视图。
- 顶部“实验五”菜单：`导入 OBJ 模型…`、`Lambert 光照`、`Phong 光照`、`重置视角`、`返回二维视图`。
- 三维视图中左键拖动旋转，滚轮缩放；Esc 先结束拖动，再按一次返回二维；选择任意二维工具也会返回二维。
- 侧栏显示模型名、三角形数和当前光照模型；隐藏二维曲线参数面板，避免误操作。
- 文件对话框只列出 `*.obj`，路径按 UTF-8 传递。

### 控制台

| 命令 | 作用 |
| --- | --- |
| `model <路径>` | 导入 OBJ 并进入三维视图 |
| `shading lambert` / `shading phong` | 切换光照模型 |
| `light x y z` | 设置表面指向光源的方向，自动归一化；零向量拒绝 |
| `camera reset` | 按模型包围球重新取景 |
| `camera yaw pitch distance` | 设置相机角度（度）和距离 |
| `material r g b [shininess]` | 设置材质颜色和高光指数 1～256 |
| `render` | 重新渲染并输出三角形/剔除/像素统计 |
| `saveppm <路径>` | 将当前 800 × 600 画面写成二进制 PPM（P6） |
| `modelinfo` | 输出模型、法线来源、光照和相机参数 |
| `2d` / `back` | 返回二维视图 |
| `view3d` / `3d` | 进入三维视图 |

示例：

```text
model examples/models/sphere.obj
shading phong
light 0.35 0.72 0.60
render
saveppm build/sphere_phong.ppm
```

## 示例模型

| 文件 | 说明 |
| --- | --- |
| `examples/models/cube.obj` | 单位立方体，带 6 个面法线，用于验证平面着色和背面剔除 |
| `examples/models/sphere.obj` | 32 × 16 UV 球，带平滑法线，用于对比 Lambert/Phong |
| `examples/models/pyramid.obj` | 方锥，不带 `vn`，用于验证自动法线和挑战题 |

## 代码结构

| 文件 | 职责 |
| --- | --- |
| `include/graphics3d/math3d.hpp` | `Vec3`/`Vec4`/`Mat4`，透视、lookAt、旋转 |
| `include/graphics3d/mesh3d.hpp` | 网格顶点、三角形、包围盒 |
| `include/graphics3d/obj_loader.hpp` | OBJ 解析、三角化、自动法线 |
| `include/graphics3d/camera3d.hpp` | 轨道相机 |
| `include/graphics3d/lighting3d.hpp` | Lambert/Phong 逐像素光照 |
| `include/graphics3d/render3d.hpp` | 近平面裁剪、光栅化、Z-buffer |
| `src/main.cpp` | 三维状态、命令、显示缓冲与二维视图切换 |
| `src/win32_window.cpp` | “实验五”菜单、文件对话框调用、滚轮、侧栏 |
| `src/win32_document_ui.cpp` | OBJ 文件选择对话框 |
| `tests/lighting3d_test.cpp` | 数学、OBJ、自动法线、光照、深度和裁剪测试 |

三维渲染结果写入独立的 `graphics::Canvas`，通过既有 `WindowCallbacks::displayCanvas` 展示；不修改二维 `Scene`、`.cgl` 文档、撤销历史或实验一～四的任何语义。

## 验证

2026-11-01 Windows（MinGW-w64 g++ 16.1.0）：

- `build.ps1 -Test`：**17 组 C++ 测试全部通过**，新增 `lighting3d_test` 覆盖矩阵/相机、OBJ 合法与非法输入、负索引、立方体 24 顶点/12 三角形、自动法线、Lambert/Phong 数值、背景、Z-buffer 前后遮挡和近平面裁剪。
- `tests/command_smoke.py`：实验一～五全部命令回归通过，包括模型导入、着色切换、光源、相机、PPM 导出、自动法线和非法输入。
- Win32 原生窗口：已截图确认“实验五”菜单、侧栏“三维模型”、`sphere.obj` 的 Phong 渲染和控制台加载流程。
- 视觉对比：Lambert 只有明暗渐变，Phong 在球面出现高光；立方体显示 3 个可见面，背面剔除生效。
- macOS：本次按约定只做 Windows，未添加 macOS 菜单/文件对话框，也未在 macOS 编译验收。

## 已知限制

- 不支持 MTL、纹理、透明材质、阴影、多光源、HDR 或抗锯齿。
- 所有面使用同一材质；OBJ 的 `usemtl` 被忽略。
- B 样条式“光滑/平面”切换未提供；缺 `vn` 的模型按面积加权顶点法线做平滑着色，金字塔等硬边模型会显得圆滑。
- 三维模型不写入 `.cgl`，关闭程序后需要重新导入。
- 只实现 Windows 原生入口；macOS 仍可用控制台加载模型但没有“实验五”菜单和鼠标轨道交互。
- 方向光不衰减；Phong 高光为经典 Phong，不是 Blinn–Phong。
