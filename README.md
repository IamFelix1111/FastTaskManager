# Fast Task Manager（快速任务管理器）

[![License: LGPL v3](https://img.shields.io/badge/License-LGPL%20v3-blue.svg)](LICENSE)

一个用 C++17 和纯 Win32 API 写的 Windows 任务管理器。用法和系统自带的基本一样，但更快、更省：

- **启动快**：单个约 0.6 MB 的 exe，静态链接，没有任何运行库依赖。实测窗口约 0.2–0.3 秒出现，约 0.3–0.4 秒显示第一批数据（真机，约 400 个进程；进程少的虚拟机里更快）；自身内存占用约 8 MB。
- **刷新轻**：一次系统调用（`NtQuerySystemInformation`）取回所有进程的 CPU 时间、内存、I/O、线程和句柄数，采集在工作线程完成。实测一次快照 1–4 毫秒（取决于进程数），更新列表（不含绘制）1–3 毫秒，界面线程每次刷新只重画屏幕上看得到的那几行。
- **原生界面**：系统自带的 ListView、主题样式和字体，跟着系统语言显示简体中文或英文，支持高 DPI。

没有框架、没有第三方库、没有安装程序。

## 截图

| 进程 | 详细信息 |
| --- | --- |
| ![进程页](docs/processes.png) | ![详细信息页](docs/details.png) |

| 性能 | 服务 |
| --- | --- |
| ![性能页](docs/performance.png) | ![服务页](docs/services.png) |

展开一个进程组，以及右键菜单：

| | |
| --- | --- |
| ![展开的进程组](docs/expanded.png) | ![右键菜单](docs/context-menu.png) |

## 功能

| 标签页 | 内容 |
| --- | --- |
| 进程 | 和原版一样分成「应用 / 后台进程 / Windows 进程」三组；同一个程序的所有实例合并成一行，点箭头展开看每个进程；列：名称、状态（正在运行 / 已暂停）、CPU、内存、磁盘 |
| 性能 | CPU、内存、每块磁盘、每个已连接网络适配器的实时曲线和统计数字，点左边的缩略图切换右边的大图；点击右侧的统计数值（如 IPv4 / IPv6 地址）可复制 |
| 详细信息 | 每个进程实例一行：名称、PID、状态、用户名、CPU、内存（活动的专用工作集）、磁盘、描述，点列头排序 |
| 服务 | 名称、PID、描述、状态；启动 / 停止 / 重新启动 |

操作和原版一致：

- 右键菜单：切换至、结束任务、结束进程树、转到详细信息、转到服务、打开文件所在的位置、属性、联机搜索；详细信息页还可以设置优先级。
- 结束应用时先发关闭消息，1.5 秒内没退再强制结束；结束系统关键进程会先确认。
- 快捷键：<kbd>Delete</kbd> 或 <kbd>Alt</kbd>+<kbd>E</kbd> 结束任务，<kbd>Alt</kbd>+<kbd>N</kbd> 运行新任务，<kbd>Ctrl</kbd>+<kbd>Tab</kbd> / <kbd>Ctrl</kbd>+<kbd>Shift</kbd>+<kbd>Tab</kbd> 切换标签页，<kbd>Ctrl</kbd>+<kbd>1</kbd>…<kbd>4</kbd> 跳到某个标签页，<kbd>F5</kbd> 立即刷新。
- 菜单：运行新任务、以管理员身份重新启动、置顶、使用时最小化、更新速度（高 / 正常 / 低 / 已暂停）。
- 窗口位置、上次所在的标签页、排序方式和各选项都会记住。

## 构建

需要 Visual Studio 2022 或更高版本，带「使用 C++ 的桌面开发」工作负载。在仓库根目录运行：

```
build.cmd
```

脚本通过 `vswhere` 找到 Visual Studio，把 `src\` 编译成 `build\FastTaskManager.exe`（x64，`/MT` 静态链接）。`build.cmd clean` 清理输出。

## 运行

直接双击 `build\FastTaskManager.exe`。默认以当前用户权限运行，不需要管理员。碰到需要管理员权限的操作（比如结束别的用户的进程）会提示「以管理员身份重新启动」。

命令行选项（主要给自动测试用）：

```
FastTaskManager.exe [--tab N] [--exit-after MS] [--selftest DIR] [--trace FILE]
```

| 选项 | 作用 |
| --- | --- |
| `--tab N` | 启动后直接显示第 N 个标签页（0 进程，1 性能，2 详细信息，3 服务） |
| `--exit-after MS` | MS 毫秒后自动关闭 |
| `--selftest DIR` | 自动检查（约 13 秒）：进程分组规则、四个标签页和弹出菜单的截图（存到 DIR）、点列头排序、展开进程组、右键菜单的内容、转到详细信息 / 服务、设置优先级、结束一个记事本、菜单命令、方向键、运行对话框和关于对话框，最后把结果写进 `DIR\report.txt`，有失败时退出码为 1 |
| `--trace FILE` | 把启动过程、首份快照到达时间、设置、退出时的资源占用和崩溃信息逐行写进 FILE |

## 和原版的差别

- 没有「启动」「用户」「应用历史」三个标签页。
- 进程页没有「网络」列：按进程统计网络流量需要内核 ETW 跟踪，要管理员权限且开销不小，和「快」的目标冲突，所以没做。「磁盘」列是进程的 I/O 读写速率，其中包含文件、设备和网络 I/O，比原版的「磁盘」略宽。
- 性能页的统计数字比原版少几项：没有 CPU 型号名称和「打开资源监视器」链接。
- 不是 Windows 自带的签名程序，所以不能像原版那样静默提权；默认以普通权限启动。普通权限下读不到系统进程的用户名（详细信息页里这些格子是空的），也结束不了系统进程；用菜单里的「以管理员身份重新启动」才有完整功能。

## 代码结构

```
src/
  main.cpp         程序入口、主窗口、标签条、页脚、工作线程、设置
  snapshot.cpp     数据采集：一次系统调用取回全部进程，外加内存/磁盘/网络计数器
  procmodel.cpp    进程分组规则（纯函数，可单独测试）
  meta.cpp         后台加载图标、文件描述和进程用户名
  processes.cpp    进程页（分组行、展开、自绘的第一列）
  details.cpp      详细信息页
  services.cpp     服务页和服务枚举
  performance.cpp  性能页（.h 里是图表数据结构）
  actions.cpp      结束进程、切换、运行新任务等操作
  selftest.cpp     --selftest 的实现
  strings.h        界面字符串表（英文 / 简体中文）
  app.h            各文件共用的状态
tools/
  make_icon.py     生成 src/app.ico（只用 Python 标准库，改图标时才需要）
  sandbox/         在 Windows Sandbox 里跑自动检查的脚本
docs/              README 用的截图
LICENSE            GNU LGPL 第 3 版全文
```

数据来源都走文档化或长期稳定的系统接口：

- 进程列表：`NtQuerySystemInformation(SystemProcessInformation)`，用「PID + 创建时间」识别进程实例，PID 被复用不会张冠李戴。
- CPU 占用：两次快照之间进程 CPU 时间的增量 ÷ 系统总 CPU 时间的增量，和原版一样按全部逻辑处理器归一化。
- 内存：私有工作集（`WorkingSetPrivateSize`），就是原版「内存」列的口径。
- 挂起状态：进程的所有线程都在等待且原因是「挂起」。
- 磁盘：`IOCTL_DISK_PERFORMANCE`，普通权限也能读。
- 网络：`GetIfEntry2`，占用率 = 当前速率 ÷ 链路速度。

## 自动测试

程序自带一套自动检查：`build\FastTaskManager.exe --selftest <目录>`。它约 13 秒跑完，会验证进程分组规则、点列头排序、展开进程组、选中项在列表刷新后是否保持、右键菜单的内容、转到详细信息 / 服务、设置优先级、结束一个它自己启动的记事本、菜单命令和方向键，把四个标签页和弹出菜单的截图存进指定目录，并测量一次快照和一次刷新的耗时；结果写在 `<目录>\report.txt`，有失败时退出码为 1。检查过程中窗口会出现在桌面上，所以它也会启动并关闭一个记事本窗口。

`tools\sandbox\submit.sh` 把这套检查放进 Windows Sandbox 去跑（`--selftest` 提权和受限令牌各一次、20 秒稳定性运行、单实例与设置保存恢复），这样测试窗口不会出现在真实桌面上。它依赖一个不在本仓库里的沙盒队列工具（`sandbox-run.js`），用环境变量 `FTM_SANDBOX_TOOLS` 指向它所在的目录。

## 许可

以 [GNU 较宽松通用公共许可证（LGPL）第 3 版或更新版本](https://www.gnu.org/licenses/lgpl-3.0.html)（SPDX：[`LGPL-3.0-or-later`](https://spdx.org/licenses/LGPL-3.0-or-later.html)）授权，完整条款见 [LICENSE](LICENSE)。每个源文件开头都有对应的 SPDX 声明。

简单说：你可以自由地使用、修改和再分发本程序，包括用于商业用途；再分发时须保留版权与许可声明并附上许可证文本，对本程序本身的修改必须继续以 LGPL 或 GPL 授权。本软件不提供任何担保。
