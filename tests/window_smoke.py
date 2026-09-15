"""Optional Windows integration check. Opens the real app for visual inspection.

Run with Python, then inspect/minimize/restore/close the canvas manually.
This harness supplies only the app's documented standard-input commands.
It does not control the desktop or capture screenshots.
"""
from pathlib import Path
import subprocess
import sys

sys.stdout.reconfigure(encoding="utf-8")
root = Path(__file__).resolve().parents[1]
exe = root / "build" / "graphics_lab.exe"
log_path = root / "build" / "window_smoke.log"
mouse_mode = "--mouse" in sys.argv

with log_path.open("w", encoding="utf-8") as log:
    process = subprocess.Popen(
        [str(exe)], stdin=subprocess.PIPE, stdout=log, stderr=log,
        text=True, encoding="utf-8", creationflags=subprocess.CREATE_NO_WINDOW,
    )
    try:
        # Deliberately asymmetric figure: reveals accidental vertical inversion.
        lines = [
            "100 100 700 100", "700 100 700 500", "700 500 100 500", "100 500 100 100",
            "100 100 700 500", "700 100 100 500", "400 100 500 500", "400 100 300 500",
            "-50 550 850 550", "50 50 50 50", "0 0 100000 0", "1 2 bad 4",
        ]
        if not mouse_mode:
            process.stdin.write("\n".join(lines) + "\n")
            process.stdin.flush()
        print(f"窗口检查已启动，进程 {process.pid}。", flush=True)
        print("请检查画面和最小化恢复，然后关闭画布；输入管道保持打开，用于验证取消阻塞读取。", flush=True)
        if mouse_mode:
            print("鼠标检查：绘制三条线（其中一条为同点），并分别用Esc和右键取消一次选点。", flush=True)
        process.wait(timeout=180)
        assert process.returncode == 0, process.returncode
    finally:
        if process.poll() is None:
            process.kill()
            process.wait()
        process.stdin.close()

text = log_path.read_text(encoding="utf-8")
if mouse_mode:
    assert "退出时共有 3 条线段" in text, text
    assert "共生成 1 个像素" in text, text
    assert text.count("已取消选点") == 2, text
else:
    assert "退出时共有 10 条线段" in text, text
    assert "其中 800 个像素位于画布内，101 个位于画布外" in text, text
    assert "线段过长" in text and "输入无效" in text, text
assert "程序运行失败" not in text, text
print("窗口关闭与输入结果检查通过。", flush=True)

# Clear, continued input, q and EOF should all terminate cleanly.
for data, expected in [
    ("20 20 80 40\nc\n40 40 40 40\nq\n", "退出时共有 1 条线段"),
    ("20 20 80 40", "退出时共有 1 条线段"),
]:
    result = subprocess.run(
        [str(exe)], input=data, capture_output=True, text=True, encoding="utf-8",
        creationflags=subprocess.CREATE_NO_WINDOW, timeout=10, check=True,
    )
    assert expected in result.stdout, result.stdout
    if "\nc\n" in data:
        assert "已清空画布和线段数据" in result.stdout
print("集成检查通过：清空后继续输入、q退出、无换行的输入结束。", flush=True)
