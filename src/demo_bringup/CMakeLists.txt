cmake_minimum_required(VERSION 3.8)
project(demo_bringup)

find_package(ament_cmake REQUIRED)

# 纯 launch 包：不放任何节点代码，只安装 launch/ 目录
install(DIRECTORY launch
  DESTINATION share/${PROJECT_NAME}
)

ament_package()
