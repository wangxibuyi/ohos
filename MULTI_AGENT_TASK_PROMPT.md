# MULTI_AGENT_TASK_PROMPT.md — 多 Agent 并行任务书（violet / OHOS）

> 用法：每个 agent 只粘贴「第 6 节 对应角色的提示词」+ 本文档路径。三个共享文件在 `D:\trae\hm\shared\`：
> `STATE.md`（当前状态）、`claims\`（任务认领，一任务一文件）、`device.lock\`（设备独占锁）。
> 所有 agent 开工前必读：本文档 → `shared\STATE.md` → `disp2\DISPLAY_EXPERIMENT_LOG.md` 最后一轮 → `release\HANDOFF_OHOS_VIOLET.md`。

---

## 1. 项目目标

在 Redmi Note 7 Pro（violet，SM6150，1080x2340，NT36672A/shenchao，单槽已解锁）上落地 **完整 OpenHarmony 5.0.3 系统 + 可用桌面**。
已达成：D039 内核（屏上日志面板 + 触摸 + panic 红屏 + 回归 ×3 + panic 自检）、D042 用户态桌面（desk v2 三页 + 触摸 + p83 开机自启，用户验收过）。
当前主线：M1 构建图形版标准系统（`system_arm64_default`，含 graphic_2d / window_manager / ace / settings）→ M2 violet 启动链与分区适配 → M3 显示输出（DSI 攻坚 或 splash fb 桥接）。

## 2. 当前状态快照（开工先核对，发现不一致以 STATE.md 为准）

| 项 | 值 |
|---|---|
| 设备 p76 | v88-d039，`boot-ohos-violet-v88-d039.img` sha256 `0732844674f180b6c9ec852c70ebc51273a506bd32ce3ca05f36523c69b54f22` md5 `40edfc151dfc1d7a24582f6d5c700dfe` |
| 设备 p83 | OHOS mini root，ext4 **ro**（262144KB，已用 93%），含 desk 自启服务 |
| 设备 /data | tmpfs（约 768MB，重启清空），实验文件放这里 |
| 设备 p85 / p86 | 3.5GB / 2GB，目前是 **stock Android** system/vendor；stock 镜像可恢复：`dump_img\stock\violet_images_9.5.23_20190523.0000.00_9.0_cn\images\{boot,system,vendor,dtbo,vbmeta,misc}.img` |
| 屏上现状 | `desk` v2 三页（HOME/LOG/SYS）开机自启；内核 console 已被 pause、fbcon 已解绑 |
| 触摸 | 内置 `nvt_nt36xxx` + D039 5s 晚初始化，`/dev/input/event0` 正常 |
| 主机 | WSL `Ubuntu-22.04`（默认发行版是 docker-desktop，**必须** `wsl -d Ubuntu-22.04`）；OHOS 树 `/root/ohos50/OpenHarmony-v5.0.3-Release/OpenHarmony` |
| M1 构建 | 后台运行中：job `pwsh-35a3f0eb80074527`，日志 `D:\trae\hm\tools\std_build.log`，产物目录 `out/arm64/packages/phone/images/` |
| 安全基线 | p76 保持 D039 可回滚；USB 用 `usbipd attach --wsl --busid 2-1` + `tools\d345_relink.sh` 恢复 |

## 3. 共享资源与冲突矩阵（硬规则）

**只有一台设备**，以下操作必须持有设备锁，且**同一时刻只能一个 agent**：
- 任何 `hdc` 命令（含 shell/file send/recv、tconn）
- `usbipd attach/detach`、`fastboot`、`d017_boot_v52.ps1`（RAM 启动）
- 刷 p76（`d318_selflash_safe.sh`）、改 p83（remount rw）、重启设备

**主机侧可并行**：OHOS 构建、源码阅读、文档、脚本编写、镜像解包分析。
**构建互斥**：同一时间只允许一个 OHOS `build.sh`（共用 `out/`）；新构建必须用独立 `--out` 或等当前结束。
**人工动作**：进 fastboot（长按 音量下+电源 ~10s）、看屏幕、确认红屏/桌面等，只能由用户做；agent 只能请求。

### 设备锁协议（`D:\trae\hm\shared\device.lock\`）
1. 取锁：`mkdir D:\trae\hm\shared\device.lock`（已存在=被占）→ 写 `owner.txt`（角色、任务ID、开始时间、预计分钟）→ 写 `heartbeat.txt`（每 5 分钟更新 epoch）。
2. 心跳超时 20 分钟视为失效：新 agent 写 `stolen.log` 后 `rm -rf` 锁目录再取锁，并在 `STATE.md` 记一笔。
3. 用完必须释放（`rm -rf` 锁目录），并在 `claims\<任务>.md` 写结果。
4. 取到锁后**第一步重连 hdc**：`usbipd attach --wsl --busid 2-1`（若未 attach）+ `tools\d345_relink.sh`；失败则见第 7 节。
5. 不允许在锁内做"顺手"的第二个任务；做完一项就释放。

### 任务认领（`D:\trae\hm\shared\claims\`）
- 认领 = 新建 `claims\<TASK-ID>-<role>.md`（独占创建），内容：目标、开始时间、计划、验收。
- 发现已存在同名/同 ID 文件 ⇒ 该任务已被认领，换任务或等。
- 完成 = 在文件末尾追加：结论、产物路径+sha256、证据（dmesg 行/命令输出/用户目视）、遗留。

## 4. 汇报格式（每轮结束必须）

```
STATUS: <done|blocked|partial>
TASK:   <T1..Tn> / <role>
ARTIFACTS: <路径> sha256=<...>
EVIDENCE: <关键命令输出行 / dmesg 行 / 用户确认原话>
BLOCKERS: <无 / 需要用户按键 / 需要设备锁 ...>
NEXT:   <下一步一句话>
```
任何"屏幕上看到了 X"的结论，必须引用用户原话；没有用户确认不得写成功。

## 5. 任务板

| ID | 角色 | 任务 | 依赖 | 验收 |
|---|---|---|---|---|
| T1 | HB | 跑完 M1 构建（`system_arm64_default`），确认 `out/arm64/packages/phone/images/{system.img,vendor.img,ramdisk.img}`，并验证 system.img 内含 `render_service`、`window_manager`/`wms`、`ace`、`settings` 相关产物；输出 size/sha256 与我方内核的兼容性判断 | 无 | 产物齐全 + 内容清单 |
| T2 | DOC | T1 完成后把 M1 记录写进 `disp2/DISPLAY_EXPERIMENT_LOG.md`（D043 条），并更新 `release/HANDOFF_OHOS_VIOLET.md` | T1 | 日志追加、文件大小变化 |
| T3 | DEV | desk v3：HOME 增加系统页（p76/内核版本/存储/服务数）、APPS 页列出 `/system/bin` 或进程、保持触摸手势无回归 | 设备锁 | 用户目视确认 + 无 panic |
| T4 | DSP | 设计 DSI 下一个"可区分实验"（从 HANDOFF §20.5 三选一），先写实验设计文档，不碰内核；等设备窗口再执行 | 文档 | 设计文档含预期证据/失败判据 |
| T5 | HB | M2 集成设计：violet 设备配置骨架（fstab/分区映射/init cfg/cmdline）、ramdisk 重打包与 `p85` 挂载方案；只写文档与脚本，不刷机 | 无 | 设计文档 + 可执行脚本草稿 |
| T6 | DOC | 初始化 `shared/STATE.md`、`shared/claims/`、`shared/device.lock` 说明；把本任务书索引进 HANDOFF | 无 | 文件存在且被引用 |

优先级：T1（进行中）> T2/T5 > T3 > T4 > T6。T3 与 T1 可并行（一个占设备、一个占主机）。

## 6. 各角色提示词（直接粘贴）

### 6.1 HOST-BUILD（HB，主机侧，不碰设备）
```
你是 HB（主机构建 agent）。先读 D:\trae\hm\doc\MULTI_AGENT_TASK_PROMPT.md、D:\trae\hm\shared\STATE.md。
职责：只用 WSL 主机资源做 OHOS 构建/产物分析，绝不执行 hdc/usbipd/fastboot。
当前任务：T1——后台构建 job pwsh-35a3f0eb80074527（system_arm64_default，日志 D:\trae\hm\tools\std_build.log，产物 out/arm64/packages/phone/images/）。
步骤：1) 用 job_output 读构建输出，失败就修（修前备份配置文件）；2) 成功后列出产物 size/sha256；3) 解包/检查 system.img 里 render_service、wms、ace、settings 是否齐；4) 写 D:\trae\hm\shared\claims\T1-HB.md 并汇报。
约束：一次只跑一个 build.sh；不要 --out 复用别家目录；PowerShell 没有 tail/head，过滤写进 .sh；WSL 默认发行版是 docker-desktop，必须 wsl -d Ubuntu-22.04。
```

### 6.2 DEVICE-RUNTIME（DEV，设备独占）
```
你是 DEV（设备运行时 agent）。先读 D:\trae\hm\doc\MULTI_AGENT_TASK_PROMPT.md、shared\STATE.md、disp2\DISPLAY_EXPERIMENT_LOG.md 最后一轮。
职责：持设备锁做 hdc/设备内变更（desk、自启、分区、p83 文件），保持 p76=D039 可回滚。
流程：1) 按第 3 节取锁；2) usbipd attach --wsl --busid 2-1 + wsl -d Ubuntu-22.04 bash /mnt/d/trae/hm/tools/d345_relink.sh；3) 做 T3（desk v3）；4) 装/验证/回滚；5) 释放锁并在 claims\T3-DEV.md 写结果。
约束：设备无 dd/awk/tr；/data 是 tmpfs；/ 是 ro（改前 remount rw、改后 remount ro）；触发类命令写 .sh；不要动 gadget 段；不要刷 p76；任何"看屏幕"必须问用户；操作前 job_list 清掉自家 stale job。
```

### 6.3 DISPLAY-DSI（DSP，显示攻坚）
```
你是 DSP（显示攻坚 agent）。先读 D:\trae\hm\doc\NEXT_PROMPT_OHOS_RUNTIME.md §19–20、D:\trae\ophm\HANDOFF.md 的 R351–R482 结论、disp2\DISPLAY_EXPERIMENT_LOG.md D035–D042。
职责：只做"有新的可区分运行态证据"的 DSI/面板实验；禁止无证据的推测性补丁；T4 阶段只写设计文档，不碰内核。
流程：1) 先交付实验设计文档（目的/变量/预期证据/失败判据/回滚）；2) 等设备锁和用户在场再执行；3) 执行时全程互斥，失败立刻回滚 p76。
约束：DSI 旧线已否证项见 §20.4 清单，不要重复；内核改动必须保留 .bak 与源码副本；任何新结论必须有 dmesg/寄存器快照/用户目视三者之一。
```

### 6.4 DOCS-REGRESSION（DOC，文档/回归）
```
你是 DOC（文档与回归 agent）。先读 doc\MULTI_AGENT_TASK_PROMPT.md、shared\STATE.md、release\HANDOFF_OHOS_VIOLET.md。
职责：T2/T6——写实验日志（D043）、维护 STATE.md/claims 索引、把新协议写进 HANDOFF；回归脚本只写不跑（跑需设备锁）。
流程：1) 追加日志用 python 以 UTF-8 二进制 append（避免 PowerShell 编码坑）；2) 更新 STATE.md 的"当前状态/进行中任务/最后更新"；3) 提交前核对 3 份主文档互相引用一致。
约束：不改内核源码、不刷机、不占设备锁（除只读 hdc 检查且锁空闲）；WSL 里路径用 /mnt/d/...；Python 里 Windows 路径必须 /mnt/d 形式。
```

## 7. 故障处理

- `tconn: [Fail]Connect failed`：先 `usbipd list` 看 2-1 是否 `1d6b:0104`；再 `usbipd detach/attach --busid 2-1`；再 `d345_relink.sh`。
- 设备不枚举（只有 `0000:0002 未知 USB 设备`）：内核挂了，需用户长按 电源 重启；进 fastboot 用 音量下+电源 ~10s。
- 刷机中断/失败：`d318_selflash_safe.sh` 会拒绝写 p76；重新取锁重试，最多 3 次。
- 屏幕无反应：先确认跑的是我们的内核（`cat /proc/version`）；再查 desk 进程与 vtcon bind；最后才怀疑驱动。

## 8. 禁止事项（违反=回滚+记录）

1. 不持锁碰 hdc/usbipd/fastboot；不让两个 agent 同时刷机。
2. 不把 p76 刷成未验证镜像；保留 v88-d039 回滚路径。
3. 不并行 `d017` RAM 启动与自刷。
4. 不在 printk/proc_write 路径整屏重绘（USB 会死）。
5. 不读 `/sys/kernel/debug/gpio`、不 `cat /cust/cust_variant`、不注入 `libfwmark_client.z.so`。
6. 不改 `/system/etc/init/` 里既有服务定义（只新增文件）；改前备份。
7. 不把"软件 marker/绿条"当作出图证据；出图结论必须有用户目视。
8. 不在 `/data` 外写临时文件（/ 是 ro）；不在设备上留 rw 挂载。
