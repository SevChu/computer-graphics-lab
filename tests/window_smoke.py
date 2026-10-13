"""Optional visual/mouse smoke check of the combined application.

python tests/window_smoke.py --mouse --exe build/graphics_lab.exe
Inspect the preset figure. With --mouse, add one line, one center-angle arc,
and one three-point arc; cancel twice (Esc and right click). Close the window.
No desktop automation or screenshots are performed by this harness.
"""
from pathlib import Path
import argparse
import subprocess
import sys

sys.stdout.reconfigure(encoding="utf-8")
root = Path(__file__).resolve().parents[1]
parser = argparse.ArgumentParser()
parser.add_argument("--mouse", action="store_true")
parser.add_argument("--exe", type=Path, default=root / "build" / ("graphics_lab.exe" if sys.platform == "win32" else "graphics_lab"))
args = parser.parse_args()
log_path = root / "build/window_smoke.log"
commands = [
    "w 2", "rgb 220 30 30", "80 60 720 60",
    "w 5", "80 100 300 250", "ls dash", "rgb 30 80 210", "400 100 700 250",
    "m", "400 320 110 0 0", "ls solid", "rgb 30 150 60",
    "a2 100 460 300 460 130 1", "a3 500 460 700 460 600 540", "m", "m", "m",
]
with log_path.open("w", encoding="utf-8") as log:
    process = subprocess.Popen(
        [str(args.exe.resolve())], stdin=subprocess.PIPE, stdout=log, stderr=log,
        text=True, encoding="utf-8", creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0),
    )
    try:
        process.stdin.write("\n".join(commands) + "\n")
        process.stdin.flush()
        print(f"窗口检查已启动，进程 {process.pid}。", flush=True)
        print("检查红色宽线、蓝色虚线与整圆、绿色两点/三点弧，最小化恢复后画面应保留。", flush=True)
        if args.mouse:
            print("用左侧面板直接切换，再用鼠标画一条直线、一条圆心角圆弧、一条三点弧；用Esc和右键各取消一次选点。", flush=True)
        print("完成后关闭画布；保持输入管道打开，用于验证取消阻塞读取。", flush=True)
        process.wait(timeout=900)
        assert process.returncode == 0, process.returncode
    finally:
        if process.poll() is None:
            process.kill()
            process.wait()
        process.stdin.close()
text = log_path.read_text(encoding="utf-8")
expected = "退出时共有 4 条线段、5 条圆弧" if args.mouse else "退出时共有 3 条线段、3 条圆弧"
assert expected in text, text
if args.mouse:
    assert text.count("已取消当前选点") == 2, text
for failure in ["程序运行失败", "输入无效", "无解"]:
    assert failure not in text, text
print("窗口绘制、选点计数与关闭检查通过。", flush=True)
