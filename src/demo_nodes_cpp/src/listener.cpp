// listener 节点：订阅 "chatter"，收到消息后 RCLCPP_INFO 打印。
//
// 【方案 A】listener 自己决定何时退出（补充说明中选定的方案）：
//   1) 正常路径：计数达到 max_count（默认 10，与 talker 发满的条数一致），且之后静默 exit_delay_sec（默认 1s）
//      —— 说明 talker 已经发完并退出，此时打印退出日志、返回 0，launch 的 OnProcessExit(listener) 随后触发；
//   2) 兜底 1：已经收到消息、但发布者中途消失（静默 idle_timeout_sec，默认 5s）→ 退出；
//   3) 兜底 2：启动后 startup_timeout_sec（默认 15s）一条消息都没收到 → 退出，避免事件链永远卡住。
// 因此 launch 侧不需要 pkill / TimerAction 之类的 workaround。

#include <unistd.h>

#include <chrono>
#include <functional>
#include <memory>
#include <string>

#include "rclcpp/executors/single_threaded_executor.hpp"
#include "rclcpp/rclcpp.hpp"
#include "std_msgs/msg/string.hpp"

using namespace std::chrono_literals;

class Listener : public rclcpp::Node
{
public:
  Listener()
  : Node("listener")
  {
    max_count_ = this->declare_parameter<int>("max_count", 10);
    exit_delay_sec_ = this->declare_parameter<double>("exit_delay_sec", 1.0);
    idle_timeout_sec_ = this->declare_parameter<double>("idle_timeout_sec", 5.0);
    startup_timeout_sec_ = this->declare_parameter<double>("startup_timeout_sec", 15.0);

    subscription_ = this->create_subscription<std_msgs::msg::String>(
      "chatter", 10, std::bind(&Listener::on_message, this, std::placeholders::_1));

    start_time_ = std::chrono::steady_clock::now();
    last_msg_time_ = start_time_;

    watchdog_ = this->create_wall_timer(200ms, std::bind(&Listener::on_watchdog, this));

    RCLCPP_INFO(
      this->get_logger(),
      "========== [listener] started, pid=%d (方案A: 收满 %d 条且静默 %.1fs 后自行退出) ==========",
      static_cast<int>(::getpid()), max_count_, exit_delay_sec_);
  }

  bool done() const {return done_;}

private:
  void on_message(const std_msgs::msg::String::SharedPtr msg)
  {
    if (done_) {
      return;
    }
    ++count_;
    last_msg_time_ = std::chrono::steady_clock::now();
    RCLCPP_INFO(
      this->get_logger(), "[listener] I heard: \"%s\" (%d/%d)",
      msg->data.c_str(), count_, max_count_);
  }

  void on_watchdog()
  {
    if (done_) {
      return;
    }

    const auto now = std::chrono::steady_clock::now();
    const double since_msg =
      std::chrono::duration<double>(now - last_msg_time_).count();
    const double since_start =
      std::chrono::duration<double>(now - start_time_).count();

    if (count_ >= max_count_ && since_msg >= exit_delay_sec_) {
      shutdown_and_exit(
        "已接收 " + std::to_string(count_) + " 条消息且发布者已停止发布（方案A：计数到上限后自行退出）");
    } else if (count_ > 0 && since_msg >= idle_timeout_sec_) {
      shutdown_and_exit("发布者已消失（长时间无新消息）");
    } else if (since_start >= startup_timeout_sec_) {
      shutdown_and_exit("启动后长时间未收到任何消息（兜底退出）");
    }
  }

  void shutdown_and_exit(const std::string & reason)
  {
    done_ = true;
    watchdog_->cancel();
    RCLCPP_INFO(
      this->get_logger(),
      "========== [listener] %s, 主动退出, exit code 0 ==========", reason.c_str());
  }

  int max_count_{10};
  double exit_delay_sec_{1.0};
  double idle_timeout_sec_{5.0};
  double startup_timeout_sec_{15.0};

  int count_{0};
  bool done_{false};
  std::chrono::steady_clock::time_point start_time_{};
  std::chrono::steady_clock::time_point last_msg_time_{};

  rclcpp::Subscription<std_msgs::msg::String>::SharedPtr subscription_;
  rclcpp::TimerBase::SharedPtr watchdog_;
};

int main(int argc, char ** argv)
{
  rclcpp::init(argc, argv);
  auto node = std::make_shared<Listener>();

  rclcpp::executors::SingleThreadedExecutor executor;
  executor.add_node(node);
  while (rclcpp::ok() && !node->done()) {
    executor.spin_some(50ms);
  }
  executor.remove_node(node);

  rclcpp::shutdown();
  return 0;
}
