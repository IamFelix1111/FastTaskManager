// SPDX-FileCopyrightText: 2026 IamFelix1111
// SPDX-License-Identifier: LGPL-3.0-or-later
// resource.h - resource identifiers
#pragma once

#define IDI_APP                 101
#define IDD_RUN                 102
#define IDD_ABOUT               103

#define IDC_RUN_EDIT            1001
#define IDC_RUN_BROWSE          1002
#define IDC_ABOUT_ICON          1003
#define IDC_ABOUT_TEXT          1004
#define IDC_STATIC              -1

#define IDC_LIST                10020
#define IDC_END_TASK            10021      // the End task button of the Processes page

// ---- menu / command ids ----------------------------------------------------
#define ID_FILE_RUN             40001
#define ID_FILE_RESTART_ELEVATED 40002
#define ID_FILE_EXIT            40003

#define ID_OPT_ONTOP            40010
#define ID_OPT_MINIMIZE_ON_USE  40011

#define ID_VIEW_REFRESH         40020
#define ID_VIEW_SPEED_HIGH      40021
#define ID_VIEW_SPEED_NORMAL    40022
#define ID_VIEW_SPEED_LOW       40023
#define ID_VIEW_SPEED_PAUSED    40024

#define ID_HELP_ABOUT           40030

// context menu
#define ID_CTX_SWITCH_TO        40101
#define ID_CTX_END_TASK         40102
#define ID_CTX_END_TREE         40103
#define ID_CTX_GO_DETAILS       40104
#define ID_CTX_GO_SERVICES      40105
#define ID_CTX_OPEN_LOCATION    40106
#define ID_CTX_PROPERTIES       40107
#define ID_CTX_SEARCH_ONLINE    40108
#define ID_CTX_EXPAND           40109
#define ID_CTX_PRIORITY_FIRST   40110       // + IDLE..REALTIME order, see actions.cpp
#define ID_CTX_PRIORITY_LAST    40115

// services
#define ID_SVC_START            40201
#define ID_SVC_STOP             40202
#define ID_SVC_RESTART          40203
#define ID_SVC_OPEN_MSC         40204

#define ID_TAB_FIRST            40301       // accelerator ids for Ctrl+1..Ctrl+5
#define ID_TAB_LAST             40305
#define ID_ACC_NEXT_TAB         40311
#define ID_ACC_PREV_TAB         40312
#define ID_ACC_END_TASK         40313
#define ID_ACC_NEW_TASK         40314

// performance page graph modes
#define ID_GRAPH_OVERALL        40320       // CPU: one graph for all logical processors
#define ID_GRAPH_PERCORE        40321       // CPU: one small graph per logical processor

// ---- timers ----------------------------------------------------------------
#define TIMER_REBUILD           1
#define TIMER_ENDTASK_CHECK     2
#define TIMER_SELFTEST          3
#define TIMER_EXIT              4

// ---- private window messages ----------------------------------------------
#define WM_APP_SNAPSHOT         (WM_APP + 1)   // lParam = LiveSnapshot*
#define WM_APP_META_PATH        (WM_APP + 2)   // lParam = PathMetaResult*
#define WM_APP_META_KEY         (WM_APP + 3)   // lParam = KeyMetaResult*
#define WM_APP_SERVICES         (WM_APP + 4)   // lParam = std::vector<ServiceInfo>*
#define WM_APP_TAB_CHANGED      (WM_APP + 5)   // from the tab strip
