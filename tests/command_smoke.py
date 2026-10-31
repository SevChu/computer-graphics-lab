"""Run documented stdin commands through the real application.

Requires only Python's standard library. No desktop automation is performed.
Usage: python tests/command_smoke.py [build/graphics_lab.exe]
"""
from pathlib import Path
import subprocess
import sys

root = Path(__file__).resolve().parents[1]
exe = Path(sys.argv[1]).resolve() if len(sys.argv) > 1 else root / "build" / ("graphics_lab.exe" if sys.platform == "win32" else "graphics_lab")


def run(data):
    result = subprocess.run(
        [str(exe)], input=data, capture_output=True, text=True, encoding="utf-8",
        creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0), timeout=20, check=True,
    )
    assert "程序运行失败" not in result.stdout + result.stderr, result
    return result.stdout


valid = run("\n".join([
    "w 2", "rgb 200 30 40", "ls dash", "100 100 300 100",
    "ls solid", "50 50 50 50", "m", "400 300 80 -90 270",
    "a2 100 400 200 400 70 1", "a2 100 400 200 400 70 -1",
    "a3 500 300 600 300 550 250", "m", "a3 500 300 600 300 550 350", "q", "",
]))
for expected in ["线宽已设置为 2", "颜色已设置为 (200, 30, 40)",
                 "线型已设置为虚线", "线型已设置为实线", "线宽 2，覆盖 4 个像素",
                 "退出时共有 2 条线段、5 条圆弧"]:
    assert expected in valid, valid
assert "输入无效" not in valid and "无解" not in valid, valid

invalid = run("\n".join([
    "w 0", "w 102", "w 2 extra", "rgb 256 0 0", "ls dots", "a2 1 2",
    "a2 0 0 30 0 10 1", "a2 10 10 10 10 10 1", "a2 0 0 10 0 10 0",
    "a3 0 0 10 0 20 0", "0 0 100000 0", "m", "400 300 60001 0 0",
    "2147483647 0 10 0 0", "400 300 10 0 1e309", "m", "m", "m", "m", "m", "m",
    "w 5", "2147483647 0 2147483647 0", "10 10 10 10", "q", "",
]))
for expected in ["输入无效", "两点圆弧无解", "三点圆弧无解", "线段过长",
                 "圆弧半径过大", "圆弧参数无效", "扩宽后超出整数坐标范围",
                 "退出时共有 1 条线段、0 条圆弧"]:
    assert expected in invalid, invalid

cleared = run("10 10 20 20\na2 0 0 20 0 10 1\nc\na3 10 0 -10 0 0 10\nq\n")
assert "已清空画布和图形数据" in cleared, cleared
assert "退出时共有 0 条线段、1 条圆弧" in cleared, cleared
assert "退出时共有 1 条线段、0 条圆弧" in run("20 20 80 40")
print("Command integration passed: styles, three arc forms, rejection, clear, q and EOF.")


polygons = run("\n".join([
    "poly 20 20 120 20 120 100 20 100",
    "poly 200 20 300 20 300 100 250 60 200 100 200 20",
    "poly 20 20 120 100 20 100 120 20",  # self crossing
    "poly 0 0 10 0 20 0",               # collinear
    "poly 0 0 10 0 10",                 # incomplete pair
    "poly 0 0 10 0 10 10 0 10 extra",   # trailing junk
    "poly 0 0 10 0 10 10 1e309 10",     # invalid coordinate
    "poly 0 0 100000 0 100000 1 0 1",   # edge resource limit
    "poly", "done", "undo", "q", "",
]))
for expected in ["已保存第 1 个多边形，4 个顶点", "已保存第 2 个多边形，5 个顶点",
                 "多边形无效", "多边形超过限制", "输入无效", "无法闭合",
                 "退出时共有 0 条线段、0 条圆弧、2 个多边形"]:
    assert expected in polygons, polygons
assert "已保存第 3 个多边形" not in polygons, polygons
assert "0 个多边形" in run("poly 10 10 20 10 20 20\nc\nq\n")
assert "1 个多边形" in run("poly 10 10 20 10 20 20")
print("Polygon command integration passed: convex/concave outlines, rejection, clear and EOF.")


filled = run("\n".join([
    "fillrgb 240 180 60", "rgb 20 40 60", "fill on",
    "poly 10 10 30 10 30 20 10 20",
    "fill off", "poly 40 10 60 10 60 20 40 20",
    "fill invalid", "fillrgb 256 0 0", "fillrgb 1 2", "fillrgb 1 2 3 extra",
    "fill on", "poly 10 10 30 10 30 20 10 20", "q", "",
]))
for expected in ["填充颜色已设置为 (240, 180, 60)", "已开启多边形填充",
                 "已关闭多边形填充", "扫描线填充 200 个像素，10 个水平区间",
                 "仅绘制轮廓", "输入无效", "0 条圆弧、3 个多边形"]:
    assert expected in filled, filled
assert filled.count("扫描线填充 200 个像素，10 个水平区间") == 2, filled
print("Scanline fill command integration passed: color, fill toggles, rectangle area and bad input recovery.")

seed_fill = run("\n".join([
    "fill off", "poly 10 10 30 10 30 30 10 30", "fillrgb 240 180 60",
    "flood 15 15", "flood 15 15", "flood -1 15", "flood 800 600",
    "flood 15", "flood 15 15 extra", "fillrgb 10 100 200", "flood 15 15",
    "c", "flood 0 0", "q", "",
]))
assert seed_fill.count("扫描线种子填充已改写 361 个像素") == 2, seed_fill
assert seed_fill.count("扫描线种子填充已改写 0 个像素") == 3, seed_fill
assert "区域未闭合" in seed_fill and "480000 个像素" not in seed_fill, seed_fill
assert "flood 需要 x y 两个整数" in seed_fill and "flood 只接受 x y 两个整数" in seed_fill, seed_fill
assert "退出时共有 0 条线段、0 条圆弧、0 个多边形" in seed_fill, seed_fill
print("Seed fill command integration passed: recolor, no-op, bounds, invalid input and clear.")

for command in [
    "clip 100 300 700 300 400 100 400 500",
    "clip 400 0 400 600 100 300 700 300",
    "clip 100 300 700 300 400 300 400 300",
]:
    out = run(command + "\nq\n")
    assert "已保存退化裁剪窗口" in out and "线宽 1，覆盖 1 个像素" in out, out
    assert "退出时共有 1 条线段、0 条圆弧、0 个多边形" in out, out
    assert "另有 1 个退化裁剪窗口" in out, out

failed_clip = run("w 101\nclip 0 50 45000 50 0 0 45000 100\nq\n")
assert "裁剪绘制超过限制" in failed_clip, failed_clip
assert "退出时共有 0 条线段、0 条圆弧、0 个多边形" in failed_clip, failed_clip
assert "已保存" not in failed_clip, failed_clip

clipped = run("\n".join([
    "clip 50 50 750 550 200 150 600 450",
    "clip -1e200 -1e200 1e200 1e200 0 0 100 100",
    "clipc 0 50 100 50 20 20 80 20 80 80 20 80", "q", "",
]))
assert "退出时共有 3 条线段、0 条圆弧、3 个多边形" in clipped, clipped
assert "线宽 1，覆盖 101 个像素" in clipped, clipped
assert "线宽 1，覆盖 61 个像素" in clipped, clipped

invalid_window = run("clipc 0 0 0 0 0 3 2 -3 -3 1 3 1 -2 -3\nq\n")
assert "裁剪输入无效" in invalid_window, invalid_window
assert "退出时共有 0 条线段、0 条圆弧、0 个多边形" in invalid_window, invalid_window
cleared_clip = run("clip 100 300 700 300 400 100 400 500\nc\nq\n")
assert "另有" not in cleared_clip, cleared_clip
# INT_MIN must remain a valid integer pixel coordinate after conversion.
min_coordinate = run("clip -2147483648 0 -2147483648 1 -2147483648 0 -2147483648 1\nq\n")
assert "退出时共有 1 条线段、0 条圆弧、0 个多边形" in min_coordinate, min_coordinate
print("Clipping command integration passed: degenerate windows, overflow, convexity, atomic rejection and clear.")

# Challenge: non-rectangular windows must work through the real command path.
triangle = "400 100 700 500 100 500"
triangle_reverse = "100 500 700 500 400 100"
hexagon = "200 100 600 100 700 300 600 500 200 500 100 300"
for command, pixels in [
    (f"clipc 100 300 700 300 {triangle}", 301),
    (f"clipc 100 300 700 300 {triangle_reverse}", 301),
    (f"clipc 0 200 800 200 {hexagon}", 501),
    (f"clipc 300 300 500 300 {hexagon}", 201),
    (f"clipc 0 100 800 100 {triangle}", 1),
    (f"clipc 0 500 800 500 {triangle}", 601),
]:
    out = run(command + "\nq\n")
    assert f"线宽 1，覆盖 {pixels} 个像素" in out, out
    assert "退出时共有 1 条线段、0 条圆弧、1 个多边形" in out, out
outside_convex = run(f"clipc 0 0 50 0 {hexagon}\nq\n")
assert "线段完全位于裁剪窗口之外" in outside_convex, outside_convex
assert "退出时共有 0 条线段、0 条圆弧、1 个多边形" in outside_convex, outside_convex
print("Challenge integration passed: triangle, hexagon, reversed winding, vertex/edge contact and outside.")

# Both window adapters must preserve the same bounded stdin line protocol.
assert "退出时共有 0 条线段、0 条圆弧、0 个多边形" in run("")
assert "退出时共有 1 条线段、0 条圆弧" in run("x" * 5000 + "\r\n20 20 80 40\r\nq\r\n")
assert "退出时共有 0 条线段、0 条圆弧" in run("q\n20 20 80 40\n")
print("Input lifecycle passed: empty EOF, oversized-line recovery, CRLF and immediate quit.")

scene = run("100 100 200 100\n100 200 200 200\nobjects\nselect 1 2\nobjects\nredraw\nselect 9999\nobjects\nunselect\nrestore\nc\nline\n100 100 200 100\nobjects\nq\n")
assert "#1 直线 [已选]" in scene and "#2 直线 [已选]" in scene, scene
assert "选择无效" in scene and "已从场景对象重建画布" in scene, scene
assert "#3 直线" in scene and "退出时共有 1 条线段、0 条圆弧" in scene, scene
print("Scene command integration passed: stable IDs, multi-selection, redraw, restore and clear.")

curves = run("\n".join([
    "bezier", "point 100 300", "point 200 100", "point 400 300", "done",
    "curveinfo 1", "setcp 1 1 240 150", "curveinfo 1", "undoedit", "curveinfo 1", "redo",
    "translate 20 30", "setcp 1 1 300 200", "curveinfo 1",
    "bspline 3 100 400 200 100 300 100 400 400 500 300", "setdegree 2 2", "delcp 2 1", "curveinfo 2",
    "setdegree 2 99", "setcp 1 99 10 20", "bezier 1 2 3", "bspline 3 1 2 3 4", "objects",
    "bezier", "point 10 10", "point 20 20", "undo", "cancel", "objects", "controls off", "controls on", "q", "",
]))
assert "P1 240 150" in curves and "P1 200 100" in curves and "P1 300 200" in curves, curves
assert "#1 Bezier曲线" in curves and "#2 B样条曲线" in curves and "degree 2 knots" in curves, curves
assert "控制点 4" in curves and curves.count("曲线操作失败：") == 4, curves
assert "#3 " not in curves, curves
print("Lab 4 command integration passed: both curves, draft lifecycle, exact controls, degree, deletion, transformed edits, history and atomic rejection.")

combined = run("\n".join([
    "bezier 100 200 150 100 300 200", "scale 2 1 100 200",
    "rotate 90 100 200", "setcp 1 1 120 260", "curveinfo 1",
    "bspline 2 400 400 450 300 500 400", "scale 1 .5 400 400",
    "rotate -90 400 400", "setcp 2 1 450 450", "curveinfo 2",
    "join 1 100 200 2 400 400", "curveinfo 1",
    "undoedit", "curveinfo 1", "redo", "curveinfo 1",
    "join 1 400 400 1 420 460", "join 1 799 599 2 400 400",
    "scale 0 2", "rotate nope", "objects", "q", "",
]))
assert "P1 120 260" in combined and "P1 450 450" in combined, combined
assert "P0 100 200" in combined and combined.count("P0 400 400") >= 3, combined
assert "拼接完成" in combined and combined.count("拼接失败：") == 2, combined
assert "放缩失败：" in combined and "旋转失败：" in combined, combined
assert "#1 Bezier曲线" in combined and "#2 B样条曲线" in combined, combined
print("Lab 3+4 command integration passed: affine curve edits, contour joining, one-step undo/redo and invalid inputs.")

lab5 = run("\n".join([
    "model examples/models/cube.obj", "render", "modelinfo",
    "shading lambert", "material 200 210 240 64", "light 0 1 0",
    "camera 20 30 3.5", "render", "saveppm build/command_lab5.ppm",
    "2d", "q", "",
]))
for expected in ["已加载模型", "三角形", "光照模型已设置为 Lambert",
                 "材质颜色已设置为 (200, 210, 240)", "光源方向已设置",
                 "相机已更新", "已保存 PPM", "已返回二维视图"]:
    assert expected in lab5, lab5
assert "三维操作失败" not in lab5, lab5
bad_lab5 = run("\n".join([
    "model examples/models/missing.obj", "shading flat", "light 0 0 0",
    "camera 0 0 0", "saveppm build/never.ppm", "q", "",
]))
assert "模型导入失败" in bad_lab5, bad_lab5
assert "着色模型只能是" in bad_lab5 and "光源方向不能为零" in bad_lab5, bad_lab5
print("Lab 5 command integration passed: model import, shading, light, camera, PPM export and invalid input.")

auto_normals = run("\n".join([
    "model examples/models/pyramid.obj", "render", "modelinfo", "q", "",
]))
assert "法线自动计算" in auto_normals, auto_normals
assert "已渲染 6 个三角形" in auto_normals, auto_normals
print("Lab 5 generated normals passed: OBJ without vn renders with computed normals.")
