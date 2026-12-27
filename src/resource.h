#pragma once

#define IDI_APP_ICON          101
#define IDR_ADB_EXE           201
#define IDR_ADB_WIN_API       202
#define IDR_ADB_WIN_USB_API   203
#define IDR_SPLASH_PNG        204
#define IDR_HEADER_PNG        205

#define IDC_LBL_DEVICES       1000
#define IDC_CMB_DEVICES       1001
#define IDC_BTN_REFRESH_DEV   1002
#define IDC_BTN_HELP          1003
#define IDC_LBL_SEARCH        1016
#define IDC_EDT_SEARCH        1004
#define IDC_LBL_FILTER        1017
#define IDC_CMB_FILTER        1005
#define IDC_BTN_SELECT_ALL    1006
#define IDC_BTN_CLEAR_SEL     1007
#define IDC_LBL_LIST          1018
#define IDC_LIST_APPS         1008
#define IDC_BTN_UNINSTALL     1009
#define IDC_BTN_DISABLE       1010
#define IDC_BTN_RESTORE       1011
#define IDC_PROGRESS          1012
#define IDC_LBL_LOG           1019
#define IDC_EDT_LOG           1013
#define IDC_LBL_STATUS        1014
#define IDC_LBL_COUNT         1015
#define IDC_LBL_LIVE_ALERT    1020
#define IDC_BTN_CLEAN         1021

#define ID_ACCEL_HELP         1101
#define ID_ACCEL_REFRESH      1102
#define ID_ACCEL_SEARCH       1103
#define ID_ACCEL_DELETE       1104

#define IDT_AUTO_POLL         2001
#define IDT_SPLASH_CLOSE      2002
#define IDT_SEARCH_ANNOUNCE   2003

#define WM_APP_DEVICES_READY  (WM_APP + 1)
#define WM_APP_PACKAGES_READY (WM_APP + 2)
#define WM_APP_ACTION_PROG    (WM_APP + 3)
#define WM_APP_ACTION_DONE    (WM_APP + 4)
#define WM_APP_ADB_READY      (WM_APP + 5)
#define WM_APP_LOG_LINE       (WM_APP + 6)
#define WM_APP_CLEAN_SCAN_DONE (WM_APP + 7)
#define WM_APP_CLEAN_DONE     (WM_APP + 8)
