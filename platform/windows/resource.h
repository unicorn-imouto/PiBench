#ifndef RESOURCE_H
#define RESOURCE_H

#define IDI_APP_ICON          101

/* Controls */
#define IDC_RADIO_SINGLE      1001
#define IDC_RADIO_MULTI       1002
#define IDC_RADIO_SCALE_100K  1003
#define IDC_RADIO_SCALE_10M   1004
#define IDC_COMBO_SINGLE_CORE 1005
#define IDC_BTN_SELECT_ALL    1006
#define IDC_BTN_CLEAR_ALL     1007
#define IDC_BTN_START         1008
#define IDC_BTN_STOP          1009
#define IDC_BTN_COPY_RESULT   1010
#define IDC_BTN_VERIFY        1011
#define IDC_PROGRESS          1012
#define IDC_CHECK_SMT         1013
#define IDC_COMBO_DURATION    1014
#define IDC_CORE_GRID_BASE    2000

/* Custom messages */
#define WM_APP_PROGRESS       (WM_APP + 1)
#define WM_APP_FINISHED       (WM_APP + 2)
#define WM_APP_VERIFY_DONE    (WM_APP + 3)

#endif /* RESOURCE_H */
