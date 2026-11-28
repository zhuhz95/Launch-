"""事件链 launch（核心任务）。

联动逻辑：
    talker 发满 10 条后自行退出
        --OnProcessExit(talker)--> 打印日志；listener 按【方案 A】依靠自身计数逻辑退出
        --OnProcessExit(listener)--> 启动 monitor（可选 TimerAction 延时）
        --OnProcessExit(monitor)--> 打印日志 + EmitEvent(Shutdown())，整个 launch 优雅结束

关于“关闭 listener”：ROS2 launch 没有直接关闭单个 Node action 的 API，
本作业按补充说明选择【方案 A】——listener 自己计数到 10 条、并在 talker 停止发布后退出，
所以这里不需要 pkill / ExecuteProcess 之类的 workaround（详见 README）。

示例：
  ros2 launch demo_bringup chain.launch.py
  ros2 launch demo_bringup chain.launch.py monitor_delay:=3.0          # 进阶任务 3：延时 3 秒
  ros2 launch demo_bringup chain.launch.py use_logger:=false           # 进阶任务 5：不启动 monitor
  ros2 launch demo_bringup chain.launch.py monitor_lifetime:=5.0       # 想快点看完整个事件链
"""

from launch import LaunchDescription
from launch.actions import (
    DeclareLaunchArgument,
    EmitEvent,
    LogInfo,
    RegisterEventHandler,
    TimerAction,
)
from launch.conditions import IfCondition, UnlessCondition
from launch.event_handlers import OnProcessExit, OnProcessStart
from launch.events import Shutdown
from launch.substitutions import LaunchConfiguration
from launch_ros.actions import Node


def generate_launch_description():
    topic = LaunchConfiguration('topic')
    talker_name = LaunchConfiguration('talker_name')
    listener_name = LaunchConfiguration('listener_name')
    use_logger = LaunchConfiguration('use_logger')
    monitor_delay = LaunchConfiguration('monitor_delay')

    declared_arguments = [
        DeclareLaunchArgument(
            'topic', default_value='chatter',
            description='话题名（重映射目标）'),
        DeclareLaunchArgument(
            'talker_name', default_value='talker', description='talker 节点名'),
        DeclareLaunchArgument(
            'listener_name', default_value='listener', description='listener 节点名'),
        DeclareLaunchArgument(
            'use_logger', default_value='true',
            description='进阶任务 5：是否在事件链中启动 monitor（true/false）'),
        DeclareLaunchArgument(
            'monitor_delay', default_value='0.0',
            description='进阶任务 3：listener 退出后延时多少秒再启动 monitor，可试 3.0'),
        DeclareLaunchArgument(
            'monitor_lifetime', default_value='15.0',
            description='monitor 最长运行秒数（方案 (1)：满 15 秒自动退出）'),
        DeclareLaunchArgument(
            'monitor_log', default_value='monitor_log.txt',
            description='monitor 追加写入的文件路径（相对路径以当前工作目录为准）'),
    ]

    talker = Node(
        package='demo_nodes_cpp',
        executable='talker',
        name=talker_name,
        output='screen',
        emulate_tty=True,
        parameters=[{'max_count': 10, 'period_sec': 1.0}],
        remappings=[('chatter', topic)],
    )

    listener = Node(
        package='demo_nodes_cpp',
        executable='listener',
        name=listener_name,
        output='screen',
        emulate_tty=True,
        parameters=[{
            'max_count': 10,
            'exit_delay_sec': 1.0,
            'idle_timeout_sec': 5.0,
            'startup_timeout_sec': 15.0,
        }],
        remappings=[('chatter', topic)],
    )

    # 注意：monitor 不能同时出现在 LaunchDescription 顶层——否则它会在 launch 一开始就被执行，
    # 等到 TimerAction 再去执行同一个 Action 实例时 launch 会报 “executed more than once”。
    # 所以 monitor 只在 TimerAction 里被“首次访问”，事件处理器则通过对象引用监听它。
    monitor = Node(
        package='demo_monitor',
        executable='monitor',
        name='monitor',
        output='screen',
        emulate_tty=True,
        condition=IfCondition(use_logger),
        parameters=[{
            'lifetime_sec': LaunchConfiguration('monitor_lifetime'),
            'log_file': LaunchConfiguration('monitor_log'),
        }],
        remappings=[('chatter', topic)],
    )

    # 1) talker 退出：打印日志（方案 A 下 listener 由自己退出，launch 侧只做说明）
    on_talker_exit = RegisterEventHandler(
        OnProcessExit(
            target_action=talker,
            on_exit=[
                LogInfo(msg='[chain] >>> talker 已退出（发满 10 条后自行 shutdown，exit code 0）'),
                LogInfo(msg='[chain] >>> 方案 A：listener 由自身计数逻辑退出，launch 不强制关闭（不使用 pkill）'),
            ],
        )
    )

    # 2) listener 退出：启动 monitor（可用 monitor_delay 延时，对应进阶任务 3）
    on_listener_exit = RegisterEventHandler(
        OnProcessExit(
            target_action=listener,
            on_exit=[
                LogInfo(msg='[chain] >>> listener 已退出，事件链进入下一环'),
                TimerAction(
                    period=monitor_delay,
                    actions=[monitor],
                    condition=IfCondition(use_logger),
                ),
                # use_logger:=false 时没有 monitor 再来触发 Shutdown，这里直接收尾
                TimerAction(
                    period=1.0,
                    actions=[
                        LogInfo(msg='[chain] >>> use_logger:=false，跳过 monitor，直接结束 launch'),
                        EmitEvent(event=Shutdown(reason='use_logger=false')),
                    ],
                    condition=UnlessCondition(use_logger),
                ),
            ],
        )
    )

    # 3) monitor 启动：说明它是被事件触发启动的（OnProcessStart 同样是事件机制的用法）
    on_monitor_start = RegisterEventHandler(
        OnProcessStart(
            target_action=monitor,
            on_start=[
                LogInfo(msg='[chain] >>> monitor 已被 OnProcessExit(listener) 事件触发启动'),
            ],
        )
    )

    # 4) monitor 退出：触发 Shutdown()，整个 launch 无需 Ctrl+C 即结束
    on_monitor_exit = RegisterEventHandler(
        OnProcessExit(
            target_action=monitor,
            on_exit=[
                LogInfo(msg='[chain] >>> monitor 已退出，触发 EmitEvent(Shutdown())，整个 launch 自动结束'),
                EmitEvent(event=Shutdown(reason='事件链完成: talker -> listener -> monitor')),
            ],
        )
    )

    return LaunchDescription([
        *declared_arguments,
        talker,
        listener,
        on_talker_exit,
        on_listener_exit,
        on_monitor_start,
        on_monitor_exit,
    ])
