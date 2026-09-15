# 小组协作与首次运行

## 先看哪些材料

1. [README](README.md)：当前功能、运行方式、代码分层和已知限制。
2. [第2、3题接口协作说明](docs/lab1-extension-interfaces.md)：圆弧和样式模块的建议接口，尚待小组确认。
3. `Reference/计算机图形学实验.pdf`：实验原始要求。
4. `Reference/《计算机图形学》课程项目考核说明.pdf`：最终二维动画项目与报告要求。

当前第1题基础版已经完成键盘/鼠标输入、任意方向直线光栅化和图形显示。第2题负责中点圆弧，第3题负责线型、线宽。新增功能在本程序上集成。

## 首次准备

- GitHub账号：接受仓库拥有者发送的协作者邀请，私有仓库链接本身不能代替邀请。
- Windows环境：当前图形窗口使用 Win32；建议使用 Windows 10/11。算法和画布代码独立于窗口。
- Git：用于获取和同步源码。
- MinGW-w64 的 `g++`：需要支持 C++17，当前验证版本为8.1.0；确保其 `bin` 目录在 PATH 中。
- PowerShell：用于执行 `build.ps1`。

只安装 Visual Studio 的 MSVC 编译器，不会自动提供 `g++`；当前构建脚本不能直接用 `cl` 替换。如果同学只有 MSVC，先在组内说明，再共同增加适配脚本，不必改动图形算法。

Python 仅用于可选的窗口集成检查，不是程序编译运行的依赖。

## 第一次获取与验证

在仓库页面点击 Code，复制 HTTPS 地址。在 PowerShell 中运行下面命令，把地址替换为刚复制的真实地址：

```powershell
git clone 仓库的HTTPS地址
```

进入克隆得到的目录，在该目录打开 PowerShell，确认工具可用：

```powershell
git --version
g++ --version
```

然后执行：

```powershell
.\build.ps1 -Test
.\build\graphics_lab.exe
```

第一次先确认：

- 三组测试通过：直线算法、画布、鼠标选点状态。
- 控制台输入 `100 100 700 400`，窗口中出现线段。
- 鼠标左键点击两次可以画线，右键或 Esc 可以取消未完成选点。
- `c` 清空；`q` 或关闭画布窗口退出。

若 PowerShell 阻止执行本项目脚本，先查看并确认脚本内容，再仅对这次调用使用：

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File .\build.ps1 -Test
```

不要修改整台电脑的执行策略。若设备由学校管理且组织策略禁止执行，按组织规则处理。

编译前退出正在运行的 `graphics_lab.exe`；Windows 不允许覆盖被运行中进程占用的可执行文件。

## 日常开发：每项功能一个分支

先确认工作区状态；尚未提交的工作应先提交或妥善保存，不要直接丢弃。

```powershell
git status
git switch main
git pull --ff-only
```

负责圆弧的同学创建自己的功能分支：

```powershell
git switch -c feature/arc
```

负责样式的同学使用 `feature/stroke`。分支已存在时，使用 `git switch 分支名`，不要重复创建。

完成一个可验证的小改动后：

```powershell
.\build.ps1 -Test
git diff
git status
```

确认改动后，将本次任务涉及的文件加入暂存区。可以在编辑器的 Git 面板逐项暂存，也可以执行 `git add 文件路径`；不要把无关改动混入提交。然后提交并推送，例如圆弧分支：

```powershell
git commit -m "实现中点圆的基本像素生成"
git push -u origin feature/arc
```

GitHub 页面会提供创建 Pull Request 的入口，目标分支选择 `main`。说明实现了什么、接口是否变化，以及实际执行了哪些验证。小组查看改动并运行验证后再合并；默认不直接向 `main` 推送日常功能修改。

这里是协作约定，不代表已经配置了平台强制保护规则。

## 减少合并冲突

- 圆弧实现优先新增自己的头文件和源文件；样式实现同理。
- 改动 `types.hpp`、`main.cpp`、`build.ps1` 等共享文件前先在组内说明。
- 初始接口文档是提案，先讨论角度语义、像素顺序和样式输入，再写死接口。
- 功能分支开发期间需要同步最新 `main` 时，先提交或保存本地改动，再执行 `git fetch origin` 和 `git merge origin/main`。遇到冲突一起查看，不要强行用一方文件覆盖所有内容。
- 保持原有第1题功能可用；新增模块也应有对应的正确性验证。

## 提交哪些文件

提交源码、头文件、测试、构建脚本和说明文档。两份原始课程要求放在私有仓库的 `Reference/` 下供小组查阅。

`build/`、`tmp/`、编译产物和个人编辑器状态由 `.gitignore` 排除。运行程序后产生的窗口测试日志不提交。

不在本次初始化中添加开源许可证；仓库按小组私有协作使用。

## 阶段交付

日常开发以仓库为准。每次验收前确认稳定提交，再从该版本准备源码与运行包，并记录对应提交号。最终项目继续在此基础上扩展为二维动画，保留实验验证记录供报告引用。
