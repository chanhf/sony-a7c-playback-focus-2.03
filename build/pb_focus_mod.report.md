# mt2mod 移植报告

- payload `pb_focus_mod.bin`  13232 B  md5 `68eb3d358aaeab07edae1066a127b5b3`
- maps `maps_live35.txt`
- 产物 `回放焦点显示.mod`  13740 B  sha256 `f527795e362de7dc73b9c6e84dc6b113381cb24631142cdf7ce7949507daa113`

## hook

| # | 运行时地址 | 目标 | 链接地址 | patch | 原厂字节 |
|---|---|---|---|---|---|
| 0 | 0x04B10088 | libInfraFsys.so+0x19088 | 0x04B10088 | 12 B | `2de9f04f0e467f4985b00546` |
| 1 | 0x06A4A4B4 | libObj.so+0x6184B4 | 0x06A4A4B4 | 8 B | `fff776ff07f11407` |
| 2 | 0x04B1557C | libInfraFsys.so+0x1E57C | 0x04B1557C | 12 B | `2de9f0430d46394985b00446` |

## A 类：movw/movt 替换

| code 偏移 | 寄存器 | 原值 | 归属 | 链接地址 |
|---|---|---|---|---|

## B 类：数据区指针（就地改值）

| code 偏移 | 原值 | 归属 | 链接地址 |
|---|---|---|---|
| 0x32FC | 0x06A458A1 | libObj.so+0x6138A1 | 0x06A458A1 |
| 0x3300 | 0x06A45801 | libObj.so+0x613801 | 0x06A45801 |
| 0x3304 | 0x06A45751 | libObj.so+0x613751 | 0x06A45751 |
| 0x3308 | 0x06A47423 | libObj.so+0x615423 | 0x06A47423 |
| 0x330C | 0x06A4744D | libObj.so+0x61544D | 0x06A4744D |
| 0x3310 | 0x06A5EC49 | libObj.so+0x62CC49 | 0x06A5EC49 |
| 0x3314 | 0x06A59629 | libObj.so+0x627629 | 0x06A59629 |
| 0x3318 | 0x06A45B4F | libObj.so+0x613B4F | 0x06A45B4F |
| 0x331C | 0x06A6EBFD | libObj.so+0x63CBFD | 0x06A6EBFD |
| 0x3320 | 0x06A4923D | libObj.so+0x61723D | 0x06A4923D |
| 0x3324 | 0x06A49025 | libObj.so+0x617025 | 0x06A49025 |
| 0x3328 | 0x06A5E8EB | libObj.so+0x62C8EB | 0x06A5E8EB |
| 0x332C | 0x06A45D1D | libObj.so+0x613D1D | 0x06A45D1D |
| 0x3330 | 0x06A45EFF | libObj.so+0x613EFF | 0x06A45EFF |
| 0x3334 | 0x06584601 | libObj.so+0x152601 | 0x06584601 |
| 0x3338 | 0x06584151 | libObj.so+0x152151 | 0x06584151 |
| 0x333C | 0x06C8FF3B | libObj.so+0x85DF3B | 0x06C8FF3B |
| 0x3340 | 0x06C8FF9D | libObj.so+0x85DF9D | 0x06C8FF9D |
| 0x3344 | 0x06A4286D | libObj.so+0x61086D | 0x06A4286D |
| 0x3348 | 0x06C8C785 | libObj.so+0x85A785 | 0x06C8C785 |
| 0x334C | 0x06C8C95B | libObj.so+0x85A95B | 0x06C8C95B |
| 0x3350 | 0x0657EF2F | libObj.so+0x14CF2F | 0x0657EF2F |
| 0x3354 | 0x06A7318D | libObj.so+0x64118D | 0x06A7318D |
| 0x3358 | 0x06AB6EA5 | libObj.so+0x684EA5 | 0x06AB6EA5 |
| 0x335C | 0x06AB6EB5 | libObj.so+0x684EB5 | 0x06AB6EB5 |
| 0x3360 | 0x06AB6FCF | libObj.so+0x684FCF | 0x06AB6FCF |
| 0x3364 | 0x06A56E15 | libObj.so+0x624E15 | 0x06A56E15 |
| 0x3368 | 0x06A56EF5 | libObj.so+0x624EF5 | 0x06A56EF5 |
| 0x336C | 0x0788661C | libObj.so+0x145461C | 0x0788661C |
| 0x3370 | 0x078866A8 | libObj.so+0x14546A8 | 0x078866A8 |
| 0x3374 | 0x07886548 | libObj.so+0x1454548 | 0x07886548 |
| 0x3378 | 0x078866C8 | libObj.so+0x14546C8 | 0x078866C8 |
| 0x337C | 0x06A4A3A5 | libObj.so+0x6183A5 | 0x06A4A3A5 |
| 0x3380 | 0x06A4A4BD | libObj.so+0x6184BD | 0x06A4A4BD |
| 0x3384 | 0x170F5BFF | viewUnified2.so+0x4A1BFF | 0x170F5BFF |
| 0x3388 | 0x170F879D | viewUnified2.so+0x4A479D | 0x170F879D |
| 0x338C | 0x170D4989 | viewUnified2.so+0x480989 | 0x170D4989 |
| 0x3390 | 0x06A442F5 | libObj.so+0x6122F5 | 0x06A442F5 |
| 0x3394 | 0x06A44301 | libObj.so+0x612301 | 0x06A44301 |
| 0x3398 | 0x171B1BCD | viewUnified2.so+0x55DBCD | 0x171B1BCD |
| 0x339C | 0x171B1985 | viewUnified2.so+0x55D985 | 0x171B1985 |
| 0x33A0 | 0x04B10095 | libInfraFsys.so+0x19095 | 0x04B10095 |
| 0x33A4 | 0x0E4423C8 | libdig_level.so+0xE3C8 | 0x0E4423C8 |
| 0x33A8 | 0x04B15589 | libInfraFsys.so+0x1E589 | 0x04B15589 |
| 0x33AC | 0x170F8025 | viewUnified2.so+0x4A4025 | 0x170F8025 |

## 未处理

| code 偏移 | 寄存器 | 值 | 原因 |
|---|---|---|---|
| 0x1134 | r5 | 0x811C9DC5 | 不是任何库的地址（按常量保留） |
| 0x114C | r3 | 0x01000193 | 不是任何库的地址（按常量保留） |
| 0x178A | r1 | 0x40668000 | 不是任何库的地址（按常量保留） |
| 0x179A | r5 | 0x40467FFF | 不是任何库的地址（按常量保留） |
| 0x1D98 | r2 | 0x5F353143 | 不是任何库的地址（按常量保留） |
| 0x1DAA | r2 | 0x5F535543 | 不是任何库的地址（按常量保留） |
| 0x1DB4 | r2 | 0x4F465F42 | 不是任何库的地址（按常量保留） |
| 0x1DC2 | r2 | 0x505F5846 | 不是任何库的地址（按常量保留） |
| 0x1DE2 | lr | 0xCCCCCCCD | 不是任何库的地址（按常量保留） |
| 0x1E88 | r8 | 0x44200000 | 不是任何库的地址（按常量保留） |
| 0x2424 | r8 | 0x000186A0 | 不是任何库的地址（按常量保留） |
| 0x24E0 | r2 | 0x0A7C5AC5 | 不是任何库的地址（按常量保留） |
| 0x25A4 | r0 | 0x0009C400 | 不是任何库的地址（按常量保留） |
| 0x25BC | r0 | 0x00075300 | 不是任何库的地址（按常量保留） |
| 0x25D4 | ip | 0x10624DD3 | 不是任何库的地址（按常量保留） |
| 0x262C | r8 | 0xFFFFFC18 | 不是任何库的地址（按常量保留） |
| 0x27EA | r2 | 0xFFFFFC18 | 不是任何库的地址（按常量保留） |
| 0x286A | r1 | 0x7FFFFFFE | 不是任何库的地址（按常量保留） |
| 0x28B6 | r1 | 0x7FFFFFFE | 不是任何库的地址（按常量保留） |
| 0x2902 | r1 | 0x7FFFFFFE | 不是任何库的地址（按常量保留） |
| 0x2950 | r1 | 0x7FFFFFFE | 不是任何库的地址（按常量保留） |
| 0x2C14 | r2 | 0x5F353154 | 不是任何库的地址（按常量保留） |
| 0x2C24 | r2 | 0x5F535543 | 不是任何库的地址（按常量保留） |
| 0x2C2E | r2 | 0x4F465F42 | 不是任何库的地址（按常量保留） |
| 0x2C3C | r2 | 0x505F5846 | 不是任何库的地址（按常量保留） |
| 0x2D00 | lr | 0xCCCCCCCD | 不是任何库的地址（按常量保留） |
| 0x2FFA | r1 | 0x00040EDC | 不是任何库的地址（按常量保留） |
| 0x3080 | r1 | 0x0003D3C4 | 不是任何库的地址（按常量保留） |

## 声明库

| 库 | ref_lo | ref_hi |
|---|---|---|
| libObj.so | 0x06432000 | 0x078C6000 |
| viewUnified2.so | 0x16C54000 | 0x179F4000 |
| libInfraFsys.so | 0x04AF7000 | 0x04BC8000 |
| libdig_level.so | 0x0E434000 | 0x0E443000 |

## literal 池（0 槽）

