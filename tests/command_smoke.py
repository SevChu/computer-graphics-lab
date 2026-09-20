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
    "2147483647 0 10 0 0", "400 300 10 0 1e309", "m", "m",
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
