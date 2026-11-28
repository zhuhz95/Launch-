"""挑战任务 6：用 IncludeLaunchDescription 把 basic.launch.py 作为子 launch 复用。

演示 launch 的“组合式设计”：总 launch 不重复写节点，只负责组织与参数下发。

运行：
  ros2 launch demo_bringup bringup_all.launch.py
  ros2 launch demo_bringup bringup_all.launch.py topic:=chat_include
"""

from launch import LaunchDescription
from launch.actions import DeclareLaunchArgument, IncludeLaunchDescription, LogInfo, TimerAction
from launch.launch_description_sources import PythonLaunchDescriptionSource
from launch.substitutions import LaunchConfiguration, PathJoinSubstitution
from launch_ros.substitutions import FindPackageShare


def generate_launch_description():
    basic_launch = IncludeLaunchDescription(
        PythonLaunchDescriptionSource([
            PathJoinSubstitution([
                FindPackageShare('demo_bringup'), 'launch', 'basic.launch.py',
            ]),
        ]),
        launch_arguments={
            'topic': LaunchConfiguration('topic'),
            'talker_name': 'talker_in_basic',
            'listener_name': 'listener_in_basic',
            'use_monitor': 'true',
            'monitor_lifetime': '15.0',
        }.items(),
    )

    return LaunchDescription([
        DeclareLaunchArgument(
            'topic', default_value='chatter',
            description='透传给子 launch 的话题名'),
        LogInfo(msg='[bringup_all] 通过 IncludeLaunchDescription 复用 basic.launch.py，并额外打开 monitor'),
        basic_launch,
        TimerAction(
            period=2.0,
            actions=[LogInfo(msg='[bringup_all] 子 launch 已在运行（2 秒延时日志，演示 launch 内部编排）')],
        ),
    ])
