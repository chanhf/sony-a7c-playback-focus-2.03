/* pb_tbl.h — 指针表下标（C 与汇编共用；改表务必两处同步） */
#ifndef PB_TBL_H
#define PB_TBL_H
#define T_WIDGET_CTOR      0
#define T_SET_LAYER        1
#define T_SET_POS          2
#define T_LAYER_ACTIVE     3
#define T_LAYER_CLEAR      4
#define T_SET_ANIMATE      5
#define T_MOVE_LAST        6
#define T_WIDGET_MOVE_LAST 7
#define T_GENID            8
#define T_CREATE_LAYER     9
#define T_SYSINST          10
#define T_ONANIMATE        11
#define T_W_SET_SIZE       12
#define T_SET_PASSIVE      13
#define T_CI_CTOR          14
#define T_CI_SET_SIZE      15
#define T_CIP_CTOR         16
#define T_CIP_ARENA        17
#define T_RM_CREATEIMG     18
#define T_IMG_GETDATA      19
#define T_IMG_GETRESID     20
#define T_GET_ARENA        21
#define T_GFX_GETINT       22
#define T_GRM_LOCK         23
#define T_GRM_UNLOCK       24
#define T_GRM_ROWPY        25
#define T_SPRITE_SETIMG    26
#define T_SPRITE_INV       27
#define T_L_ORIENT_EVENT   28
#define T_L_LOE            29
#define T_L_CHG_ORI        30
#define T_L_INH_ORI        31
#define T_HOOK1_ORIG       32
#define T_HOOK1_EPI        33
#define T_PBOPEN           34
#define T_GET_PVB          35
#define T_GET_PVM          36
#define T_GFX_FBW          37
#define T_GFX_FBH          38
#define T_PANEL_ROT        39
#define T_VIEW_PAT         40
#define T_FSREAD12         41
#define T_DL_ROLL          42
#define T_FSOPEN12         43   /* libInfraFsys+0x1e588（hook2 续点 = Fsys_Open+12，带 Thumb 位） */
#define T_GET_MENU         44   /* viewUnified2 CmnForUseMultipleViewStatus::getMenuExistenceStatus（状态字 bit1） */
#define T_GET_CAUTION      45   /* CmnForUseMultipleViewStatus::getCautionModeStatus（状态字 bit14，caution/消息确认对话框打开=1） */
#define T_VCONT            46   /* viewUnified2 ViewCautionToInstance 续点 0x21fc52|1（hook3 = vu2+0x21fc4a 8B，对话框视图工厂探针） */
#define T_LKM_NUM          47   /* libObj LkmLayerinfoIF::GetLogicalLayerNum @0x149261（逻辑层数量） */
#define T_LKM_VIS          48   /* libObj LkmLayerinfoIF::IsVisibleLayer(int) @0x14927d（逻辑层可见位图探针） */
#define T_CLCONT           49   /* libObj WidgetSystem::createLayer 续点 0x617244|1（hook4 = libObj+0x61723c 8B） */
#define T_ECD              50   /* viewUnified6 ViewExecuteConfirmDlgToInstance @0x5249d（执行确认对话框视图工厂） */
#define T_ECDCONT          51   /* viewUnified6 ViewExecuteConfirmDlgToInstance 续点 0x524a4|1（hook5 = vu6+0x5249c 8B） */
#define T_VM               52   /* libObj pViewManager 全局指针（0x148d34c）→ ViewManager 实例（第44轮 ViewManager 层栈门控） */
#define T_VSPB             53   /* viewUnified2 ViewSinglePb vtable（0xb115a8）＝和历史 view 对象 +0 的 vptr 比较 */
#define T_N                54
#endif