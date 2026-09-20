> 历史说明：本文保留圆弧分支作者的原始讲解。当前整合接口、构建脚本和坐标约定以 README 与 docs/lab1-extension-interfaces.md 为准。

# 圆弧绘制扩展

这一阶段在实验一第 1 题的直线功能之上，新增了 Bresenham 中点圆算法实现的圆弧绘制，并在画布窗口顶部加入了「切换直线 / 圆弧」按钮。原有直线输入、Bresenham 直线生成、两次点击选点、清空与退出等功能保持不变；圆弧功能以新文件形式独立引入，不与直线共享状态，只在窗口层与应用层叠加。

## 圆弧支持的输入路径

- **键盘**：在控制台输入 `圆心 x 圆心 y 半径 起始角 终止角`，角度以度为单位。
- **鼠标**：在画布内左键点击三次，依次选择圆心、圆弧起点、圆弧终点。

## 模式切换

- 点击画布窗口顶部工具栏里的按钮；
- 在控制台输入 `m`。

---

## 文件职责（新增部分）

| 文件 | 作用 |
| --- | --- |
| `include/graphics/arc_segment.hpp` | 圆弧几何数据定义，包含圆心、半径、起止角与颜色，供算法、交互与窗口层共用。 |
| `include/graphics/rasterize_arc.hpp` | 圆弧算法的公开接口，接受几何参数并返回有序像素坐标。 |
| `src/rasterize_arc.cpp` | Bresenham 中点圆算法实现，含八对称发射、角度过滤、去重与排序。 |
| `include/interaction/arc_tool.hpp` | 与平台无关的「三次选点」状态；依次记录圆心、起点、终点，第三次点击返回 `ArcSegment`，支持取消。 |
| `src/arc_tool.cpp` | `ArcTool` 的状态转移与角度/半径换算。 |
| `tests/rasterize_arc_test.cpp` | 圆弧算法的边界用例、几何正确性与去重验证。 |

## 文件职责（原有文件的修改部分）

- `src/win32_window.cpp`、`src/win32_window.hpp`：
新增 `buttonLabel` 与 `onButtonClick` 两个回调；在客户区顶部加入 44 像素高的工具栏区域，把工具栏以内的鼠标点击映射为按钮事件，把工具栏以下的点击换算回画布坐标（`y - kToolbarHeight`）。

- `src/main.cpp`：
新增 `DrawMode` 模式状态与 `ArcTool`；
键盘解析根据模式选择直线或圆弧，鼠标输入按 `arcTool` 的三段式推进；标题与按钮文案随模式变化。

- `build.ps1`：
主构建的源文件列表新增 `src\rasterize_arc.cpp`、`src\arc_tool.cpp`；测试循环新增 `rasterize_arc_test`，并为该测试追加 `src\rasterize_arc.cpp` 依赖。

---

## 圆弧几何数据


2.1 include/graphics/arc_segment.hpp
新增 ArcSegment 结构体，字段如下：

字段	    类型	含义
center	    Point	圆心，整数像素坐标。
radius	    int	半径（像素）小于 0 视为无效输入。
startAngleRad	double	起始角，弧度。
endAngleRad	double	终止角，弧度。
color	    Color	描边颜色，默认黑色。
设计要点

圆心、半径使用整数，与画布像素坐标一致；半径小于 0 视为无效输入。

起止角使用弧度保存，避免每次调用算法时重复做角度换算。

角度约定与屏幕坐标一致：以圆心为原点，角度 = atan2(-(y - cy), x - cx)。0° 指向右，90° 指向上，180° 指向左，270°（或 -90°）指向下。

颜色独立保存，不引用 LineSegment 内部的样式类型；将来若引入统一的 StrokeStyle 只需一次替换。

与 types.hpp 的 Point、Color 复用，不引入新的基础类型。

三、圆弧算法
3.1 公开接口 include/graphics/rasterize_arc.hpp
声明两个重载：

std::vector<Point> rasterizeArc(Point center, int radius, double startAngleRad, double endAngleRad);

std::vector<Point> rasterizeArc(const ArcSegment& arc);

接口约定

输入：圆心、半径、起止角，不依赖键盘、鼠标或任何窗口库。

输出：1 像素宽实线的有序像素坐标，不包含颜色和窗口操作。

起止角相等（浮点误差内）时返回整圆；否则按逆时针方向从起始角扫到终止角。

若终止角数值上小于起始角，实现自动加上 2π 直到大于起始角，调用方不必手动归一化。

半径小于 0 返回空向量；半径为 0 返回圆心本身。

与 rasterizeLine 不同，圆弧暂未引入公开的像素数量上限；可见性由画布边界过滤。

3.2 内部实现 src/rasterize_arc.cpp
内部计算约定

使用中点圆算法（Bresenham 圆变体）从 (x, y) = (radius, 0) 开始，误差项初值 1 - radius。

每轮向八个对称位置发射候选像素：(±x, ±y) 与 (±y, ±x) 相对圆心平移。

当 x >= y 时推进：若误差小于 0，则 y += 1 且误差加 2y + 1；否则 x -= 1 且误差加 2(y - x) + 1。

每个候选像素先按 atan2(-(y - cy), x - cx) 算出角度，与 [start, end] 归一化区间比较，落在区间内才保留。

结果先按 (x, y) 字典序去重（八对称在轴上、对称轴附近会重复），再沿圆弧方向排序。

辅助逻辑

角度归一化到 [0, 2π)，并对整圆（起止角差值小于容差）走单独分支。

排序分两种：非整圆按「相对起始角的角度增量」升序；整圆按绝对角度归一化升序。

四、圆弧鼠标工具
4.1 头文件 include/interaction/arc_tool.hpp
ArcTool 类声明如下：

内部状态枚举 State { Idle, HaveCenter, HaveStart }；

只读访问器 state()、center()、startPoint()；

状态推进函数 click(Point) 返回 std::optional<ArcSegment>；

复位函数 cancel()。

成员包括当前状态、已选圆心、已选圆弧起点，均使用 std::optional 保存。

4.2 实现 src/arc_tool.cpp
状态转移

当前状态	点击	结果
Idle	第一次点击	记录圆心，进入 HaveCenter，返回 nullopt。
HaveCenter	第二次点击	记录圆弧起点，进入 HaveStart，返回 nullopt。
HaveStart	第三次点击	以圆心与起点算出半径与起始角，以圆心与第三次点击位置算出终止角，返回 ArcSegment，自动复位。
细节

第二次点击与圆心重合（半径 < 0.5 像素）时放弃本次交互并复位，避免退化圆弧污染状态。

cancel() 清空圆心与起点，状态回到 Idle；右键、Esc 或模式切换都会调用它。

ArcTool 不依赖画布、窗口或算法，只负责把三次点击换算成几何参数；这与 LineTool 的设计一致。

五、窗口层修改
5.1 src/win32_window.hpp
WindowCallbacks 新增两个字段：

字段	类型	作用
buttonLabel	std::function<std::wstring()>	返回按钮上要显示的中文文案。
onButtonClick	std::function<void()>	点击按钮时执行的逻辑。
其他字段（onInput、onCanvasClick、onCancel、title）保持不变。

5.2 src/win32_window.cpp
新增常量（匿名命名空间）

kToolbarHeight = 44：顶部工具栏高度。

kButtonLeft = 8、kButtonTop = 7、kButtonRight = 368、kButtonBottom = 39：按钮矩形。

WM_LBUTTONDOWN 处理

先判断 y < kToolbarHeight：若在按钮矩形内触发 onButtonClick，否则忽略工具栏空白处的点击。

否则把 (x, y - kToolbarHeight) 作为画布坐标上报 onCanvasClick，保证画布内部的坐标约定（左上角为原点）不变。

WM_PAINT 处理

用浅灰画刷（RGB 240,240,240）填充顶部工具栏矩形。

用白色画刷填充按钮矩形，用 FrameRect 描黑色边框。

若存在 buttonLabel，临时创建 15 像素的「微软雅黑」字体选入 DC，以居中、单行方式绘制按钮文字，绘制完成后恢复旧字体并删除临时字体。

通过 SetDIBitsToDevice 把画布位图贴在 y = kToolbarHeight 处，位图高度仍为负值以保证第 0 行在顶部。

窗口创建

客户区高度由 canvas.height() 改为 canvas.height() + kToolbarHeight，通过 AdjustWindowRectEx 换算为窗口尺寸。

窗口样式（标题栏、系统菜单、最小化）保持不变。

行为不变的部分

WM_RBUTTONDOWN 与 Esc 键仍只触发 onCancel。

控制台输入线程、消息队列、WM_PAINT 中的 SetDIBitsToDevice、窗口关闭流程均未改动。

六、应用层修改
6.1 src/main.cpp
新增状态

enum class DrawMode { Line, Arc }：当前绘制模式。

interaction::ArcTool arcTool：圆弧三次点击工具。

std::vector<graphics::ArcSegment> arcs：已保存的圆弧几何数据。

键盘输入解析

直线模式解析四个整数：x1 y1 x2 y2。

圆弧模式解析五个数：cx cy radius startDeg endDeg。角度以度输入，应用层换算为弧度写入 ArcSegment。

m 切换模式；c 清空；q 退出。

提交路径

submitArc 与 submitLine 结构对称：调用算法、保存几何数据、写入画布、打印像素数量与可见像素数。圆弧的可见像素数由画布边界的过滤自然得出。

鼠标路径

onCanvasClick 先看当前模式：

直线模式调用 lineTool.click(point)，返回线段则提交，否则打印「已选择起点」。

圆弧模式调用 arcTool.click(point)，返回圆弧则提交，否则按 ArcTool 的当前状态打印「已选择圆心」或「已选择圆弧起点」。

取消路径

onCancel 同时调用 lineTool.cancel() 与 arcTool.cancel()，然后打印取消提示。

标题

直线模式下复用原有逻辑；圆弧模式下按 ArcTool 的状态依次提示「选择圆心 / 选择圆弧起点 / 选择圆弧终点」。

按钮文案

直线模式显示「模式：直线（点击切换到圆弧）」；

圆弧模式显示「模式：圆弧（点击切换到直线）」。

模式切换

switchMode 同时取消两个工具的未完成状态，避免把直线的起点带入圆弧流程，或反之。

退出统计

程序结束时打印线段与圆弧的总数，其他统计逻辑不变。

6.2 与原有功能的兼容
控制台坐标输入、鼠标两次点击、清空 c、退出 q、右键 / Esc 取消、窗口标题提示等行为全部保留。

原有 LineTool、rasterizeLine、Canvas 未做任何接口改动。

圆弧数据与直线数据在应用层各自独立保存，互不影响。

七、构建脚本修改
7.1 build.ps1
主构建命令

源文件列表在原有的 main.cpp、rasterize_line.cpp、canvas.cpp、win32_window.cpp 之外，新增：

src\rasterize_arc.cpp

src\arc_tool.cpp

其他编译与链接选项（-std=c++17、-Wall -Wextra -Wpedantic、-luser32 -lgdi32、UTF-8、-DUNICODE -D_UNICODE -D_WIN32_WINNT=0x0601）不变。

测试循环

测试名数组新增 rasterize_arc_test。

循环内先构造通用源文件列表（tests\<name>.cpp、rasterize_line.cpp、canvas.cpp），再判断当前测试名：若为 rasterize_arc_test 就追加 rasterize_arc.cpp。

编译与运行逻辑对其他测试保持原有行为。

八、验证
8.1 单元测试 tests/rasterize_arc_test.cpp
测试采用与 rasterize_line_test.cpp 相同的手写断言风格，失败计数累加，进程返回非零表示失败。

覆盖的用例

用例	检查内容
半径 0	返回单像素，位置等于圆心。
半径负值	返回空向量。
四分之一圆（0 → π/2）	所有像素位于圆心右上方（x >= cx、y <= cy），且到圆心的距离接近半径。
半圆（0 → π）	所有像素位于屏幕上半部（y <= cy）。
起始角 π、终止角 3π/2	所有像素位于屏幕左下部（x <= cx、y >= cy）。
整圆（起止角相等）	去重后的像素数量落在 [4r, 8r + 8] 区间。
整圆去重	返回值中没有重复像素。
ArcSegment 重载	与几何参数重载的像素集合一致。
像素遍历顺序	从起始角开始逆时针排列：第一个像素比最后一个更靠近起始方向。
判据的独立性

几何正确性用「像素到圆心的距离与半径之差小于 2」这一独立判据，不依赖实现产生的像素数。

数量断言只做宽松区间校验，未来算法细节调整不会触发误报。

角度常量在测试内单独定义（kPi），避免 M_PI 在 Windows + g++ 下的可用性问题。

8.2 验证命令
powershell
.\build.ps1 -Test
九、行为边界
圆弧与直线共用同一张画布和同一套画布坐标，输入顺序不改变已有图形的状态。

键盘提交成功后取消未完成的鼠标选点；无效输入不取消。圆弧目前没有像素数量上限，只有画布边界过滤。

角度按度输入时允许负值和大于 360 的值；解析后按弧度保存，算法内部会归一化。

圆弧模式下的三次点击与直线模式下的两次点击完全独立：切换模式会丢弃未完成的点击，不会把之前一次直线的起点当作圆心。

按钮绘制、坐标偏移、回调调用全部发生在窗口线程；画布的读写仍由应用层在窗口线程完成，没有引入新的并发路径。

工具栏只占据窗口客户区顶部 44 像素；画布仍按 800×600 像素显示在工具栏下方，窗口标题栏和边框不计入坐标。

十、使用方式小结
功能	直线模式	圆弧模式
键盘输入	x1 y1 x2 y2	cx cy radius startDeg endDeg
鼠标输入	两次左键（起点、终点）	三次左键（圆心、起点、终点）
取消	右键 / Esc	右键 / Esc
切换模式	点击画布顶部按钮，或控制台输入 m	同上
清空	控制台输入 c	同上
退出	控制台输入 q，或关闭窗口	同上
text

上面这份文档中，唯一的代码块是“目录结构”和“验证命令”，它们都不是 C++ 源代码，只是结构说明和命令示例。其余全部用 Markdown 的标题、列表、表格来组织，符合“不贴源代码、只用 Markdown 说明改动”的要求。

