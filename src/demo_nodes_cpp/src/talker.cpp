// talker 节点：以 1Hz 向 "chatter" 发布 "hello <计数>"，发满 max_count 条后自行退出（退出码 0）。
//
// 说明：
//   * 话题名固定写成 "chatter"，由 launch 文件用 remappings 重映射成 LaunchConfiguration 给出的 topic；
//   * 计数到上限后不再直接调用 rclcpp::shutdown()，而是置 finished_ 并留 0.3s 让 DDS 把最后一条消息发出去，
//     由 main 里的循环检测到后统一调用 rclcpp::shutdown() 并正常 return 0。这样既满足“发满10条自己退出进程、
//     退出码为0”，又避免在回调里 shutdown 造成的偶发异常/丢包。

#include <unistd.h>

#include <chrono>
#include <functional>
#include <memory>
#include <string>

#include "rclcpp/executors/single_threaded_executor.hpp"
#include "rclcpp/rclcpp.hpp"
#include "std_msgs/msg/string.hpp"

using namespace std::chrono_literals;

class Talker : public rclcpp::Node
{
public:
  Talker()
  : Node("talker")
  {
    max_count_ = this->declare_parameter<int>("max_count", 10);
    period_sec_ = this->declare_parameter<double>("period_sec", 1.0);
    if (period_sec_ <= 0.0) {
      RCLCPP_WARN(this->get_logger(), "[talker] period_sec <= 0，回退为 1.0s");
      period_sec_ = 1.0;
    }
    if (max_count_ <= 0) {
      max_count_ = 10;
    }

    publisher_ = this->create_publisher<std_msgs::msg::String>("chatter", 10);
    timer_ = this->create_wall_timer(
      std::chrono::duration<double>(period_sec_),
      std::bind(&Talker::on_timer, this));

    RCLCPP_INFO(
      this->get_logger(),
      "========== [talker] started, pid=%d, 周期 %.2fs, 发满 %d 条后自动退出 ==========",
      static_cast<int>(::getpid()), period_sec_, max_count_);
  }

  /// 计时到点、可以真正退出进程了
  bool done() const
  {
    return finished_ && std::chrono::steady_clock::now() >= exit_time_;
  }

private:
  void on_timer()
  {
    if (finished_) {
      return;
    }

    std_msgs::msg::String msg;
    msg.data = "hello " + std::to_string(count_);
    publisher_->publish(msg);
    ++count_;

    RCLCPP_INFO(
      this->get_logger(), "[talker] publish #%d: \"%s\"", count_, msg.data.c_str());

    if (count_ >= max_count_) {
      finished_ = true;
      timer_->cancel();
      exit_time_ = std::chrono::steady_clock::now() + 300ms;  // 给 DDS 一点时间送出最后一条
      RCLCPP_INFO(
        this->get_logger(),
        "========== [talker] 已发满 %d 条消息, 主动退出, exit code 0 ==========", count_);
    }
  }

  int max_count_{10};
  double period_sec_{1.0};
  int count_{0};
  bool finished_{false};
  std::chrono::steady_clock::time_point exit_time_{};
  rclcpp::Publisher<std_msgs::msg::String>::SharedPtr publisher_;
  rclcpp::TimerBase::SharedPtr timer_;
};

int main(int argc, char ** argv)
{
  rclcpp::init(argc, argv);
  auto node = std::make_shared<Talker>();

  rclcpp::executors::SingleThreadedExecutor executor;
  executor.add_node(node);
  while (rclcpp::ok() && !node->done()) {
    executor.spin_some(50ms);
  }
  executor.remove_node(node);

  // 正常收尾：释放 DDS 资源并返回 0，launch 的 OnProcessExit 会看到 exit code 0
  rclcpp::shutdown();
  return 0;
}
