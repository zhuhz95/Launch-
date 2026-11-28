// monitor 节点：被 launch 事件链“触发启动”后，监听指定 topic，把收到的每条消息追加写入文本文件，
// 并在启动/关闭时各打印一条醒目的日志，用于在终端里验证“被触发启动 / 关闭”。
//
// 退出条件（补充说明第 1 条，只保留方案 (1)）：
//   运行满 lifetime_sec（默认 15 秒）→ 主动退出，退出码 0。
//   chain 事件链里 monitor 启动时 talker 已经退出、topic 上没有发布者，只有超时退出才能让事件链必然收敛。
//   收到的消息只会被追加写入文件，不再作为退出条件（收到多少条都继续跑到 15 秒）。
//
// SIGINT/SIGTERM（补充说明第 4 条）：
//   在 rclcpp::init() 之后用 sigaction 覆盖 rclcpp 的默认信号处理器，只置位 sig_atomic_t 标志；
//   主循环检测到标志后打印 “shutting down gracefully”，再调用 rclcpp::shutdown() 并 return 0。
//   因为进程真的退出了，launch 的 OnProcessExit(monitor) 才会触发，进而 EmitEvent(Shutdown()) 收尾。

#include <unistd.h>

#include <chrono>
#include <csignal>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
#include <string>
#include <system_error>

#include "rclcpp/executors/single_threaded_executor.hpp"
#include "rclcpp/rclcpp.hpp"
#include "std_msgs/msg/string.hpp"

namespace
{
volatile std::sig_atomic_t g_signal = 0;

void handle_signal(int signum)
{
  g_signal = signum;
}
}  // namespace

class Monitor : public rclcpp::Node
{
public:
  Monitor()
  : Node("monitor")
  {
    lifetime_sec_ = this->declare_parameter<double>("lifetime_sec", 15.0);
    const std::string log_file = this->declare_parameter<std::string>("log_file", "monitor_log.txt");

    log_path_ = log_file;
    std::error_code ec;
    const auto absolute_path = std::filesystem::absolute(log_file, ec);
    if (!ec) {
      log_path_ = absolute_path.string();
    }

    file_.open(log_file, std::ios::out | std::ios::app);
    if (!file_.is_open()) {
      RCLCPP_ERROR(this->get_logger(), "[monitor] 无法打开日志文件: %s", log_path_.c_str());
    }

    subscription_ = this->create_subscription<std_msgs::msg::String>(
      "chatter", 10, std::bind(&Monitor::on_message, this, std::placeholders::_1));

    start_time_ = std::chrono::steady_clock::now();

    RCLCPP_INFO(
      this->get_logger(),
      "==================== [monitor] STARTED, pid=%d ====================",
      static_cast<int>(::getpid()));
    RCLCPP_INFO(
      this->get_logger(),
      "[monitor] 退出条件: 运行满 %.1fs 后自动退出（方案 (1)）", lifetime_sec_);
    RCLCPP_INFO(this->get_logger(), "[monitor] 消息追加写入: %s", log_path_.c_str());
  }

  bool done() const {return done_;}

  /// 每个主循环周期检查一次退出条件；返回 true 表示该退出进程了
  bool should_stop()
  {
    if (done_) {
      return true;
    }
    if (g_signal == SIGINT) {
      stop("捕获到 SIGINT（Ctrl+C 或 launch 的 Shutdown）");
      return true;
    }
    if (g_signal == SIGTERM) {
      stop("捕获到 SIGTERM");
      return true;
    }

    const double elapsed = std::chrono::duration<double>(
      std::chrono::steady_clock::now() - start_time_).count();
    if (elapsed >= lifetime_sec_) {
      stop(
        "已运行满 " + std::to_string(static_cast<int>(lifetime_sec_)) +
        " 秒（方案 (1)：超时自动退出）");
      return true;
    }
    return false;
  }

  /// 幂等：打印关闭日志、冲刷并关闭文件
  void stop(const std::string & reason)
  {
    if (done_) {
      return;
    }
    done_ = true;
    RCLCPP_INFO(
      this->get_logger(),
      "==================== [monitor] %s, shutting down gracefully ====================",
      reason.c_str());
    if (file_.is_open()) {
      file_.flush();
      file_.close();
    }
    RCLCPP_INFO(
      this->get_logger(), "[monitor] 本次共写入 %d 条消息 -> %s",
      received_, log_path_.c_str());
  }

private:
  void on_message(const std_msgs::msg::String::SharedPtr msg)
  {
    ++received_;
    if (file_.is_open()) {
      file_ << msg->data << "\n";
      file_.flush();  // 每条都落盘，随时可以 cat 出来验收
    }
    RCLCPP_INFO(
      this->get_logger(), "[monitor] 收到第 %d 条消息: \"%s\"",
      received_, msg->data.c_str());
  }

  double lifetime_sec_{15.0};
  std::string log_path_{"monitor_log.txt"};

  int received_{0};
  bool done_{false};
  std::chrono::steady_clock::time_point start_time_{};
  std::ofstream file_{};
  rclcpp::Subscription<std_msgs::msg::String>::SharedPtr subscription_;
};

int main(int argc, char ** argv)
{
  rclcpp::init(argc, argv);

  // 覆盖 rclcpp 默认的 SIGINT 处理器：只置标志，真正的日志与退出放到主循环里做
  struct sigaction action;
  std::memset(&action, 0, sizeof(action));
  action.sa_handler = &handle_signal;
  sigemptyset(&action.sa_mask);
  action.sa_flags = 0;
  ::sigaction(SIGINT, &action, nullptr);
  ::sigaction(SIGTERM, &action, nullptr);

  auto node = std::make_shared<Monitor>();

  rclcpp::executors::SingleThreadedExecutor executor;
  executor.add_node(node);

  while (rclcpp::ok()) {
    executor.spin_some(std::chrono::milliseconds(50));
    if (node->should_stop()) {
      break;
    }
  }
  if (!node->done()) {
    node->stop("rclcpp 上下文已关闭");
  }
  executor.remove_node(node);

  rclcpp::shutdown();
  return 0;
}
