// SPDX-FileCopyrightText: 2026 IamFelix1111
// SPDX-License-Identifier: LGPL-3.0-or-later
// strings.h - UI string table.
// English and Simplified Chinese are compiled into the executable; the language
// is chosen once at start-up from the user's UI language (see strings.cpp).
// "{0}".."{2}" inside a string are placeholders filled by util::Format().
#pragma once
#include "common.h"

#define FTM_STRING_LIST(X)                                                                     \
    /* window */                                                                               \
    X(AppTitle,               L"Task Manager",                               L"任务管理器")          \
    X(AppName,                L"Fast Task Manager",                          L"快速任务管理器")       \
    /* tabs */                                                                                 \
    X(TabProcesses,           L"Processes",                                  L"进程")                \
    X(TabPerformance,         L"Performance",                                L"性能")                \
    X(TabDetails,             L"Details",                                    L"详细信息")            \
    X(TabServices,            L"Services",                                   L"服务")                \
    /* processes tab */                                                                        \
    X(GroupApps,              L"Apps ({0})",                                 L"应用 ({0})")          \
    X(GroupBackground,        L"Background processes ({0})",                 L"后台进程 ({0})")      \
    X(GroupWindows,           L"Windows processes",                           L"Windows 进程")   \
    X(ServiceHost,            L"Service Host: {0}",                         L"服务主机: {0}")       \
    /* columns */                                                                              \
    X(ColName,                L"Name",                                       L"名称")                \
    X(ColStatus,              L"Status",                                     L"状态")                \
    X(ColCpu,                 L"CPU",                                        L"CPU")                 \
    X(ColMemory,              L"Memory",                                     L"内存")                \
    X(ColDisk,                L"Disk",                                       L"磁盘")                \
    X(ColPid,                 L"PID",                                        L"PID")                 \
    X(ColUser,                L"User name",                                  L"用户名")              \
    X(ColMemActivePrivate,    L"Memory (active private working set)",        L"内存(活动的专用工作集)") \
    X(ColDescription,         L"Description",                                L"描述")                \
    /* states */                                                                               \
    X(StateRunning,           L"Running",                                    L"正在运行")            \
    X(StateSuspended,         L"Suspended",                                  L"已暂停")              \
    X(SvcStopped,             L"Stopped",                                    L"已停止")              \
    X(SvcStartPending,        L"Starting",                                   L"正在启动")            \
    X(SvcStopPending,         L"Stopping",                                   L"正在停止")            \
    /* menus */                                                                                \
    X(MenuFile,               L"&File",                                      L"文件(&F)")            \
    X(MenuOptions,            L"&Options",                                   L"选项(&O)")            \
    X(MenuView,               L"&View",                                      L"查看(&V)")            \
    X(MenuHelp,               L"&Help",                                      L"帮助(&H)")            \
    X(MenuRunNew,             L"Run &new task",                              L"运行新任务(&N)")      \
    X(MenuRestartElevated,    L"&Restart as administrator",                  L"以管理员身份重新启动(&R)") \
    X(MenuExit,               L"E&xit",                                      L"退出(&X)")            \
    X(MenuAlwaysOnTop,        L"&Always on top",                             L"置顶(&A)")            \
    X(MenuMinimizeOnUse,      L"&Minimize on use",                           L"使用时最小化(&M)")    \
    X(MenuRefreshNow,         L"&Refresh now",                               L"立即刷新(&R)")        \
    X(MenuUpdateSpeed,        L"&Update speed",                              L"更新速度(&U)")        \
    X(SpeedHigh,              L"&High",                                      L"高(&H)")              \
    X(SpeedNormal,            L"&Normal",                                    L"正常(&N)")            \
    X(SpeedLow,               L"&Low",                                       L"低(&L)")              \
    X(SpeedPaused,            L"&Paused",                                    L"已暂停(&P)")          \
    X(MenuAbout,              L"&About Fast Task Manager",                   L"关于快速任务管理器(&A)") \
    /* context menus */                                                                        \
    X(CtxExpand,              L"E&xpand",                                    L"展开(&X)")            \
    X(CtxCollapse,            L"Coll&apse",                                  L"折叠(&A)")            \
    X(CtxSwitchTo,            L"Swi&tch to",                                 L"切换至(&T)")          \
    X(CtxEndTask,             L"&End task",                                  L"结束任务(&E)")        \
    X(CtxEndTree,             L"E&nd process tree",                          L"结束进程树(&N)")      \
    X(CtxGoDetails,           L"Go to &details",                             L"转到详细信息(&D)")    \
    X(CtxGoServices,          L"Go to s&ervice(s)",                          L"转到服务(&V)")        \
    X(CtxOpenLocation,        L"Open file &location",                        L"打开文件所在的位置(&L)") \
    X(CtxProperties,          L"Propert&ies",                                L"属性(&I)")            \
    X(CtxSearchOnline,        L"Search &online",                             L"联机搜索(&O)")        \
    X(CtxSetPriority,         L"Set &priority",                              L"设置优先级(&P)")      \
    X(PrioRealtime,           L"&Realtime",                                  L"实时(&R)")            \
    X(PrioHigh,               L"&High",                                      L"高(&H)")              \
    X(PrioAboveNormal,        L"&Above normal",                              L"高于正常(&A)")        \
    X(PrioNormal,             L"&Normal",                                    L"正常(&N)")            \
    X(PrioBelowNormal,        L"&Below normal",                              L"低于正常(&B)")        \
    X(PrioLow,                L"&Low",                                       L"低(&L)")              \
    /* services */                                                                             \
    X(SvcStart,               L"St&art",                                     L"启动(&A)")            \
    X(SvcStop,                L"Sto&p",                                      L"停止(&P)")            \
    X(SvcRestart,             L"Res&tart",                                   L"重新启动(&T)")        \
    X(SvcOpenConsole,         L"Open &Services",                             L"打开服务(&S)")        \
    X(ErrService,             L"The service could not be {0}.\n\n{1}",       L"无法{0}服务。\n\n{1}") \
    X(VerbStarted,            L"started",                                    L"启动")                \
    X(VerbStopped,            L"stopped",                                    L"停止")                \
    X(VerbRestarted,          L"restarted",                                  L"重新启动")            \
    /* footer */                                                                               \
    X(FooterCpu,              L"CPU",                                        L"CPU")                 \
    X(FooterMemory,           L"Memory",                                     L"内存")                \
    X(FooterDisk,             L"Disk",                                       L"磁盘")                \
    X(FooterNetwork,          L"Network",                                    L"网络")                \
    /* performance tab */                                                                      \
    X(PerfCpu,                L"CPU",                                        L"CPU")                 \
    X(PerfMemory,             L"Memory",                                     L"内存")                \
    X(PerfDiskName,           L"Disk {0}",                                   L"磁盘 {0}")            \
    X(PerfUtilization,        L"Utilization",                                L"利用率")              \
    X(PerfSpeed,              L"Speed",                                      L"速度")                \
    X(PerfProcesses,          L"Processes",                                  L"进程")                \
    X(PerfThreads,            L"Threads",                                    L"线程")                \
    X(PerfHandles,            L"Handles",                                    L"句柄")                \
    X(PerfUptime,             L"Up time",                                    L"正常运行时间")        \
    X(PerfLogical,            L"Logical processors",                         L"逻辑处理器")          \
    X(GraphChange             , L"Change graph &to",                            L"将图形更改为(&T)")          \
    X(GraphOverall            , L"Overall utilization",                         L"总体利用率")          \
    X(GraphPerCore            , L"Logical processors",                          L"逻辑处理器")          \
    X(PerfInUse,              L"In use (Compressed)",                        L"使用中(已压缩)")      \
    X(PerfAvailable,          L"Available",                                  L"可用")                \
    X(PerfCommitted,          L"Committed",                                  L"已提交")              \
    X(PerfCached,             L"Cached",                                     L"已缓存")              \
    X(PerfPagedPool,          L"Paged pool",                                 L"分页缓冲池")          \
    X(PerfNonPagedPool,       L"Non-paged pool",                             L"非分页缓冲池")        \
    X(PerfActiveTime,         L"Active time",                                L"活动时间")            \
    X(PerfRead,               L"Read",                                       L"读取")                \
    X(PerfWrite,              L"Write",                                      L"写入")                \
    X(PerfCapacity,           L"Capacity",                                   L"容量")                \
    X(PerfAdapter,            L"Adapter name",                               L"适配器")              \
    X(PerfThroughput,         L"Throughput",                                 L"通过量")              \
    X(PerfSend,               L"Send",                                       L"发送")                \
    X(PerfReceive,            L"Receive",                                    L"接收")                \
    X(PerfIpv4,               L"IPv4 address",                               L"IPv4 地址")           \
    X(PerfIpv6,               L"IPv6 address",                               L"IPv6 地址")           \
    /* dialogs and messages */                                                                 \
    X(DlgRunTitle,            L"Create new task",                            L"创建新任务")          \
    X(DlgRunPrompt,           L"Type the name of a program, folder, document or Internet resource, and Windows will open it for you.", \
                              L"键入程序、文件夹、文档或 Internet 资源的名称, Windows 将为您打开它。")                       \
    X(DlgBrowse,              L"Browse...",                                  L"浏览...")             \
    X(DlgBrowseTitle,         L"Browse for a program",                       L"浏览程序")            \
    X(DlgBrowseFilter,        L"Programs (*.exe;*.com;*.bat;*.cmd)|*.exe;*.com;*.bat;*.cmd|All files (*.*)|*.*|", \
                              L"程序 (*.exe;*.com;*.bat;*.cmd)|*.exe;*.com;*.bat;*.cmd|所有文件 (*.*)|*.*|")         \
    X(DlgOk,                  L"OK",                                         L"确定")                \
    X(DlgCancel,              L"Cancel",                                     L"取消")                \
    X(DlgAboutTitle,          L"About Fast Task Manager",                    L"关于快速任务管理器")   \
    X(DlgAboutText,           L"{0} version {1}\n\nA fast, native task manager for Windows.\n\nOne system call per refresh; only the visible rows are painted.\n\nWindows API and C++17 - no frameworks, no runtime dependencies.\n\nLicensed under GNU LGPL v3 or later.", \
                              L"{0} 版本 {1}\n\n快速、原生的 Windows 任务管理器。\n\n一次系统调用采集全部进程; 只绘制可见的行。\n\n纯 Win32 API + C++17 编写, 无框架、无运行时依赖。\n\n以 GNU LGPL 第 3 版或更新版本授权。") \
    X(WarnEndSystem,          L"Do you want to end the system process \"{0}\"? Ending it can make Windows unstable or shut down, and all unsaved data will be lost.", \
                              L"是否要结束系统进程“{0}”?这样做可能导致 Windows 不稳定或关闭, 所有未保存的数据都将丢失。") \
    X(ErrTerminate,           L"Unable to terminate process \"{0}\".",        L"无法结束进程“{0}”。")  \
    X(ErrAccessDenied,        L"Access is denied.",                          L"拒绝访问。")          \
    X(AskElevation,           L"This operation needs administrator rights.\nDo you want to restart Fast Task Manager elevated?", \
                              L"此操作需要管理员权限。\n是否以管理员身份重新启动快速任务管理器?")                       \
    X(WarnRealtime,           L"Setting the priority of \"{0}\" to realtime can make the system unstable.\nDo you want to continue?", \
                              L"将“{0}”的优先级设置为实时可能导致系统不稳定。\n是否继续?")

enum class Str : int {
#define FTM_STR_ENUM(id, en, zh) id,
    FTM_STRING_LIST(FTM_STR_ENUM)
#undef FTM_STR_ENUM
        Count
};

// Returns the string for the UI language chosen at start-up.
PCWSTR Tr(Str id);
