# 我的定义文件

| 文件 | 内容 | 怎么用 |
| --- | --- | --- |
| `ca655018.rx14proj` | 项目：完整 ROM（原厂和当前）、映射图定义、改动记录 | 用 romHEX14 直接打开 |
| `tune/ca655018-合并版2.rx14proj` | 放炮调校，当前版本；改动记录和历史版本都在里面 | 用 romHEX14 直接打开 |
| `tune/ca655018-合并版2-第5版.bin` | 当前版本导出的完整 ROM，校验和已修正；开空调时松油门不再断油（之前改错了列），还没在车上试过 | 可刷写，只用于本车 |
| `tune/ca655018-合并版2-第4版.bin` | 第 4 版：点火比第 3 版更晚，松油门仍会断油 | 想退回时用 |
| `tune/ca655018-合并版2.bin` | 第 3 版，已上车：能放炮，声音偏小 | 想退回上一版时用 |
| `tune/ca655018-原厂.bin` | 原厂 ROM | 刷回原厂用 |
| `tune/C63-改法B-放炮1-风扇.bin` | 2011 年 C63（ME9.7）的参数区：放开节气门上限、松油门放炮第一版、风扇提前；校验和已修正，还没在车上试过 | 只用于本车，不要刷到别的车上 |
| `tune/C63-改法B-放炮1.bin` | 上一版：没有风扇提前，其余相同；还没在车上试过 | 同上 |
| `tune/C63-改法B.bin` | 再上一版：只放开节气门上限，没有放炮和风扇提前；还没在车上试过 | 同上 |
| `tune/C63-和原厂的差别.md` | 上面三个 bin 改了什么、依据、试车步骤，以及和奔驰原厂参数的对比 | 直接看 |
| `tune/旧版/` | 之前的三份放炮调校，已被合并版2 取代 | 只作参考 |
| `library/*.rxdef` | 定义库条目，识别没有定义的 ROM 时用来比对 | 复制到本机定义库文件夹 |
| `xdf/ca655018.xdf` | `ca655018` 的 XDF 定义 | 导入 XDF |
| `xdf/ca655022.xdf` | OpenGK 的 `ca655022` 定义，参考用 | 导入 XDF |
| `xdf/ca652048.xdf` | OpenGK 的 `ca652048` 定义，几百个映射图的原厂名和换算 | 在 `ca655018` 的项目里导入 XDF，选「搬移名称」 |
| `核对记录.md` | 520 条定义逐条的核对依据、改掉的错误、还没查清的 | 直接看 |
| `xdf/ca660066.xdf` | `ca660066` 的定义，核对用 | 同上 |
| `xdf/ca654019 code-derived.xdf` | 从程序里提取的 `ca654019` 定义，核对用 | 同上 |
| `xdf/ca654019 extended.xdf` | 从 `ca652048` 对照出来的 `ca654019` 定义，核对用 | 同上 |
| `xdf/宝马N20-MEVD17/` | 宝马 N20 的 16 个公开定义，每份对应哪个软件版本看里面的 `说明.md`；没在真实 bin 上核对过 | 导入 XDF |
| `rom/ca655022.bin` | OpenGK 的 `ca655022` 固件，对照用 | 不能刷写 |
| `rom/ca654019.bin` | `ca654019` 的标定区，程序区是空的，核对用 | 不能刷写 |
| `rom/ca654019-完整.bin`、`rom/ca652048.bin`、`rom/ca660066.bin` | 别的版本的固件，用来对照程序怎么读表 | 不能刷写 |

打开新 bin 时，软件会自动和本机定义库比对，弹窗确认后把定义加进项目：

- 软件版本相同（比如都是 `ca655018`）：520 条全部补上，其中 61 条的名字没有把握，备注里会标出来。
- 软件版本不同：按数据去找，只用名字有把握的定义，能找到多少算多少，没把握的位置不会自动勾选。

本机定义库文件夹：

- macOS：`~/Library/Application Support/CT14/romHEX14/definitions/`
- 其他系统：应用数据目录下的 `definitions` 文件夹

下载的文件来自：

- `ca652048.xdf`：[OpenGK-org/opengk-simk](https://github.com/OpenGK-org/opengk-simk) 的 `XDF/Delta-27/ca652048 2700.xdf`
- `ca652048.bin`、`ca654019-完整.bin`、`ca660066.bin`、`ca660066.xdf`：[OpenGK-org/opengk-simk](https://github.com/OpenGK-org/opengk-simk)
- `ca654019 code-derived.xdf`：[megawillbot/hyundai-tuning](https://github.com/megawillbot/hyundai-tuning)
- `ca654019 extended.xdf`、`ca654019.bin`：[megawillbot/hyundai-tuning](https://github.com/megawillbot/hyundai-tuning) 的 `defs/` 和 `backups/`
- `xdf/宝马N20-MEVD17/`：[dmacpro91/BMW-XDFs 的 18 号合并请求](https://github.com/dmacpro91/BMW-XDFs/pull/18)
- `ca655022.bin`、`ca655022.xdf`：[OpenGK-org/opengk-simk](https://github.com/OpenGK-org/opengk-simk)

这几份的许可证没有查到，版权归原作者，转用前请先看原项目。

`ca655018.rx14proj` 里由名称对照得来的映射图，说明里写着依据和版本。把握不到 60% 的打开时有黄色提示。

项目、定义库条目和 `ca655018.xdf` 里的定义已经修正过已知错误（名字、单位、换算、坐标轴）；`ca652048.xdf`、`ca655022.xdf` 和 `tune/旧版/` 是原样，
导入或打开以后用「项目 → 修正已知的定义错误」改过来。每张表的中文用途写在 `resources/maps_zh.tsv`，是推断出来的，不是原厂资料。
公开定义里没有的 130 张表写在 `resources/simk4x_ca655018.tsv`，用同一个菜单补进项目。

这里是副本，软件不会自动同步。文件里记录的本机路径已去掉。
项目文件和 bin 包含完整固件，仓库改为公开之前要先把它们从提交历史里清掉。
