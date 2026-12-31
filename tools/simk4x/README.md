# SIMK4x 固件分析脚本

核对 `ca655018` 的定义时用的 Python 脚本，读 `my-definitions/` 里的 ROM 和 XDF，只看不改。

| 脚本 | 作用 |
| --- | --- |
| `dis.py 起 止` | 反汇编一段程序，例如 `python3 dis.py 22f26 22f4a` 是读主点火表的那几行 |
| `align.py 018 048` | 把两个版本的程序对起来，结果存成 `al-018-048.pkl` |
| `flow.py` | 列出每次查表前后的程序，写到 `flow.txt` |
| `flowt.py` | 在 `flow.txt` 里加上中文说明，写到 `flowt.txt` |
| `pv.py 地址…` | 按换算公式打印一张表，例如 `python3 pv.py A466` |
| `rng.py`、`grp.py`、`uses.py`、`bits.py`、`bits2.py` | 看某段程序、某张表、某个变量或某个标志位在哪里用到 |
| `rest.py`、`scal.py`、`texts.py`、`val.py` | 找没对上的表，核对换算、说明和数值 |

第一次用先生成 7 份版本对照，别的脚本要读它们：

```bash
for p in "018 019" "018 022" "018 048" "018 066" "019 048" "019 066" "048 066"; do python3 align.py $p; done
```

编号对应的版本：`018` 是 `ca655018`，`019` 是 `ca654019`，`022` 是 `ca655022`，`048` 是 `ca652048`，`066` 是 `ca660066`。
`*.tsv` 是自动找图（`src/ecu/Simk4xMaps.cpp`）找到的位置、尺寸和坐标轴，`maps.json` 是当时项目里的定义。
