# 我的定义文件

| 文件 | 内容 | 怎么用 |
| --- | --- | --- |
| `ca655018.rx14proj` | 项目：完整 ROM（原厂和当前）、映射图定义、改动记录 | 用 romHEX14 直接打开 |
| `library/*.rxdef` | 定义库条目，识别没有定义的 ROM 时用来比对 | 复制到本机定义库文件夹 |
| `xdf/ca655018.xdf` | `ca655018` 的 XDF 定义 | 导入 XDF |
| `xdf/ca655022.xdf` | OpenGK 的 `ca655022` 定义，参考用 | 导入 XDF |

本机定义库文件夹：

- macOS：`~/Library/Application Support/CT14/romHEX14/definitions/`
- 其他系统：应用数据目录下的 `definitions` 文件夹

这里是副本，软件不会自动同步。文件里记录的本机路径已去掉。
项目文件包含完整固件，仓库改为公开之前要先把它从提交历史里清掉。
