# SAA 与 SaaPatcher 技术参考

这是 [README](../README.md) 的详细附录：记录当前 `samp.saa` 的格式、完整文件清单、ModLoader 调用链和兼容性验证。只想知道怎么用，看 README 就够了。

## 分析的归档

- 文件：`samp.saa`
- 大小：2,689,408 字节
- SHA-256：`596895c61a70f558a9ad6b9b44cb5c9ac4b374e95ee2266ac9c88585898f8ae7`

归档内容在不同 SA-MP 版本/发行包之间可以不同。下面的条目表属于这份哈希对应的归档；插件内嵌 26 个基名和默认开关（按这份归档与单机逐字节对照得到）。归档内容换了以后要重新检查默认开关；配置文件允许逐项改为另一个选择。

## 容器布局

| 偏移 | 长度 | 内容 |
| --- | ---: | --- |
| `0x000000` | 256 字节 | 头。前 248 字节伪装成旧式 `SAA2` 头（magic `SAA2`、计数 22、其余为随机填充），末尾 8 字节是两个经 XOR 混淆的 v2 字段 |
| `0x000100` | 2,686,976 字节 | 各文件的数据块。首块从 `0x100` 开始，每个文件占用的长度按 2 KiB 向上取整，数据全部加密 |
| `0x290100` | 2,048 字节 | 256 槽的条目表，整表再加密一次 |
| `0x290900` | 128 字节 | 对从数据区到条目表末尾的签名 |

这份归档的 v2 头解出后：

- 归档 id：`0x83433`，版本：`2`；
- 签名长度：128；
- 无效槽位号：189；
- 伪头里的文件数 22 不是真实数量；解密条目表后是 **28 个有效槽位**，其余 228 个是自引用伪条目。

有效槽位形成一条前向链：每个有效槽位低 8 位是“前一个有效槽位的槽位号”，高 24 位是文件大小；第一个有效槽位指向无效槽位 189。自引用（`prev == 自己的槽位号`）的槽位是假条目，查找会拒绝它。文件数据相对于头的偏移，是把链上排在它前面的文件大小各自向上取整到 2048 后累加。

加密/完整性细节（只是格式说明，插件运行时不读取这些数据）：

- 文件名哈希是 Bob Jenkins lookup2 风格 32 位哈希：初值 `a = b = 0x9E3779B9`、`c = 0x12345678`，文件名先转小写（归档只保存哈希，不保存名字）。
- 条目表用客户端里的 `TinyEncrypt` 按 8 字节块解密；它是带“每块后滚动密钥”的 XTEA 风格算法，不是标准 XTEA。条目再经循环位移、XOR `0xC103D3E7`，并在签名验证通过后再 XOR 自身文件名哈希，才能读出 `prev` 和大小。
- 文件数据按 2048 字节块处理。每个文件的 16 字节初始密钥从 **TEA 解密后的条目表**（尚未逐项去混淆）中偏移 `hash % (2048 - 16)` 处截取；每解密一个 8 字节小块，密钥也会滚动。因此同一个加密字节块在不同文件里不能孤立解密。
- 尾部 128 字节是对从数据区到条目表末尾这段内容的签名。`samp.dll` 验证它，再决定是否把条目元数据按上述规则 XOR；本归档是随客户端发布的有效签名样本。

## SA-MP 的查找规则

SA-MP 初始化时安装一组文件 API 钩子，入口是 `CreateFileA`。处理路径时：

1. 只取**最后一个 `/` 或 `\` 后面的基名**，完全不看目录。`data\melee.dat`、`mods\melee.dat` 和 `D:\anything\MELEE.DAT` 对它都是 `MELEE.DAT`。
2. 如果路径最后一个字符是空格，去掉一个尾随空格。
3. 基名转小写，计算上面的 32 位哈希，再在 SAA 条目树里找。
4. 找到有效槽位：不调用磁盘上的 `CreateFileA`，而是造一个 SA-MP 自己的伪 `HANDLE`，返回内存里的 SAA 解密结果。SA-MP 同时钩了 `ReadFile`、`GetFileSize`、`SetFilePointer`、`CloseHandle`、`GetFileType` 来服务这些伪句柄。
5. 没找到：才转到原来的系统 `CreateFileA`，从实际路径打开磁盘文件。

所以这是“**以基名做键的进程内覆盖**”，不是按完整路径挂载的只读盘。只要在钩子安装之后、同一进程内有代码通过这个 `CreateFileA` 路径请求某个基名，不论目录是什么，都会命中同名归档项。文件名哈希碰撞理论上也会命中；官方归档打包器会检查并拒绝重复/碰撞条目。

伪句柄只处理了上述几个 API；把它当普通文件句柄传给别的 Win32 文件 API 不在这个机制的设计内。后文列出的 26 个单机文件就是当前归档中可按文件名命中的有效槽位。

## 当前归档的完整文件清单

下面“单机文件”是同一台机器上 `C:\Program Files (x86)\Rockstar Games\GTA San Andreas` 里按相对路径找到的同名文件，均按解密后全文 SHA-256 对比。**“不同”的 16 个是全量绕过 SAA 后内容会变化的覆盖；另 10 个虽然也走归档分支，但内容与单机文件逐字节相同。默认 INI 只绕过后面 10 个，前面 16 个继续走 SAA。**

### 内容与单机文件不同的 16 个

| 文件名（大小写不敏感） | SAA 槽位 | SAA 内大小 | 单机文件大小 | 单机相对路径 |
| --- | ---: | ---: | ---: | --- |
| `stream.ini` | 5 | 199 | 197 | `stream.ini` |
| `tracks2.dat` | 17 | 1 | 1,892 | `data/Paths/tracks2.dat` |
| `tracks4.dat` | 19 | 1 | 18,347 | `data/Paths/tracks4.dat` |
| `vehicle.txd` | 21 | 1,360,296 | 1,360,296 | `models/generic/vehicle.txd` |
| `props.ide` | 29 | 26,326 | 26,326 | `data/maps/interior/props.ide` |
| `LAn2.ide` | 119 | 9,552 | 9,565 | `data/maps/LA/LAn2.ide` |
| `script.img` | 135 | 194,560 | 581,632 | `data/script/script.img` |
| `peds.ide` | 145 | 36,378 | 33,401 | `data/peds.ide` |
| `default.ide` | 152 | 3,899 | 4,679 | `data/default.ide` |
| `LAxref.ide` | 164 | 10,479 | 10,473 | `data/maps/LA/LAxref.ide` |
| `loadscs.txd` | 174 | 524,456 | 3,279,272 | `models/txd/loadscs.txd` |
| `ar_stats.dat` | 194 | 3,530 | 3,593 | `data/ar_stats.dat` |
| `default.dat` | 201 | 662 | 577 | `data/default.dat` |
| `LAw2.ide` | 209 | 11,059 | 11,060 | `data/maps/LA/LAw2.ide` |
| `main.scm` | 213 | 103,876 | 3,079,599 | `data/script/main.scm` |
| `gta.dat` | 214 | 3,828 | 3,776 | `data/gta.dat` |

### 内容与单机文件相同的 10 个

| 文件名（大小写不敏感） | SAA 槽位 | 大小（两边相同） | 单机相对路径 |
| --- | ---: | ---: | --- |
| `melee.dat` | 8 | 6,306 | `data/melee.dat` |
| `carmods.dat` | 44 | 9,110 | `data/carmods.dat` |
| `handling.cfg` | 62 | 64,532 | `data/handling.cfg` |
| `object.dat` | 73 | 126,118 | `data/object.dat` |
| `weapon.dat` | 100 | 11,585 | `data/weapon.dat` |
| `surface.dat` | 179 | 576 | `data/surface.dat` |
| `timecyc.dat` | 192 | 40,037 | `data/timecyc.dat` |
| `vehicles.ide` | 208 | 21,093 | `data/vehicles.ide` |
| `ped.dat` | 212 | 1,276 | `data/ped.dat` |
| `shopping.dat` | 229 | 46,875 | `data/shopping.dat` |

两表合计 26 个“有文件名、会进入 `CreateFileA` 基名查找”的有效槽位。实际是否读取取决于进程是否通过 SA-MP 的 `CreateFileA` 钩子请求对应基名；只有 INI 中设为 `1` 的文件才会被送去查磁盘，其余仍调用原 `GetFileIndex` 走 SAA。

### 其它 2 个归档内部资源（不在本插件处理范围）

| 文件名 | SAA 槽位 | 大小 | 说明 |
| --- | ---: | ---: | --- |
| `bindat.bin` | 56 | 2,497 | 给 IDE/IPL 文件做完整性校验用的内部二进制表。0.3.7-R5 重建代码里有 `GetFileIndex(0xA848B69A)` 后直接取数据的路径，不走 `CreateFileA`。 |
| `logo.png` | 127 | 37,628 | 256×128 的 SA-MP logo，文件名哈希 `0xBADDEA6B`。重生画面和认证相关代码直接按 hash 取它，不走 `CreateFileA`。 |

这两个加上两表的 26 个，正好是 28 个有效槽位。它们不经过可按基名过滤的 `CreateFileA` 路径，本插件不处理。此外：

- `samp.dll` 启动时依然会打开并检查 `samp.saa` 的头部，首次查询时依然会验证签名；
- 第一次文件查询仍会加载条目表、验证签名和解密条目（补丁分支在查找函数返回之后）；
- 已经提前打开的 SAA 伪句柄不会被追回；
- 不走 SA-MP 这个 `CreateFileA` 钩子的读取，也不受影响。

## 和 ModLoader 的调用链

以本机 ModLoader 0.3.7 的 `handling.cfg` 为例：

1. 游戏的 `LoadHandlingData` 在地址 `0x5BD850` 调文件打开函数，参数原本是 `DATA\HANDLING.CFG`。
2. ModLoader 的 `std.data` 钩住这个调用点，在调用原函数之前改写**文件名参数**：
   - 只有一份 `handling.cfg` 模组文件：指向该模组文件；
   - 有多个：把默认文件和所有匹配项（含适用 readme 数据）合并到缓存，通常形如 `%LOCALAPPDATA%\modloader\<id>\gta3.std.data\0\handling.cfg`，再指向缓存；
   - 没有任何模组接管：保持 `DATA\HANDLING.CFG`。
3. 原游戏加载函数最终经 `fopen`/`CreateFileA` 打开这个**已经被 ModLoader 改写过的路径**，请求才到 SAMP 的 `Arch_CreateFileA`。

ModLoader 不是靠 SAMP 查 SAA 时顺便合并的，而是**先把传给 GTA 文件读取函数的路径改成自己的模组文件或缓存文件**。本插件只改 SAMP 查找完成后走哪一条分支，不会把 `CreateFileA` 的 `name` 参数改回 `DATA\HANDLING.CFG`。因此：

- 一个模组文件：绕过 SAA 后读到该模组文件；
- 多个 `handling.cfg`：读到 ModLoader 已合并好的缓存；
- ModLoader 没接管：才读单机根目录实际的 `data\handling.cfg`。

反过来，ModLoader 的缓存路径最后一段仍是 `handling.cfg`。没有本插件时，SAMP 的基名查找会把 ModLoader 的合并缓存也命中 SAA，用归档里的文件盖掉合并结果——这也是 ModLoader 0.3.7 要为 `timecyc.dat` 单独改名为 `timecyc.samp` 来躲避 SAMP 的原因。本插件让这些 ModLoader 已经指向的文件最终真正由 Windows 打开，所以合并配置不会失效；在这一点上反而让 ModLoader 的合并对 SAMP 生效。`std.data` 中其它在更高层改写文件名的合并逻辑也是同一条调用链。

ModLoader 0.3.7 源码依据（tag `v0.3.7`）：

- `handling.cpp` 中 `handling.cfg` 的 merger 及 `0x5BD850` 调用点；
- `data.hpp` 中的 `GetMergedData`：单模组返回模组文件，多模组生成合并缓存；
- `cache.hpp` / `utility.hpp`：合并缓存位于 `%LOCALAPPDATA%\modloader\<id>\gta3.std.data\0\`，文件基名仍是 `handling.cfg`；
- `timecyc.cpp`：检测到 SAMP 时把 `timecyc.dat` 另存为 `timecyc.samp`。

## 逐文件过滤

插件不再改写分支的 `je`。它用同一段 32 字节指令窗口定位 `Arch_CreateFileA` 到
`CArchiveFS::GetFileIndex(char*)` 的虚调用，并从分支前唯一的
`mov ecx, dword ptr [g_pArchive]` 取得全局对象指针。等 `CArchiveFS` 构造完成后，
复制该对象的 vtable（16 个槽位），把 offset `0x0C` 的 `GetFileIndex(char*)` 指向插件内的过滤器，
再只替换对象的 vtable 指针：

- 对配置为启用的基名，过滤器返回 `0xFFFFFFFF`；原分支照常走真实 `CreateFileA`。
- 其它名字调用捕获的原始虚函数，继续查 SAA。
- 代码页字节不改，也不改共享的 `.rdata` vtable；实例 vtable 和配置只在进程内存里。

`SaaPatcher.ini` 在 ASI 同目录创建/读取，`1` 表示绕过 SAA 读磁盘，`0` 表示保留 SAA。
默认 10 个为 `1`、16 个为 `0`。若另一个插件已把原分支改成全局 `0xEB`，本插件只记日志、不覆盖，
因为全局分支无法再按文件名保留 SAA。

## 早期的一字节全量绕过（已废弃）

以 0.3.7-R5 为例，`je` 位于 RVA `0x00062B7C`：

```asm
; 前面是 g_pArchive->GetFileIndex(...)，结果在 EAX
83 F8 FF    cmp  eax, -1
74 66       je   real_createfile   ; 原逻辑：未命中则读磁盘
50          push eax               ; 命中：取归档条目 ...
E8 ...      call ArchiveCreate...
...
; real_createfile:
; 调用真正的 CreateFileA(name, ...)
```

把 `74 66`（`je +0x66`）的第一个字节改成 `EB`，变成同长度的 `jmp +0x66`，忽略比较结果，总是落到真实 `CreateFileA` 路径。位移和后续指令都不用动，既不改函数长度，也不改调用约定。

旧版的运行时做法：

1. 在 `samp.dll` 的 PE 头验证 x86、PE32、节表和映像范围；
2. 在所有可执行节里找 32 字节指令窗口的原文（`0x74`）或已补丁版（`0xEB`）；
3. 只有原文恰好一处才 `VirtualProtect` 该页、写 1 字节、`FlushInstructionCache` 并恢复页保护；
4. 不修改磁盘上的 DLL，没有 Hook、注入器、Detours、MinHook 等第三方运行时依赖。

等待线程每 50 ms 调一次 `GetModuleHandleW(L"samp.dll")`：ASI 先加载就等它出现，`samp.dll` 先加载就立即处理；找到不匹配或匹配多次的 DLL 时只写日志、不写内存。插件用 `GetModuleHandleExW(...PIN...)` 固定自己到进程结束，避免卸载与等待线程的加载器锁竞态；代价是不能运行中热卸载。旧版补丁只存在于进程内存。该全量策略在 open.mp + 0.3.DL 实测中加载 `LAn2.IPL` 时崩溃（`0x00534134`），所以改为逐文件默认策略。

## 七个客户端的支持信息

| `samp` 子目录 | `samp.dll` 字节数 | `samp.dll` SHA-256 | `AddressOfEntryPoint` | `je` 所在 RVA |
| --- | ---: | --- | --- | --- |
| `0.3.7-R1` | 2,199,552 | `7E30F3C9CD99D5E2932410F486E8139AFFA2DAD19BD65AD9C328F6A4071943F7` | `0x0031DF13` | `0x0005F06C` |
| `0.3.7-R2` | 2,220,032 | `DE07A850590A43D83A40F9251741C07D3D0D74A217D5A09CB498A32982E8315B` | `0x003195DD` | `0x0005F13C` |
| `0.3.7-R3` | 1,204,224 | `81D39AF30EAFE6176DE82C57EF9D2A9EAA92268B18D7B17096F67919A9248040` | `0x000CC490` | `0x0006240C` |
| `0.3.7-R3-1` | 1,204,224 | `9C9B2CC31A4CED6967420B1880C096B5C4E7630E227AA379BE4019C21B6FDDC1` | `0x000CC4D0` | `0x0006240C` |
| `0.3.7-R4` | 1,204,224 | `15DB80C5C9E02E011F16509D081D1CE7C8526238200814EBC16BA1F4F9FF12AB` | `0x000CBCB0` | `0x00062B3C` |
| `0.3.7-R5` | 1,204,224 | `B72B5DBE725F81864CA3F78BC7063BDA56CC05FC7188AF822FA7A754432553A2` | `0x000CBC90` | `0x00062B7C` |
| `0.3.DL` | 1,466,368 | `BCCDB297464BD382625635BE25585DF07A8FA6668BC0015650708E3EB4FFCD4B` | `0x000FDB60` | `0x000625FC` |

七份 DLL 的 32 字节目标窗口完全一致，且每份 DLL 的 `.text` 中该窗口只出现一次。插件不使用 `AddressOfEntryPoint` 白名单；其它构建只要保留同一段机器码也会自动命中。open.mp 的 `omp-client.dll` 会加载兼容的 `samp.dll`，因此也按实际加载的这份 DLL 是否有该窗口判断。64 位游戏不适用。

## 测试与工具

- `ctest` 跑 `tests/unit_tests.cpp`：PE32 内存映像、唯一原文命中、`0xEB` 识别、`0x74` 往返恢复、重复命中拒绝、非可执行节不参与、错误 Machine/OptionalHeader/PE 偏移拒绝等。这些是目标扫描的单元测试；vtable 过滤通过上面的 Launcher 实机测试验证。
- 早期曾用独立的 `smoke_tests.cpp` 做 DLL 模块级测试并在 ModLoader 0.3.7 下读取 `0xEB`；该全局分支做法已被逐文件过滤取代，旧冒烟测试不再保留。
- `tools/inspect_saa.py` 是纯 Python 3 的离线审计工具，用来复现 28 个条目、名称、大小、哈希并与磁盘文件比较；不参与 ASI 构建或运行。

本地构建需要 Windows x86 MSVC、Windows SDK 和 CMake；CI 使用 `windows-latest` 和 `workflow_dispatch`，动作依赖是 `actions/checkout@v7`、`actions/upload-artifact@v7`。Actions 下载的 `SaaPatcher-win32.zip` 只包含一个 `SaaPatcher.asi`。
