# SaaPatcher

[English](README.md) | **简体中文**

一个很小的 32 位 ASI 插件：**按文件名决定哪些文件绕过 SA-MP 自带的 `samp.saa` 覆盖层，改读磁盘或 ModLoader 的文件。**

默认只启用 **10 个与单机内容相同** 的条目；其余 **16 个与单机内容不同** 的条目（`gta.dat`、`default.dat`、`LAn2.ide` 等）默认继续走 `samp.saa`，避免把整套 SA-MP 数据换成单机数据导致的不兼容。对默认启用的 `handling.cfg` 等文件，ModLoader 的模组文件和合并缓存可以正常生效。

这类需求过去通常被称为“联机数据补丁”。社区里还有 CustomSAA2、OpenSaa 等项目；本项目的实现和它们不同：不替换 SAA 文件，而是通过 `SaaPatcher.ini` 的配置项，对受支持的 26 个文件名逐个决定是绕过 SAA 读磁盘，还是继续读 SAA。

## 为什么需要 SaaPatcher

SA-MP 官方引入 `samp.saa`（San Andreas Archive）的一个核心目的，是反作弊和保证联机数据一致：车辆性能、武器参数以及核心地图配置等原本都能由玩家直接修改本地文件。在联机环境中，这既可能带来不公平的优势，也容易让客户端与服务端使用的数据不一致。把 `handling.cfg`、`weapon.dat`、`gta.dat` 等文件收进 `samp.saa` 并优先读取，就能覆盖玩家磁盘上的同名文件，减少这类本地篡改的影响。

因此，想在 SA-MP 中用 `handling.cfg` 调漂移参数、改武器参数或替换地图配置，通常就需要“联机数据补丁”这类工具，在客户端运行时对指定文件放开 SAA 覆盖。SaaPatcher 做的就是这件事，但它只按 `SaaPatcher.ini` 中配置的受支持文件名逐个放行，而不是把整套 SAA 数据源直接替换掉。

## 快速上手

你需要：

- 32 位 x86 的 GTA:SA 1.0 和 SA-MP（0.3.7 R1 / R2 / R3 / R3-1 / R4 / R5、0.3.DL）。

安装：

1. 把 `SaaPatcher.asi` 放到 ASI Loader 会加载的位置。
   - 用 ModLoader 0.3.7 时，推荐 `modloader\SaaPatcher\SaaPatcher.asi`（由它的 `std.asi` 加载）。
   - 用其它 Loader 时按该 Loader 的规则放（常见是游戏根目录）。
2. 启动游戏。插件会在 ASI 同目录创建默认的 `SaaPatcher.ini`，也会在 `saa-patcher.log` 留日志。
3. 日志出现类似下面三行即加载成功：

   ```text
   SaaPatcher: ASI loaded; waiting for samp.dll
   SaaPatcher.ini created with defaults: 10 of 26 filenames bypass samp.saa, the rest stay on SAA
   samp.dll+0x62B7C: per-file archive filter installed; 10 of 26 filenames bypass SAA, remainder still read SAA
   ```

日志是追加的。修改只在进程内存里，重启游戏就失效；要取消，退出游戏并删除或改名 ASI 即可。插件会把自己固定到进程结束，不能热卸载。

## 配置 `SaaPatcher.ini`

配置和 ASI、日志放同一目录。首次加载时如果文件不存在，会自动生成；改完重启游戏生效。

```ini
[Files]
; 1 = 这个文件名绕过 samp.saa，读磁盘/ModLoader
; 0 = 这个文件名继续从 samp.saa 读
handling.cfg=1
...
gta.dat=0
...
```

默认值是：

```text
启用（1，与单机文件内容相同，10 个）：
melee.dat, carmods.dat, handling.cfg, object.dat, weapon.dat,
surface.dat, timecyc.dat, vehicles.ide, ped.dat, shopping.dat

禁用（0，仍走 samp.saa，与单机文件内容不同，16 个）：
stream.ini, tracks2.dat, tracks4.dat, vehicle.txd, props.ide, LAn2.ide,
script.img, peds.ide, default.ide, LAxref.ide, loadscs.txd, ar_stats.dat,
default.dat, LAw2.ide, main.scm, gta.dat
```

- 键名只认文件名、不区分大小写；其它文件名不在控制范围，仍按 SA-MP 原有行为处理。
- `1` 只跳过 SAA 的覆盖，并不会解包 SAA。对应磁盘文件缺失时真实 `CreateFileA` 会失败，不会回退到 SAA；请保留完整单机文件。`samp.saa` 本身仍不能删。
- 把 16 个「禁用」条目改成 `1` 是允许的，但那是原先全量绕过的行为，可能使客户端启动时崩溃。本机在 Open Multiplayer Launcher + 0.3.DL 下实测全量绕过在加载 `LAn2.IPL` 时崩在 `0x00534134`，所以默认不这样做。

## 配合 ModLoader 覆盖文件

对 `handling.cfg` 这类默认启用的文件，直接把模组放进 `modloader` 下**各自的子目录**，不必手动解包或合并，也不要直接覆盖根目录原文件：

```text
GTA San Andreas\
  modloader\
    SaaPatcher\
      SaaPatcher.asi
    HandlingA\
      handling.cfg
    HandlingB\
      handling.cfg
```

- **只有一个 `handling.cfg` 时，ModLoader 是整文件替换，不会把它和默认 `data\handling.cfg` 逐行合并。** 必须复制完整原版 `handling.cfg` 后再改对应行；只放改过的一行会丢掉其它车辆的定义，以及文件末尾的 `^` 车辆动画组定义，可能导致一下车就在 `CVehicleAnimGroup::ComputeAnimDoorOffsets`（`0x6E3DD8`）崩溃。
- 多个 `handling.cfg`：ModLoader 才会把默认文件和各个模组合并成缓存，例如 `%LOCALAPPDATA%\modloader\<id>\gta3.std.data\0\handling.cfg`。但**每一份自定义 `handling.cfg` 都必须包含完整的默认条目**：原版有、而任意一份自定义缺失的条目会被丢掉，所以“两份都只写一行 `ELEGY`”不行，也不能一份完整、一份只写一行。
- 如果两份完整文件都改了 `ELEGY`：两行相同则没问题；两行不同时，ModLoader 按“与默认值不同的值优先、相同权重看枚举顺序”的规则选值，不能当作可靠的先后覆盖。不要依赖两个文件同时改同一辆车的冲突写法。
- 非合并型文件由 ModLoader 自己的优先级决定。不要把 `handling.cfg` 直接放在 `modloader\handling.cfg`；ModLoader 要求它在某个模组子目录里。

### 只写改动的 handling 行

不想复制完整 `handling.cfg` 时，可以用 ModLoader 的 readme 行读取功能：

```text
GTA San Andreas\
  modloader\
    SaaPatcher\
      SaaPatcher.asi
      elegy.txt
```

- 文件名任意，不要求叫 `elegy.txt` 或 `readme.txt`；识别条件是扩展名为 `.txt`、文件不超过 60,000 字节，并且位于 `modloader` 下的某个模组子目录（不能直接放 `modloader` 根目录）。
- `.txt` 里只写改过的 `ELEGY ...` 整行（可以有多行）。ModLoader 0.3.7 会逐行尝试匹配支持的数据格式；识别为 handling 行后，以默认 `data\handling.cfg` 为基础把这行合并进去，其它条目仍读默认文件。
- 使用这种方式时，不要在同一模组子目录再放 `handling.cfg`；如果已经放了完整 `handling.cfg` 并想改用 `.txt`，先把该 `handling.cfg` 移走或改名。

**为什么不会绕过 ModLoader：** ModLoader 在 SA-MP 之前先改好要读取的路径（指向模组文件或合并缓存），SA-MP 的 `CreateFileA` 钩子拿到的已经是这个路径。对于配置为 `1` 的文件名，本插件让 SA-MP 命中真实磁盘读取，不会把路径改回默认路径。

检查 `modloader\modloader.log`：`handling.cfg` 应显示 `Loading custom vehicles handling "<模组文件或缓存路径>"`；若仍是 `default vehicles handling`，先检查目录是不是放错了，以及 ModLoader 是否被正常加载。

## SAA 与这 28 个槽位

SAA 是 SA-MP 自带的 SAA2 归档 `samp.saa`。SA-MP 处理 `CreateFileA` 时只取路径最后的文件名（忽略目录），转小写并算哈希：

- 命中时直接返回归档内的数据，不打开磁盘文件；ModLoader 的缓存路径也会被基名命中。
- 没命中才调用真实 `CreateFileA`。

这份 `samp.saa` 里有 26 个可按文件名命中的单机文件：16 个与单机内容不同、10 个相同。字段、哈希、大小及调用链见 [`docs/saa-reference.md`](docs/saa-reference.md)。

## 实现原理

SA-MP 在 `samp.dll` 中钩住 `CreateFileA`，查完 SAA 后：

```c
if (archive_index != 0xFFFFFFFF) {
    return open_from_saa(archive_index);   // 命中：用 SAA
}
return real_CreateFileA(name, ...);        // 未命中：读磁盘
```

当前实现**不改写这段分支的代码字节**。它仍在 `samp.dll` 可执行节里查找同一段 32 字节的唯一指令窗口，并从中定位 `g_pArchive` 指针；随后复制 `CArchiveFS` 的 vtable，把 `GetFileIndex(char*)` 槽（offset `0x0C`）换成插件里的过滤器：

- 配置为启用的基名：直接返回 `0xFFFFFFFF`，SA-MP 原有的「未命中」分支就会调用真实 `CreateFileA`。
- 其它名字：调用原来的 `GetFileIndex(char*)`，继续走 SAA。

过滤器只替换这个 `CArchiveFS` 对象的 vtable 指针（不是改共享的 `.rdata`）；代码和配置都在内存里，随进程结束消失。匹配不是唯一的 `samp.dll` 会被拒绝；如果发现别的组件已把分支改成全局 `0xEB`，插件不会覆盖它，因为这种全局跳跃无法再按文件名保留 SAA。

### 完整性计数修复（全版本）

SA-MP 0.3.7 及 0.3.DL 在启动时会通过 `CArchiveFS` 的读取分支，对 `handling.cfg`、`melee.dat`、`weapon.dat` 三个文件名做完整性比较（把文件名摘要与内置的 20 字节常量比对）。每命中一项，`CGame` 里的计数加一；三项都通过时为 3。**实测这 7 个客户端未装 SaaPatcher 时该计数最终都是 3。**

SaaPatcher 按文件 bypass 时，`HookGetFileIndex` 返回 `0xFFFFFFFF`，SA-MP 直接走磁盘 `CreateFileA` 分支，**原来那条会做完整性比较并加计数的 archive 分支被跳过**。默认 10 项配置下三个文件都被 bypass，计数于是停在 0 —— 和原版的 3 不一致。

在 R1/R2 上这个差异还会造成输入卡死：开火时（R1 中为 `0xA9E70`，读取开火控制块 `0xB73458+0x22`）代码发现计数不是 3，就调用 `100B2F70` 并进入 `.poop1` 段的混淆 VM，改写 GTA 的输入补丁（`0x541DF5`、`0x53F417`、`0x53F41F` 等），表现为松不开枪、WASD/视角失效。`.poop1` 只是 R1/R2 上这段惩罚逻辑的执行载体，并不是计数不足的根因。R3/R3-1/R4/R5/0.3.DL 没有 `.poop1`，实测计数为 0 时开火也不会锁输入，但它们仍会做同样的三个摘要比较并计数；为与未装插件的原版一致，这里同样补回被跳过的计数。

修复方式：`HookGetFileIndex` 在按配置返回 `0xFFFFFFFF` 之前，如果文件名是上述三个之一，就把被跳过的那次计数补回去。各客户端通过 `samp.dll` 的 PE `AddressOfEntryPoint` 区分：

| 版本 | EntryPoint RVA | CGame 全局 RVA | 计数偏移 |
|---|---:|---:|---:|
| 0.3.7-R1 | `0x31DF13` | `0x21A10C` | `+0x61` |
| 0.3.7-R2 | `0x3195DD` | `0x21A114` | `+0x55` |
| 0.3.7-R3 / R3-1 | `0xCC490` / `0xCC4D0` | `0x26E8F4` | `+0x55` |
| 0.3.7-R4 | `0xCBCB0` | `0x26EA24` | `+0x55` |
| 0.3.7-R5 | `0xCBC90` | `0x26EBAC` | `+0x55` |
| 0.3.DL | `0xFDB60` | `0x2ACA3C` | `+0x55` |

未知 EntryPoint 的 `samp.dll` 不会被写入。使用默认 10 项配置（三个文件都 bypass）时，修复后 7 个版本读到的计数都是 3；R1/R2 上用真实鼠标 `mouse_event` 开火验证补丁保持原始、不再卡死，R3 上也验证了修复后开火正常（弹药 83-17→83-16、补丁不变）。

## 构建

需要 Windows x86 MSVC、Windows SDK 和 CMake。运行时只依赖 `KERNEL32.dll`，静态链接 CRT，无第三方库。

```powershell
cmake -S . -B build -A Win32 -DBUILD_TESTING=ON
cmake --build build --config Release --parallel
ctest --test-dir build -C Release --output-on-failure
```

GitHub 手动构建：**Actions → Build SaaPatcher → Run workflow**，下载 **SaaPatcher-win32.zip**（只含 `SaaPatcher.asi`）。工作流只监听 `workflow_dispatch`，使用 `actions/checkout@v7`、`actions/upload-artifact@v7`。

## 许可

[MIT License](LICENSE)
