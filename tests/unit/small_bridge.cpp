/**
 * @file small_bridge.cpp
 * @brief A program that plays the bridge in the unit tests, see small_bridge.hpp.
 */

#include "small_bridge.hpp"

#include <poll.h>
#include <sys/socket.h>
#include <sys/un.h>

#include <algorithm>
#include <cmath>
#include <iostream>
#include <thread>
#include <utility>

#include "bytes.hpp"

namespace delsys_api_client::test
{
namespace
{

using std::chrono::milliseconds;

constexpr double kInterval = 0.0135; /**< between two radio frames [s] */
constexpr int kEmgValues = 17;       /**< in one radio frame */
constexpr int kAnalogValues = 27;    /**< the same */

/** @brief One sensor that sends. */
struct Active
{
  std::uint32_t number;
  bool is_smooth; /**< it has kSmoothMode */
};

/** @brief The bridge. */
class Program
{
public:
  explicit Program(int socket) : socket_(socket) {}

  /** @brief Answers until the library is gone. */
  void run()
  {
    send(Written(MessageKind::HELLO).number(kProtocolVersion).text("8.0"));
    Clock::time_point next = Clock::now();
    while (receive()) {
      while (const std::optional<Message> message = takeMessage(bytes_)) {
        answer(*message);
      }
      if (Clock::now() >= next) {
        next +=
          std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(kInterval));
        sendFrame();
      }
    }
    write("END");
  }

private:
  /** @brief Waits up to 1 ms for bytes. */
  bool receive()
  {
    pollfd waits{socket_, POLLIN, 0};
    if (poll(&waits, 1, 1) <= 0) {
      return true;
    }
    Bytes part(4096);
    const ssize_t size = ::recv(socket_, part.data(), part.size(), 0);
    if (size > 0) {
      bytes_.insert(bytes_.end(), part.begin(), part.begin() + size);
    }
    return size > 0;
  }

  void send(const Written & message) const
  {
    const Bytes bytes = message.bytes();
    static_cast<void>(::send(socket_, bytes.data(), bytes.size(), MSG_NOSIGNAL));
  }

  /** @brief Looks if the test has told it something. */
  [[nodiscard]] bool isTold(const std::string & word) const
  {
    std::ifstream file(told_);
    std::stringstream text;
    text << file.rdbuf();
    return (" " + text.str()).find(" " + word + " ") != std::string::npos;
  }

  void write(const std::string & line) const
  {
    std::ofstream(asked_, std::ios::app) << line << "\n";
  }

  void fail(FailedMessage::Reason reason, const std::string & text) const
  {
    send(Written(MessageKind::FAILED).byte(static_cast<std::uint8_t>(reason)).text(text));
  }

  void answer(const Message & message)
  {
    Read values(message.values);
    std::uint32_t number = 0;
    switch (message.kind) {
      case MessageKind::CONNECT:
        told_ = values.text();
        asked_ = values.text();
        write("CONNECT");
        connect();
        break;
      case MessageKind::PREPARE:
        write("PREPARE");
        prepare(values);
        break;
      case MessageKind::START:
        write("START");
        if (isTold("refuse")) {
          fail(FailedMessage::Reason::OTHER, "no room for the data");
          break;
        }
        is_on_ = true;
        send(Written(MessageKind::DONE));
        break;
      case MessageKind::PAIR:
        number = values.number();
        write("PAIR " + std::to_string(number) + (values.byte() != 0 ? " replace" : ""));
        if (isTold("press")) {
          send(Written(MessageKind::PAIRED).byte(1));
        }
        break;
      case MessageKind::CANCEL_PAIR:
        write("CANCEL_PAIR");
        send(Written(MessageKind::PAIRED).byte(0));
        break;
      default:
        break;
    }
  }

  void connect() const
  {
    if (isTold("slow")) {
      return; /* no answer */
    }
    if (isTold("no_base")) {
      fail(FailedMessage::Reason::NO_BASE, "No base was found.");
      return;
    }
    const bool is_lite = isTold("lite");
    Written base(MessageKind::BASE);
    base.text("2.9.7.0").text(is_lite ? "Trigno Lite" : "Trigno Centro").text("C-42");
    base.byte(static_cast<std::uint8_t>(is_lite ? BaseKind::LITE : BaseKind::CENTRO));
    const std::vector<std::uint32_t> numbers =
      isTold("only_1") ? std::vector<std::uint32_t>{1} : std::vector<std::uint32_t>{1, 7};
    base.number(static_cast<std::uint32_t>(numbers.size()));
    for (const std::uint32_t number : numbers) {
      base.number(number).text("Avanti").text("S-" + std::to_string(number)).text(kNormalMode);
      base.number(2).text(kNormalMode).text(kSmoothMode);
    }
    send(base);
  }

  void prepare(Read & values)
  {
    values.number(); /* the throughput */
    for (int i = 0; i < 3 + 5 * 4; ++i) {
      values.byte(); /* the triggers and the sockets */
    }
    values.number();
    values.byte(); /* the microphone */
    analog_ = values.number();
    for (std::uint32_t i = 0; i < analog_; ++i) {
      values.text();
      values.byte();
    }
    sensors_.clear();
    const std::uint32_t count = values.number();
    for (std::uint32_t i = 0; i < count; ++i) {
      const std::uint32_t number = values.number();
      sensors_.push_back({number, values.text() == kSmoothMode});
    }

    Written ready(MessageKind::READY);
    ready.number(count);
    for (const Active & sensor : sensors_) {
      ready.number(sensor.number).text(sensor.is_smooth ? kSmoothMode : kNormalMode);
      if (sensor.is_smooth) {
        ready.number(1);
        addChannel(ready, "EMG RMS 1", "EMG", "Volts", 2.0 / kInterval);
        continue;
      }
      ready.number(8);
      addChannel(ready, "EMG 1", "EMG", "Volts", kEmgValues / kInterval);
      for (const auto & [type, unit] : {std::pair("ACC", "G"), std::pair("GYRO", "Deg_S")}) {
        for (const char * const axis : {" X", " Y", " Z"}) {
          addChannel(ready, std::string(type) + axis, type, unit, 2.0 / kInterval);
        }
      }
      addChannel(ready, "SkinCheck", "SkinCheck", "Unitless", 1.0 / kInterval);
    }
    ready.number(analog_);
    for (std::uint32_t i = 0; i < analog_; ++i) {
      addChannel(ready, "Analog", "Analog", "Volts", kAnalogValues / kInterval);
    }
    send(ready);
  }

  static void addChannel(
    Written & ready, const std::string & name, const std::string & type, const std::string & unit,
    double rate)
  {
    ready.text(name).text(type).text(unit).real(rate).real(kInterval).byte(1);
  }

  void sendFrame()
  {
    if (!is_on_) {
      return;
    }
    if (isTold("crash")) {
      std::_Exit(3);
    }
    if (isTold("stop")) {
      is_on_ = false;
      send(Written(MessageKind::STOPPED));
      return;
    }
    if (isTold("fail")) {
      is_on_ = false;
      send(Written(MessageKind::DATA_FAILED).byte(0).text("the cable is out"));
      return;
    }
    if (isTold("silent")) {
      return;
    }
    time_ += kInterval;
    Written frame(MessageKind::FRAME);
    std::uint32_t channels = analog_;
    for (const Active & sensor : sensors_) {
      channels += sensor.is_smooth ? 1 : 8;
    }
    frame.number(channels);
    for (const Active & sensor : sensors_) {
      const bool is_lost = isTold("lose_" + std::to_string(sensor.number));
      const double emg = is_lost ? 0.0 : sensor.number * 100e-6;
      addValues(frame, sensor.is_smooth ? 2 : kEmgValues, emg, is_lost ? 0.0 : 1e-6);
      if (sensor.is_smooth) {
        continue;
      }
      const double turn = isTold("turn") && sensor.number == 1 ? 1.0 : 0.0;
      for (const double value : {0.0, 0.0, is_lost ? 0.0 : 1.0, turn, 0.0, 0.0}) {
        addValues(frame, 2, value, 0.0);
      }
      addValues(frame, 1, 0.0, 0.0);
    }
    for (std::uint32_t i = 0; i < analog_; ++i) {
      addValues(frame, kAnalogValues, 1.0 + i, 0.0);
    }
    send(frame);
  }

  /** @brief Adds a channel: its first value, and how much each next one is more. */
  void addValues(Written & frame, int count, double first, double step) const
  {
    frame.real(time_).number(static_cast<std::uint32_t>(count));
    for (int i = 0; i < count; ++i) {
      frame.real(first + i * step);
    }
  }

  int socket_;
  Bytes bytes_;
  std::string told_;
  std::string asked_;
  std::vector<Active> sensors_;
  std::uint32_t analog_{0};
  bool is_on_{false};
  double time_{5.0};
};

}  // namespace
}  // namespace delsys_api_client::test

/** @brief Connects to the socket file on its command line. */
int main(int argc, char ** argv)
{
  if (argc != 2) {
    std::cerr << "this program needs the name of a socket\n";
    return 2;
  }
  const std::string name = argv[1];
  sockaddr_un address{};
  address.sun_family = AF_UNIX;
  std::copy(name.begin(), name.end(), address.sun_path);
  const int socket = ::socket(AF_UNIX, SOCK_STREAM, 0);
  if (connect(socket, reinterpret_cast<const sockaddr *>(&address), sizeof(address)) != 0) {
    return 1;
  }
  delsys_api_client::test::Program(socket).run();
  return 0;
}
