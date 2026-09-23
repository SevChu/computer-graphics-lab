"""Run documented stdin commands through the real Windows application.

Requires only Python's standard library. No desktop automation is performed.
Usage: python tests/command_smoke.py [build/graphics_lab.exe]
"""
from pathlib import Path
import subprocess
import sys

root = Path(__file__).resolve().parents[1]
exe = Path(sys.argv[1]).resolve() if len(sys.argv) > 1 else root / "build/graphics_lab.exe"


def run(data):
    result = subprocess.run(
        [str(exe)], input=data, capture_output=True, text=True, encoding="utf-8",
        creationflags=subprocess.CREATE_NO_WINDOW, timeout=20, check=True,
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
    "2147483647 0 10 0 0", "400 300 10 0 1e309", "m", "m", "m", "m",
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
assert "扫描线种子填充已改写 480000 个像素" in seed_fill, seed_fill
assert "flood 需要 x y 两个整数" in seed_fill and "flood 只接受 x y 两个整数" in seed_fill, seed_fill
assert "退出时共有 0 条线段、0 条圆弧、0 个多边形" in seed_fill, seed_fill
print("Seed fill command integration passed: recolor, no-op, bounds, invalid input and clear.")
