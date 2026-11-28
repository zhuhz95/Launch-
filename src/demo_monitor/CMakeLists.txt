cmake_minimum_required(VERSION 3.8)
project(demo_monitor)

if(NOT CMAKE_CXX_STANDARD)
  set(CMAKE_CXX_STANDARD 17)
  set(CMAKE_CXX_STANDARD_REQUIRED ON)
endif()

if(CMAKE_COMPILER_IS_GNUCXX OR CMAKE_CXX_COMPILER_ID MATCHES "Clang")
  add_compile_options(-Wall -Wextra -Wpedantic)
endif()

find_package(ament_cmake REQUIRED)
find_package(rclcpp REQUIRED)
find_package(std_msgs REQUIRED)

add_executable(monitor src/monitor.cpp)
target_link_libraries(monitor rclcpp::rclcpp ${std_msgs_TARGETS})

install(TARGETS
  monitor
  DESTINATION lib/${PROJECT_NAME}
)

ament_package()
