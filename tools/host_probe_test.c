/* host_probe_test.c — C 版 probe_after_read 的主机离线对齐测试（x86 编译，不碰 ARM）
 *
 * 做法：直接 #include 模块源码（同一 TU 才能摸到 static 的 g_scr），
 * 用桩替换 fx_sys3（日志/系统调用全部失效，不影响解析），然后对每个
 * 输入文件取头部 min(size, 0x4000) 喂给 probe_after_read，把 g_scr 的
 * 关键字段按一行 CSV 打到 stdout，由 align_probe_test.py 与 Python 参考
 * 解析器 (unified_parse_test.py) 逐字段比对。
 *
 * 编译（zig cc 本机 x86）： zig cc -O1 -o build/host_probe_test.exe tools/host_probe_test.c
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef uint8_t u8;
typedef uint32_t u32;

long fx_sys3(u32 nr, u32 a1, u32 a2, u32 a3)
{
    (void)nr; (void)a1; (void)a2; (void)a3;
    return -1;   /* 主机上 open/write/close 全部失败 → 日志函数变 no-op */
}

#define PB_HOST 1
#include "../src/pb_focus_mod.c"

int main(int argc, char **argv)
{
    for (int i = 1; i < argc; i++) {
        FILE *f = fopen(argv[i], "rb");
        if (!f) { printf("ERR open\n"); continue; }
        static u8 buf[0x4000];
        size_t n = fread(buf, 1, sizeof(buf), f);
        fclose(f);
        /* 每次文件前清状态，保证独立 */
        for (unsigned k = 0; k < sizeof(g_scr); k++) g_scr[k] = 0;
        probe_after_read(buf, (u32)n);
        u32 sig = scr_get(S_SIGCNT);
        u32 ok = scr_get(S_OKCNT);
        u32 stage = 0, sslot = 0;
        if (sig) {
            volatile u32 *sl = (volatile u32 *)(g_scr + HIST_OFF + (((sig - 1u) & 7u) << 6));
            stage = sl[2]; sslot = sl[1];
        }
        printf("%s|len=%u|sig=%u|ok=%u|slot=%u|stage=%u|refw=%u|refh=%u|cx=%u|cy=%u|fw=%u|fh=%u|"
               "ori=%u|tiff=%u|mn=%u|ifd0=%u|exif=%u\n",
               argv[i], (u32)n, sig, ok, sslot, stage,
               scr_get(S_REFW), scr_get(S_REFH), scr_get(S_CX), scr_get(S_CY),
               scr_get(S_FW), scr_get(S_FH), scr_get(S_ORIENT),
               scr_get(S_TIFFOFF), scr_get(S_MNOFF), scr_get(S_IFD0), scr_get(S_EXIF));
    }
    return 0;
}