"""基础 launch：同时启动 talker 与 listener。

* 通过 DeclareLaunchArgument 提供 topic / talker 节点名等参数；
* Node action 里用 LaunchConfiguration 读取参数，并用 remappings 把节点内部的 "chatter" 重映射成 topic；
* 额外提供 use_monitor（默认 false）：置 true 时会顺带启动 monitor，用来说明/验收
  “monitor 确实把消息写进了 monitor_log.txt”（对应补充说明第 3 条对验收第 4 条的修改）。

示例：
  ros2 launch demo_bringup basic.launch.py
  ros2 launch demo_bringup basic.launch.py topic:=my_chatter talker_name:=my_talker
  ros2 launch demo_bringup basic.launch.py use_monitor:=true monitor_log:=monitor_log.txt
"""

from launch import LaunchDescription
from launch.actions import DeclareLaunchArgument
from launch.conditions import IfCondition
from launch.substitutions import LaunchConfiguration
from launch_ros.actions import Node


def generate_launch_description():
    topic = LaunchConfiguration('topic')
    talker_name = LaunchConfiguration('talker_name')
    listener_name = LaunchConfiguration('listener_name')

    declared_arguments = [
        DeclareLaunchArgument(
            'topic', default_value='chatter',
            description='talker 发布、listener/monitor 订阅的话题名（重映射的目标）'),
        DeclareLaunchArgument(
            'talker_name', default_value='talker',
            description='talker 节点名'),
        DeclareLaunchArgument(
            'listener_name', default_value='listener',
            description='listener 节点名'),
        DeclareLaunchArgument(
            'use_monitor', default_value='false',
            description='是否额外启动 monitor（用于验收 monitor_log.txt 写文件功能）'),
        DeclareLaunchArgument(
            'monitor_log', default_value='monitor_log.txt',
            description='monitor 追加写入的文件路径（相对路径以当前工作目录为准）'),
        DeclareLaunchArgument(
            'monitor_lifetime', default_value='15.0',
            description='monitor 最长运行秒数（方案 (1)：超时自动退出）'),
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

    # 仅用于验收“monitor 写文件”：和 talker 同时启动，收消息写文件，运行满 lifetime（默认 15s）后自行退出
    # 想快点看完可以加 monitor_lifetime:=5.0
    monitor = Node(
        package='demo_monitor',
        executable='monitor',
        name='monitor',
        output='screen',
        emulate_tty=True,
        condition=IfCondition(LaunchConfiguration('use_monitor')),
        parameters=[{
            'lifetime_sec': LaunchConfiguration('monitor_lifetime'),
            'log_file': LaunchConfiguration('monitor_log'),
        }],
        remappings=[('chatter', topic)],
    )

    return LaunchDescription([
        *declared_arguments,
        talker,
        listener,
        monitor,
    ])
