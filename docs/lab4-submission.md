# 实验四 GitHub 提交材料

准备日期：2026-10-20。

- 提交分支：`intergration/lab4`（已上传 GitHub）。
- 建议 PR 目标分支：`intergration/lab3`。
- 实验三远端基线：`c927e91ce6428602ea7afd3bac07a633678f3044`。
- 实验四及融合代码提交：`9d9a9a1`、`9bd8c7d`。上传前本地编号分别为 `42d18ca`、`804fb97`。
- 建议标题：**实现实验四曲线绘制与控制点编辑，融合实验三并补齐轮廓拼接**。

## PR 正文

### 改动内容

实现 Bézier 曲线与 B 样条挑战题，支持鼠标逐点绘制、草稿预览、控制点拖动及取消、侧栏参数编辑、菜单操作和完整控制台命令。Bézier 使用 de Casteljau 求值，B 样条使用 de Boor 求值及均匀夹持节点，支持修改次数。

融合实验三平移、放缩、旋转和已有 macOS 适配，修复变换后的曲线控制点编辑、重心计算、事件优先级与填充重建。补齐实验三轮廓点拼接：菜单进入后依次选择源图形与目标图形上的点，只平移源图形使两点重合，支持单步撤销及控制台 `join` 命令。

### 接口与协作

扩展曲线几何、场景变换、编辑历史、控制点交互、两平台菜单和构建入口。含 B 样条的文档使用 CGLDOC 3，其余使用版本 2，继续支持读取版本 1/2/3。保留实验一、二操作入口。

示例文档：`examples/lab3-lab4.cgl`。操作与验收步骤见 `docs/lab3-lab4-integration.md`。

### 验证

- macOS `./build.sh --test`：16 组 C++ 测试通过。
- `python3 tests/command_smoke.py`：实验一至四完整命令回归通过。
- Xcode Debug：16 项 XCTest，0 failures。
- macOS 原生窗口已验证两类曲线鼠标绘制、控制点拖动、撤销、B 样条次数调整、旋转对话框及菜单发起的鼠标轮廓拼接。
- Windows 菜单及事件代码已融合，但未在 Windows 编译或实机验收。
- 圆弧的非等比放缩及单轴镜像会拒绝整批操作；当前不生成椭圆弧。拼接仅保证点重合，不调整切线或合并对象。B 样条不包含自定义节点或 NURBS。

## 提交前后的操作

该分支已通过已授权的 GitHub 连接上传，尚未创建 PR。因命令行 Git 缺少登录凭据，上传时重建了三次提交；每次提交的文件树均与原提交 SHA 完全一致，合并父链保留。原本地历史保存在 `refs/backup/lab4-before-github-upload`。后续配置好命令行凭据后可使用：

```sh
git push -u origin intergration/lab4
```

随后以 `intergration/lab3` 为 base、`intergration/lab4` 为 head 创建 PR，并使用上面的标题和正文。命令行 Git 需有有效 GitHub 登录凭据。

`Reference/项目简要说明.md` 是原有未跟踪文件，不纳入此次提交。`build/` 为忽略目录；测试可执行文件、临时测试应用及 Xcode 构建缓存可重新生成，源代码和测试源码应保留。清理后保留 `build/graphics_lab` 供继续验收，重新执行测试会再次生成相应构建产物。
