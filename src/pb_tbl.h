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
#define T_N                45
#endif