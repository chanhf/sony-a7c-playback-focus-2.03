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
#define T_LKM_NUM          46   /* libObj LkmLayerinfoIF::GetLogicalLayerNum @0x149261（逻辑层数量） */
#define T_LKM_VIS          47   /* libObj LkmLayerinfoIF::IsVisibleLayer(int) @0x14927d（逻辑层可见位图探针） */
#define T_VM               48   /* libObj pViewManager 全局指针（0x148d34c）→ ViewManager 实例（第44轮 ViewManager 层栈门控） */
#define T_VSPB             49   /* viewUnified2 ViewSinglePb vtable（0xb115a8）＝和历史 view 对象 +0 的 vptr 比较 */
#define T_FSYS_OPEN        50   /* 第51轮：libInfraFsys Fsys_Open 入口（0x1e57c|1）—— 缓存命中缺记录时模块自读文件头用（照上游 zvp_hal_read_sd_head） */
#define T_FSYS_READ        51   /* 第51轮：libInfraFsys Fsys_Read 入口（0x19088|1）—— 调用会再经本模块 hook0 → probe_after_read 解析记账 */
#define T_FSYS_CLOSE       52   /* 第51轮：libInfraFsys Fsys_Close 入口（0x18fc0|1）—— 读完关闭句柄 */
#define T_N                53
/* 第48轮（ERR 排查）：删掉第42轮诊断钩子遗留的 4 个表项 T_VCONT(旧46)/T_CLCONT(旧49)/T_ECD(旧50)/T_ECDCONT(旧51)。
   其中 T_ECD/T_ECDCONT 指向 viewUnified6.so —— 该库是 dlopen 按需加载的，若 mlv2 core 扫描 mods 时它还没映射，
   RLC1 的「声明的库必须都已映射」检查失败（reloc_apply 返回 -2 → mod invalid → 菜单显示 ERR）。
   钩子早没了，这两项是纯死重，删掉后 RLC1 只声明 4 个常驻库（libObj/viewUnified2/libInfraFsys/libdig_level）。 */
#endif