"""进阶任务 4：用 GroupAction 把 talker / listener 放进命名空间 demo。

验证：
  ros2 launch demo_bringup basic_namespaced.launch.py
  # 另开终端
  ros2 node list          # 应看到 /demo/talker、/demo/listener
  ros2 topic list         # 应看到 /demo/chatter
  ros2 topic echo /demo/chatter
"""

from launch import LaunchDescription
from launch.actions import DeclareLaunchArgument, GroupAction, LogInfo
from launch.substitutions import LaunchConfiguration
from launch_ros.actions import Node, PushRosNamespace


def generate_launch_description():
    topic = LaunchConfiguration('topic')

    talker = Node(
        package='demo_nodes_cpp',
        executable='talker',
        name='talker',
        output='screen',
        emulate_tty=True,
        parameters=[{'max_count': 10, 'period_sec': 1.0}],
        remappings=[('chatter', topic)],
    )

    listener = Node(
        package='demo_nodes_cpp',
        executable='listener',
        name='listener',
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

    # Humble 的 GroupAction 不接受 namespace 关键字，要用 PushROSNamespace 把命名空间压进 launch 上下文
    demo_group = GroupAction(
        actions=[
            PushRosNamespace('demo'),
            talker,
            listener,
        ],
        scoped=True,
    )

    return LaunchDescription([
        DeclareLaunchArgument(
            'topic', default_value='chatter',
            description='话题名（在命名空间 demo 下会解析为 /demo/<topic>）'),
        LogInfo(msg='[namespaced] 把 talker/listener 放进命名空间 demo，话题将解析为 /demo/...'),
        demo_group,
    ])
