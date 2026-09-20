# 实验一集成接口与约定

本文描述三题与挑战题整合后的实际接口，替代最初的协作提案。早期提案保留在Git历史中。

## 1. 共同流程

几何对象 → 有序中心线 → `rasterizeStroke` → 覆盖像素 → `Canvas::setPixel`。

图元的输入参数可以不同；统一的是像素输出形式与样式处理，不应把键盘、鼠标或窗口调用写进几何算法。

## 2. 几何与中心线

```cpp
std::vector<Point> rasterizeLine(Point start, Point end);
std::vector<Point> rasterizeArc(const ArcSegment& arc);
std::vector<Point> rasterizeArc(const ArcByEndpoints& arc);
std::vector<Point> rasterizeArc(const ArcThroughThreePoints& arc);
```

| 结构 | 几何字段 | 约定 |
| --- | --- | --- |
| `LineSegment` | `start`、`end` | 包含端点，反向输入严格反转；同点为一个中心像素 |
| `ArcSegment` | `center`、`radius`、`startAngleRad`、`endAngleRad` | 内部弧度，控制台角度；从起始角逆时针到终止角，模2π相同表示整圆 |
| `ArcByEndpoints` | `start`、`end`、`radius`、`side` | 浮点半径；side为±1选择圆心，输出劣弧；重合端点拒绝 |
| `ArcThroughThreePoints` | `start`、`end`、`through` | 选择从start经过through到end的弧；共线或重复点拒绝 |

这些结构均带 `StrokeStyle stroke`。中心线算法不读取样式。

角度基于 `atan2(-(y-cy), x-cx)`：屏幕0°向右、90°向上，正向为视觉逆时针。中点圆按角度筛选整数像素，首末像素是圆周上符合角度范围的像素，不保证任意浮点角度对应的理想端点恰好存在。极短角度区间可能没有中心像素。

挑战题保留浮点圆心，按0.5像素弧长采样并舍入，而非复用整数圆心中点算法。两端点精确贴合；一般曲线是栅格近似。

## 3. 样式模块

```cpp
std::vector<Point> rasterizeStroke(
    const std::vector<Point>& centerline,
    const StrokeStyle& style,
    bool closed = false);
```

- `centerline` 必须按路径顺序排列。直线或圆弧共用该接口。
- 宽度1实线原样返回；宽度1虚线保留路径顺序；宽度大于1返回去重覆盖集合。
- 先按完整路径计算距离与法向，只在虚线实段填充横截面，防止跨空段估算方向。
- 闭合圆传 `closed=true`，用于首尾法向；固定虚线周期在接缝处可能截断。
- 偶数宽度的半像素平局取较大坐标；同点路径为w×w方点。斜向厚度允许栅格近似误差。
- `style.color` 不参与像素位置计算，在写入Canvas时使用。

所有生成阶段都先完整返回像素再写画布，生成失败不保存图形或部分着色。头文件中的上限控制内存与运行时间，坐标可见范围由Canvas独立处理。

## 4. 输入与显示

- `LineTool::click`：起点、终点，返回可选线段。
- `ArcTool::click`：圆心、起点、终点方向，返回可选圆心角圆弧。
- `Arc3Tool::click`：起点、终点、弧上一点，返回可选三点圆弧。
- 每个工具提供取消/状态查询；切换到其他模式和清空重置待选点，重选当前工具保留选点。
- `ToolOption{id, label, instruction}` 由应用提供；`selectedTool()` 返回当前标识，`onToolSelected(id)` 直接选择模式。窗口只展示列表，不理解具体图形，列表可滚动。
- `WindowCallbacks` 分发控制台行、画布点击、取消、工具选择，并由应用提供标题、工具列表及当前选中工具。
- Win32侧栏宽200像素；窗口层从点击x坐标减去200再交给图形工具，画布内y坐标不变。原始侧栏点击不进入绘图工具。

后续实验新增变换、裁剪、填充时优先扩展几何及算法层，并保持输入设备与显示库隔离。当前没有实现这些后续实验。
