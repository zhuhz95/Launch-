# ROS2 Humble Launch 事件联动作业

> 依据：《Launch作业.pdf》（4 页任务书）＋《关于 monitor 节点与 chain 事件链的补充说明》。
> **凡与任务书冲突处，以补充说明为准**；本文第 0、2 节逐条说明补充要求是怎么落实的。
>
> 环境：Ubuntu 22.04 + ROS 2 Humble，已用 `colcon build` 编译并在 WSL2 里**实跑**过 4.1/4.2 与全部进阶、挑战项。

---

## 0. 补充说明落实情况（先看这张表）

| 补充说明的要求 | 本仓库的做法 | 代码位置 |
| --- | --- | --- |
| monitor 必须能自行退出，并在 README 说明选了哪种条件 | **只实现 (1)：运行满 15 秒自动退出**；没有消息计数类的退出条件，消息只追加写入文件（理由见 §2.1） | `demo_monitor/src/monitor.cpp` |
| “关闭 listener”三选一（A/B/C）并说明 | **选方案 A**：listener 计数到 10 条、且 talker 停止发布 1 秒后**自己退出**；launch 侧不发 pkill、不自定义事件 | `demo_nodes_cpp/src/listener.cpp`、`chain.launch.py` |
| chain 中 monitor_log.txt 可能为空，验收第 4 条改到 basic/单独 launch | chain 里只验证 monitor 的启动/关闭日志与事件链；写文件验收放在 `basic.launch.py use_monitor:=true` | `basic.launch.py`、§4.1 |
| monitor 捕获 SIGINT 后要**真的退出**，否则 OnProcessExit 永不触发 | 自定义 `sigaction` 只置标志位，主循环打印关闭日志 → `rclcpp::shutdown()` → `return 0` | `demo_monitor/src/monitor.cpp` §2.3 |

---

## 1. 目录结构

```
launch_task_ws/
├── src/
│   ├── demo_nodes_cpp/                 # ament_cmake + rclcpp：talker、listener
│   │   ├── CMakeLists.txt
│   │   ├── package.xml
│   │   └── src/{talker.cpp, listener.cpp}
│   ├── demo_monitor/                   # ament_cmake + rclcpp：monitor
│   │   ├── CMakeLists.txt
│   │   ├── package.xml
│   │   └── src/monitor.cpp
│   └── demo_bringup/                   # 纯 launch 包（无节点代码）
│       ├── CMakeLists.txt
│       ├── package.xml
│       └── launch/
│           ├── basic.launch.py             # 必做 1
│           ├── chain.launch.py             # 必做 2（核心）
│           ├── basic_namespaced.launch.py  # 进阶 4：GroupAction + PushRosNamespace
│           └── bringup_all.launch.py       # 挑战 6：IncludeLaunchDescription
├── docs/
│   └── screenshots/                    # 验收截图 8 张（见 §8）
├── .gitignore                          # 忽略 build/install/log、运行时 monitor_log.txt 等
└── README.md
```

三个包都放在同一个工作空间 `~/launch_task_ws/src` 下；`demo_bringup/package.xml` 中对前两个包写了 `exec_depend`。

---

## 2. 设计说明（补充说明逐条解释）

### 2.1 monitor 的退出条件：**只有一条——运行满 15 秒自动退出**

`monitor.cpp` 里唯一的退出判断就是运行时长（`lifetime_sec`，默认 15 秒），没有任何基于消息计数的退出路径：

| 参数 | 默认值 | 含义 |
| --- | --- | --- |
| `lifetime_sec` | `15.0` | 运行满 15 秒 → 打印关闭日志 → `rclcpp::shutdown()` → `return 0` |

收到的消息只做一件事：追加写入 `monitor_log.txt`，**不参与退出判断**——收到多少条都会继续跑到 15 秒。

**为什么必须是超时**：事件链里 monitor 是在 talker（甚至 listener）都退出**之后**才被启动的，此时 `chatter`
上已经没有发布者，monitor 一条消息都收不到。只有“到点自己退出”才能让 `OnProcessExit(monitor)` 触发，
`EmitEvent(Shutdown())` 才能收尾；如果把退出条件挂在消息条数上，事件链会永远挂着——这正是补充说明第 3 条
在提醒的时序问题。

验收第 4 条（证明 monitor 确实收到了消息）这样验证：`basic.launch.py` 里 talker 与 monitor 同时启动，
monitor 会收到全部 10 条消息并落盘，然后**仍在第 15 秒因超时退出**——一次跑通“收到消息”和“超时自动退出”
两件事。

想快速看完整个链：`ros2 launch demo_bringup chain.launch.py monitor_lifetime:=5.0`。

### 2.2 “关闭 listener”：**方案 A（listener 自己退出）**

ROS2 launch 没有“关闭单个 Node action”的 API——`Node` 本质上是 `ExecuteProcess`，launch 只能给它发信号。
补充说明给出三种做法，本作业选 **A**：

* listener 自己维护 `count_` 与 `last_msg_time_`，判定条件：
  1. **正常路径**：`count_ >= 10`（与 talker 发满的条数一致）**且**距最后一条消息已静默 `exit_delay_sec`（默认 1 秒）
     → 打印退出日志 → `return 0`；
  2. 兜底 1：已收到消息但发布者中途消失（静默 5 秒）→ 退出；
  3. 兜底 2：启动 15 秒一条消息都没收到 → 退出。
* 三条路径都会打印“`[listener] ... 主动退出, exit code 0`”，所以 `OnProcessExit(listener)` 100% 会触发。
* 因为是 listener 自己退出，`chain.launch.py` 里**不需要** `ExecuteProcess(cmd=['pkill','-INT','listener'])`
  这种 workaround，也**不需要**自定义事件。任务书里写的“关闭 listener 进程”在方案 A 下等价于
  “talker 退出 → 打印日志 → listener 按自身逻辑退出”，语义一致。
* 额外好处：listener 比 talker 晚约 1 秒退出，终端顺序正好是任务书要求的样子——
  “talker 自动退出 → 打印日志、listener 被关闭 → monitor 启动 → …”。

### 2.3 SIGINT：打印日志后**主动退出**

```text
rclcpp::init()                       // rclcpp 会装默认 SIGINT 处理器
  ↓ 这里用 sigaction 覆盖成自己的处理器
handler(SIGINT) → 只做 g_signal = signum（signal handler 里不能调 RCLCPP_INFO / malloc）
  ↓
主循环 while (rclcpp::ok()) { spin_some(50ms); if (should_stop()) break; }
  ↓
should_stop() 看到 g_signal==SIGINT → 打印 "[monitor] ... shutting down gracefully"
  ↓
rclcpp::shutdown(); return 0;        // 进程真的结束 → launch 收到 OnProcessExit(monitor)
```

如果只在 handler 里 `printf` 而不退出，进程会一直挂着，`OnProcessExit` 不触发，事件链就停在最后一步——
补充说明第 4 条说的就是这个坑。SIGTERM 用同一套逻辑处理（launch 升级信号时也能优雅收尾）。

---

## 3. 编译

```bash
mkdir -p ~/launch_task_ws/src
# 把本仓库的 src/ 下三个包拷进去
cd ~/launch_task_ws
source /opt/ros/humble/setup.bash
colcon build --symlink-install --allow-overriding demo_nodes_cpp
source install/setup.bash
```

两个含 C++ 代码的包（`demo_nodes_cpp`、`demo_monitor`）都开了 `-Wall -Wextra -Wpedantic`，编译过程无警告；
`demo_bringup` 是纯 launch 包，没有源码要编译。

> **关于 `--allow-overriding demo_nodes_cpp`**：作业要求包名就叫 `demo_nodes_cpp`，而系统里已装了官方的
> `ros-humble-demo-nodes-cpp`，工作空间的同名包会覆盖它。不加这个参数时 colcon 会打印一段
> “Some selected packages are already built in one or more underlay workspaces … `--allow-overriding`” 的
> 提示（这是**包名重叠**的提醒，不是代码警告）；显式加上该参数表示已知情并接受覆盖。
> 用 `ros2 pkg prefix demo_nodes_cpp` 可确认指向 `~/launch_task_ws/install/...`。

---

## 4. 运行与验收

### 4.1 验收第 4 条：monitor 写文件（basic.launch.py）

```bash
cd ~/launch_task_ws
rm -f monitor_log.txt                      # 追加写入，先清空方便截图
ros2 launch demo_bringup basic.launch.py use_monitor:=true
cat monitor_log.txt
```

预期（整个过程约 15 秒）：

* talker 每 1 秒打印 `publish #1..10`，listener 打印 `I heard: "hello 0..9"`，第 11 秒左右退出；
* monitor 打印 `[monitor] STARTED, pid=...`，逐条收到 `hello 0..9`（10 条）并落盘；
* monitor **不因收到消息而退出**，而是在第 15 秒打印
  `已运行满 15 秒（方案 (1)：超时自动退出）, shutting down gracefully` 后 exit 0；
* `monitor_log.txt` 内容形如：

```text
hello 0
hello 1
...
hello 9
```

想缩短这一步：`ros2 launch demo_bringup basic.launch.py use_monitor:=true monitor_lifetime:=5.0`
（monitor 5 秒退出，此时只会写到 `hello 0..3` 左右）。

不带 `use_monitor:=true` 时，basic 就只是任务书要求的 talker + listener（默认不启动 monitor，约 11 秒结束）。

### 4.2 核心验收：chain.launch.py 全自动跑完

```bash
ros2 launch demo_bringup chain.launch.py
# 想快点看完：ros2 launch demo_bringup chain.launch.py monitor_lifetime:=5.0
```

**中途不要按 Ctrl+C**，终端应依次出现（实测约 26–27 秒后 launch 自行退出，exit code 0）。
下面为便于阅读，省略了各节点日志行前的 `[节点名] [INFO] [时间戳]` 前缀：

```text
[talker-1]   ========== [talker] started, pid=..., 周期 1.00s, 发满 10 条后自动退出 ==========
[listener-2] ========== [listener] started, pid=... (方案A: 收满 10 条且静默 1.0s 后自行退出) ==========
[talker-1]   [talker] publish #1: "hello 0"
[listener-2] [listener] I heard: "hello 0" (1/10)
...
[talker-1]   ========== [talker] 已发满 10 条消息, 主动退出, exit code 0 ==========
[INFO] [talker-1]: process has finished cleanly [pid ...]
[INFO] [launch.user]: [chain] >>> talker 已退出（发满 10 条后自行 shutdown，exit code 0）
[INFO] [launch.user]: [chain] >>> 方案 A：listener 由自身计数逻辑退出，launch 不强制关闭（不使用 pkill）
[listener-2] ========== [listener] 已接收 10 条消息且发布者已停止发布（方案A：计数到上限后自行退出）, 主动退出, exit code 0 ==========
[INFO] [listener-2]: process has finished cleanly [pid ...]
[INFO] [launch.user]: [chain] >>> listener 已退出，事件链进入下一环
[INFO] [monitor-3]: process started with pid [...]
[INFO] [launch.user]: [chain] >>> monitor 已被 OnProcessExit(listener) 事件触发启动
[monitor-3]  ==================== [monitor] STARTED, pid=... ====================
...
[monitor-3]  ==================== [monitor] 已运行满 15 秒（方案 (1)：超时自动退出）, shutting down gracefully ====================
[INFO] [monitor-3]: process has finished cleanly [pid ...]
[INFO] [launch.user]: [chain] >>> monitor 已退出，触发 EmitEvent(Shutdown())，整个 launch 自动结束
# 终端回到提示符，echo $? == 0
```

时序（默认参数）：

| 时刻 | 事件 |
| --- | --- |
| t≈0.0s | launch 启动 talker、listener |
| t≈0–9s | talker 每 1s 发 `hello 0..9`，listener 逐条打印 |
| t≈10.0s | talker 发满 10 条，0.3s 后退出码 0 → `OnProcessExit(talker)` 打印日志 |
| t≈11.0s | listener 已收满 10 条且静默 1s，自行退出码 0 → `OnProcessExit(listener)` 启动 monitor |
| t≈11.x s | `OnProcessStart(monitor)` 打印“被事件触发启动”；monitor 打印 STARTED |
| t≈26.4s | monitor 满 15 秒 → 打印关闭日志 → `OnProcessExit(monitor)` → `EmitEvent(Shutdown())` |
| t≈26.5s | launch 自动结束（无需 Ctrl+C） |

> chain 里 `monitor_log.txt` 可能是空的/不会新增内容，这是**预期行为**（monitor 启动时已无发布者），
> 补充说明第 3 条已把写文件验收移到 §4.1。

---

## 5. 进阶任务（选做，已实现）

| 任务 | 做法 | 运行 |
| --- | --- | --- |
| 3. TimerAction 延时 3 秒启动 monitor | `chain.launch.py` 的 `monitor_delay` 参数（默认 0.0，`TimerAction(period=monitor_delay)` 包住 monitor） | `ros2 launch demo_bringup chain.launch.py monitor_delay:=3.0` |
| 4. GroupAction 放进命名空间 `demo` | `basic_namespaced.launch.py`：`GroupAction(actions=[PushRosNamespace('demo'), talker, listener], scoped=True)`（Humble 的 `GroupAction` 不接受 `namespace=` 关键字，要用 `PushRosNamespace`） | `ros2 launch demo_bringup basic_namespaced.launch.py`，另开终端 `ros2 node list`（应见 `/demo/talker`、`/demo/listener`）、`ros2 topic list`（应见 `/demo/chatter`） |
| 5. `use_logger` 布尔参数 + IfCondition | `chain.launch.py` 的 `use_logger`（默认 true）；false 时 monitor 不启动，由 `UnlessCondition` 分支直接 `EmitEvent(Shutdown())` 收尾，避免卡死 | `ros2 launch demo_bringup chain.launch.py use_logger:=true` / `:=false` 对比 |

`use_logger:=false` 的现象：talker/listener 照常跑完，listener 退出后打印
“`use_logger:=false，跳过 monitor，直接结束 launch`”，launch 在约 12 秒时结束，终端里没有 `[monitor]` 日志。

---

## 6. 挑战任务（加分项）

### 6.1 IncludeLaunchDescription 复用 basic.launch.py

`bringup_all.launch.py` 用 `IncludeLaunchDescription` + `PythonLaunchDescriptionSource` 把
`basic.launch.py` 作为子 launch 引入，并把 `topic` / 节点名等通过 `launch_arguments` 下发，
本身不重复写任何节点定义：

```bash
ros2 launch demo_bringup bringup_all.launch.py
ros2 launch demo_bringup bringup_all.launch.py topic:=chat_include
```

### 6.2 调研：launch 事件机制 vs `ros2 lifecycle`（生命周期节点）

launch 的事件机制是**进程外、旁观式**的管理：`OnProcessStart` / `OnProcessExit` 只能观察“进程起来了 / 进程没了”
这种粗粒度事实，配合 `EmitEvent`、`Shutdown`、`TimerAction` 等动作去做“启动谁、关掉谁、整场收工”的编排；
它不需要节点配合，也无法知道节点内部处于什么状态，更没法让节点“先停发布、再释放资源、再退出”地分阶段降级。
而生命周期节点（`ros2 lifecycle` / `nav2` 的 managed node）是**进程内、主动式**的状态机：节点自己实现
`on_configure / on_activate / on_deactivate / on_cleanup / on_shutdown` 回调，外部通过 `change_state` 服务
或 `ros2 lifecycle set` 驱动它在 `unconfigured → inactive → active → finalized` 之间迁移，并且可以随时
`get_state` 查询当前状态。简言之：**launch 事件管“进程的生与死”**（粗粒度、跨进程、无需节点配合），
**lifecycle 管“节点内部资源的启停与状态”**（细粒度、需节点实现、可查询可回滚）；实践中二者常配合使用——
用 launch 编排进程，用 lifecycle 管理需要优雅启停的复杂节点。

---

## 7. 常见问题

| 现象 | 原因 / 处理 |
| --- | --- |
| chain 里 `monitor_log.txt` 是空的 | 预期行为：monitor 启动时 talker 已退出，topic 无发布者。写文件验收见 §4.1 |
| basic 里 monitor 为什么要跑满 15 秒 | 它唯一的退出条件就是超时（补充说明的方案 (1)）；加 `monitor_lifetime:=5.0` 可以更快结束 |
| chain 一直不结束 | 检查 monitor 是否被 SIGKILL（`kill -9` 不发信号处理）；或启动时设了 `monitor_lifetime` 过大 |
| listener 没退出、monitor 不启动 | 确认 `exit_delay_sec` / `idle_timeout_sec` 没被改得过大；`ros2 param get /listener count_` 看不到私有变量，直接看日志里的 `(n/10)` |
| `[monitor]` 日志里出现 “无法打开日志文件” | `log_file` 用了不可写路径；改成绝对路径或 `~/monitor_log.txt` |
| 想确认 monitor 的 SIGINT 处理 | `ros2 run demo_monitor monitor` 后按 Ctrl+C，应看到 `捕获到 SIGINT（Ctrl+C 或 launch 的 Shutdown）, shutting down gracefully` 且进程立即返回（exit 0） |

---

## 8. 运行截图（验收证据，已生成）

全部截图为 **Windows Terminal + WSL2 Ubuntu 22.04 的真实终端画面**（不是拼接或伪造的输出），
存放在 `docs/screenshots/`，共 8 张：

| # | 文件 | 内容 | 对应验收项 |
| --- | --- | --- | --- |
| 1 | [`01-colcon-build.png`](docs/screenshots/01-colcon-build.png) | `colcon build` 三个包 `Finished`，`Summary: 3 packages finished`，退出码 0 | 验收 1 |
| 2 | [`02-basic-with-monitor.png`](docs/screenshots/02-basic-with-monitor.png) | `basic.launch.py use_monitor:=true` 全流程：monitor 收 10 条 → 第 15s 超时退出 | 验收 2、4 |
| 3 | [`03-monitor-log.png`](docs/screenshots/03-monitor-log.png) | `cat monitor_log.txt`（hello 0…9）+ `wc -l` = 10 | 验收 4 |
| 4 | [`04-chain.png`](docs/screenshots/04-chain.png) | `chain.launch.py` 全自动事件链，末行 `launch 退出码: 0`（全程无 Ctrl+C） | 验收 2、3 |
| 5 | [`05-advanced-delay3s.png`](docs/screenshots/05-advanced-delay3s.png) | `monitor_delay:=3.0`：listener 退出 → 3.1s 后 monitor 启动 | 进阶 3 |
| 6 | [`06-advanced-use-logger-false.png`](docs/screenshots/06-advanced-use-logger-false.png) | `use_logger:=false`：没有 `[monitor]` 日志，直接 Shutdown | 进阶 5 |
| 7 | [`07-advanced-namespace.png`](docs/screenshots/07-advanced-namespace.png) | `ros2 node list` → `/demo/talker`、`/demo/listener`；`ros2 topic list` → `/demo/chatter` | 进阶 4 |
| 8 | [`08-challenge-include.png`](docs/screenshots/08-challenge-include.png) | `bringup_all.launch.py` 复用 basic.launch.py + monitor | 挑战 6 |

### 8.1 关键截图

**① 编译通过**

![colcon build](docs/screenshots/01-colcon-build.png)

**② 事件链全流程（核心）**

![chain](docs/screenshots/04-chain.png)

**③ monitor_log.txt 证明收到消息**

![monitor_log](docs/screenshots/03-monitor-log.png)

**④ basic + monitor（15 秒超时退出）**

![basic](docs/screenshots/02-basic-with-monitor.png)

其余 4 张（进阶/挑战）见上表链接。提交时把 `docs/screenshots/` 一起带上即可，无需再重新截图。
