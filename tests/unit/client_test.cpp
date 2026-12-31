/**
 * @file client_test.cpp
 * @brief The client from the bridge to the callbacks. Another program plays the bridge.
 */

#include "delsys_api_client/client.hpp"

#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <functional>
#include <future>
#include <mutex>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#include "small_bridge.hpp"

namespace delsys_api_client::test
{
namespace
{

using std::chrono::milliseconds;

constexpr milliseconds kMargin{700}; /**< a loaded computer, and the way back */

/** @brief Runs something and gives its time. */
template <typename Function>
Clock::duration timeOf(Function function)
{
  const Clock::time_point start = Clock::now();
  function();
  return Clock::now() - start;
}

/** @brief Waits up to 3 s until something is true. */
bool waitUntil(const std::function<bool()> & is_true)
{
  for (int i = 0; i < 300 && !is_true(); ++i) {
    std::this_thread::sleep_for(milliseconds(10));
  }
  return is_true();
}

/* -- Without a base ---------------------------------------------------------------------------- */

TEST(WithoutABase, NothingWaitsWithoutAConnection)
{
  Client client;
  Emg emg;
  EXPECT_FALSE(client.isConnected());
  EXPECT_FALSE(client.getLatest(emg));
  EXPECT_EQ(client.startStreaming().code, ErrorCode::NOT_CONNECTED);
  EXPECT_EQ(client.stopStreaming().code, ErrorCode::NOT_CONNECTED);
  EXPECT_EQ(client.calibrate().code, ErrorCode::NOT_CONNECTED);
  EXPECT_EQ(client.report().health, Health::ERROR);
  EXPECT_TRUE(client.calibration().empty());
  EXPECT_TRUE(client.info().sensors.empty());
  EXPECT_FALSE(client.disconnect());
  EXPECT_FALSE(client.disconnect());
}

TEST(WithoutABase, WrongFilesAreNamed)
{
  const SmallBridge bridge;
  Client client;
  Settings settings = bridge.settings();
  settings.sensors.clear();
  EXPECT_EQ(client.connect(settings).code, ErrorCode::BAD_SETTINGS);
  settings = bridge.settings();
  settings.api_folder = "/nowhere";
  EXPECT_NE(client.connect(settings).message.find("build_bridge.sh"), std::string::npos);
  settings = bridge.settings();
  settings.key_file = "AbCdEf123";
  const Error error = client.connect(settings);
  EXPECT_EQ(error.code, ErrorCode::BAD_SETTINGS);
  EXPECT_NE(error.message.find("key_file"), std::string::npos) << error.message;
  EXPECT_EQ(error.message.find("AbCdEf123"), std::string::npos) << "it could be the key itself";
}

TEST(WithoutABase, ABridgeThatEndsAtOnceIsToldWithItsWords)
{
  const SmallBridge bridge;
  Settings settings = bridge.settings();
  settings.api_folder = std::filesystem::path(settings.key_file).parent_path().string();
  const std::string program = settings.api_folder + "/delsys_api_bridge";
  std::ofstream(program) << "#!/bin/sh\necho 'there is no .NET' >&2\nexit 1\n";
  std::filesystem::permissions(program, std::filesystem::perms::owner_all);
  Client client;
  Error error;
  EXPECT_LT(timeOf([&] { error = client.connect(settings); }), kMargin);
  EXPECT_EQ(error.code, ErrorCode::NOT_FOUND);
  EXPECT_NE(error.message.find("there is no .NET"), std::string::npos) << error.message;
}

/* -- With the small bridge --------------------------------------------------------------------- */

/** @brief A client and a small bridge. It keeps all that is called back. */
class ClientTest : public testing::Test
{
protected:
  ClientTest()
  {
    client_.onEmg([this](const Emg & emg) { keep(emg_, emg); });
    client_.onInertial([this](const InertialFrame & inertial) { keep(inertial_, inertial); });
    client_.onOther([this](const Others & others) { keep(others_, others); });
    client_.onAnalog([this](const Analog & analog) { keep(analog_, analog); });
    client_.onError([this](const Error & error) { keep(errors_, error); });
    client_.onWarning([this](const std::string & text) { keep(warnings_, text); });
  }

  /** @brief Writes something down. */
  template <typename Item>
  void keep(std::vector<Item> & list, const Item & item)
  {
    const std::lock_guard lock(mutex_);
    list.push_back(item);
  }

  /** @brief Reads what was written down. */
  template <typename Item>
  std::vector<Item> read(const std::vector<Item> & list)
  {
    const std::lock_guard lock(mutex_);
    return list;
  }

  /** @brief Connects. */
  void connect()
  {
    const Error error = client_.connect(settings_);
    ASSERT_FALSE(error) << error.message;
    ASSERT_TRUE(client_.isConnected());
  }

  SmallBridge bridge_;
  Settings settings_{bridge_.settings()};
  std::mutex mutex_;
  std::vector<Emg> emg_;
  std::vector<InertialFrame> inertial_;
  std::vector<Others> others_;
  std::vector<Analog> analog_;
  std::vector<Error> errors_;
  std::vector<std::string> warnings_;
  Client client_; /* the last one: its thread writes the lists */
};

TEST_F(ClientTest, TheDataOfBothSensorsComesTogether)
{
  connect();
  EXPECT_EQ(client_.connect(settings_).code, ErrorCode::ALREADY_CONNECTED);
  EXPECT_TRUE(read(emg_).empty()) << "it is off until startStreaming()";
  ASSERT_FALSE(client_.startStreaming());
  ASSERT_TRUE(waitUntil([this] { return read(emg_).size() > 20 && read(inertial_).size() > 40; }));
  ASSERT_FALSE(client_.stopStreaming());
  const std::vector<Emg> all_emg = read(emg_);
  const std::vector<InertialFrame> all_inertial = read(inertial_);
  std::this_thread::sleep_for(milliseconds(50));
  EXPECT_EQ(read(emg_).size(), all_emg.size()) << "it is off";

  const Emg & emg = all_emg.front();
  ASSERT_EQ(emg.channels.size(), 2U);
  EXPECT_NEAR(emg.channels[1].rate, 1259.3, 0.1);
  EXPECT_EQ(emg.channels[1].sensor, 1U);
  ASSERT_EQ(emg.channels[1].voltage.size(), 17U);
  EXPECT_NEAR(emg.channels[1].voltage[2], 702e-6, 1e-9);
  for (std::size_t i = 1; i < all_emg.size(); ++i) {
    EXPECT_GT(all_emg[i].time, all_emg[i - 1].time);
  }

  ASSERT_EQ(all_inertial.front().sensors.size(), 2U);
  EXPECT_NEAR(all_inertial.front().sensors[1].acceleration[2], 9.80665, 1e-6);
  EXPECT_NEAR(all_inertial.front().sensors[1].orientation[0], 1.0, 1e-6);
  for (std::size_t i = 1; i < all_inertial.size(); ++i) {
    EXPECT_GT(all_inertial[i].time, all_inertial[i - 1].time);
  }
  const Others others = read(others_).front();
  ASSERT_EQ(others.channels.size(), 2U);
  EXPECT_EQ(others.channels[1].kind, ChannelKind::SKIN_CHECK);
  EXPECT_EQ(others.channels[1].values, std::vector<double>{0.0});
  EXPECT_TRUE(read(analog_).empty());

  InertialFrame latest;
  EXPECT_TRUE(client_.getLatest(latest));
  EXPECT_FALSE(client_.disconnect());
  EXPECT_EQ(bridge_.asked("END"), 1U) << "it has ended by itself";
  EXPECT_FALSE(client_.isConnected());
  EXPECT_FALSE(client_.getLatest(latest));
  EXPECT_TRUE(read(errors_).empty());
}

TEST_F(ClientTest, EmgAndInertialDataOfARadioFrameFitTogether)
{
  connect();
  ASSERT_FALSE(client_.startStreaming());
  ASSERT_TRUE(waitUntil([this] { return read(inertial_).size() > 10; }));
  ASSERT_FALSE(client_.stopStreaming());
  std::size_t found = 0;
  for (const Emg & emg : read(emg_)) {
    for (const InertialFrame & inertial : read(inertial_)) {
      const Clock::duration after = inertial.time - emg.time;
      found += after >= Clock::duration(0) && after < milliseconds(14) ? 1U : 0U;
    }
  }
  EXPECT_GE(found + 2, read(inertial_).size()) << "each radio frame has the EMG and two moments";
}

TEST_F(ClientTest, TheInfoSaysWhatTheSensorsAre)
{
  settings_.sensors[0].mode = kNormalMode;
  connect();
  const BaseInfo info = client_.info();
  EXPECT_EQ(info.type, "Trigno Centro");
  EXPECT_EQ(info.serial, "C-42");
  EXPECT_DOUBLE_EQ(info.frame_interval, 0.0135);
  EXPECT_NEAR(info.inertial_rate, 148.1, 0.1);
  ASSERT_EQ(info.sensors.size(), 2U);
  const SensorInfo & sensor = info.sensors[1];
  EXPECT_EQ(sensor.name, "right_shank");
  EXPECT_EQ(sensor.serial, "S-7");
  EXPECT_EQ(sensor.modes.size(), 2U);
  EXPECT_NEAR(sensor.emg_range, 11e-3, 1e-9);
  EXPECT_DOUBLE_EQ(sensor.high_pass, 20.0);
  EXPECT_DOUBLE_EQ(sensor.low_pass, 450.0);
  ASSERT_EQ(sensor.channels.size(), 8U);
  EXPECT_EQ(sensor.channels[0].kind, ChannelKind::EMG);
  EXPECT_EQ(sensor.channels[6].kind, ChannelKind::ANGULAR_VELOCITY);
  EXPECT_EQ(sensor.channels[6].name, "GYRO Z");
}

TEST_F(ClientTest, TheRmsComesAsSomethingElse)
{
  settings_.sensors[1].mode = kSmoothMode;
  connect();
  ASSERT_FALSE(client_.startStreaming());
  ASSERT_TRUE(waitUntil([this] { return read(others_).size() > 3 && !read(warnings_).empty(); }));
  ASSERT_FALSE(client_.stopStreaming());
  EXPECT_NE(read(warnings_).front().find("no raw EMG"), std::string::npos);
  EXPECT_EQ(read(emg_).front().channels.size(), 1U);
  ASSERT_EQ(read(others_).front().channels.size(), 2U);
  EXPECT_EQ(read(others_).front().channels[1].kind, ChannelKind::OTHER);
  EXPECT_EQ(read(others_).front().channels[1].sensor, 1U);
  EXPECT_EQ(read(others_).front().channels[1].values.size(), 2U);
}

TEST_F(ClientTest, AModeThatDoesNotExistNamesTheOthers)
{
  settings_.sensors[1].mode = "EMG raw";
  const Error error = client_.connect(settings_);
  EXPECT_EQ(error.code, ErrorCode::BAD_SETTINGS);
  EXPECT_NE(error.message.find(kNormalMode), std::string::npos) << error.message;
  EXPECT_EQ(bridge_.asked("PREPARE"), 0U);
}

TEST_F(ClientTest, TheAnalogInputsOfACentroCome)
{
  settings_.analog.inputs = {{"force"}, {"angle", 0.1}};
  connect();
  ASSERT_FALSE(client_.startStreaming());
  ASSERT_TRUE(waitUntil([this] { return read(analog_).size() > 3; }));
  const Analog analog = read(analog_).front();
  EXPECT_NEAR(analog.rate, 2000.0, 0.1);
  ASSERT_EQ(analog.voltage.size(), 2U);
  EXPECT_EQ(analog.voltage[1].size(), 27U);
  EXPECT_DOUBLE_EQ(analog.voltage[1][0], 2.0);
  EXPECT_LT(analog.time, Clock::now());
  client_.disconnect();
  bridge_.tell("lite");
  EXPECT_EQ(client_.connect(settings_).code, ErrorCode::BAD_SETTINGS) << "it has none";
}

/* -- Trouble ----------------------------------------------------------------------------------- */

TEST_F(ClientTest, WhatTheBridgeCannotDoIsTold)
{
  bridge_.tell("no_base");
  EXPECT_EQ(client_.connect(settings_).code, ErrorCode::NOT_FOUND);
  bridge_.tell("refuse");
  const Error error = client_.connect(settings_);
  EXPECT_EQ(error.code, ErrorCode::WRONG_ANSWER);
  EXPECT_NE(error.message.find("no room for the data"), std::string::npos) << error.message;
  bridge_.tell("slow");
  settings_.connect_timeout = milliseconds(300);
  EXPECT_EQ(client_.connect(settings_).code, ErrorCode::NO_ANSWER);
}

TEST_F(ClientTest, ASensorThatIsNotFoundIsNamed)
{
  bridge_.tell("only_1");
  const Error error = client_.connect(settings_);
  EXPECT_EQ(error.code, ErrorCode::SENSORS_MISSING);
  EXPECT_NE(error.message.find("right_shank (number 7)"), std::string::npos) << error.message;
  settings_.critical = {"right_thigh"};
  connect();
  ASSERT_FALSE(client_.startStreaming());
  ASSERT_TRUE(waitUntil([this] { return !read(emg_).empty() && !read(warnings_).empty(); }));
  EXPECT_EQ(read(emg_).front().channels.size(), 1U);
  EXPECT_NE(read(warnings_).front().find("Without: right_shank"), std::string::npos);
  EXPECT_FALSE(client_.report().sensors[1].is_connected);
}

/** @brief Says if a report has a word in its warning. */
bool warnsOf(const Report & report, const std::string & text)
{
  return report.warning.find(text) != std::string::npos;
}

TEST_F(ClientTest, ACriticalSensorThatIsSilentIsAnError)
{
  settings_.critical = {"right_shank"};
  connect();
  ASSERT_FALSE(client_.startStreaming());
  bridge_.tell("lose_7");
  ASSERT_TRUE(waitUntil([this] { return !read(errors_).empty(); }));
  EXPECT_EQ(read(errors_).front().code, ErrorCode::SILENT);
  EXPECT_EQ(read(errors_).front().message, "No data from: right_shank.");
  EXPECT_TRUE(client_.isConnected()) << "what to do now is up to the program";
  EXPECT_TRUE(std::isnan(read(emg_).back().channels[1].voltage[0]));
  EXPECT_TRUE(std::isnan(read(inertial_).back().sensors[1].acceleration[0]));
  EXPECT_FALSE(std::isnan(read(inertial_).back().sensors[0].acceleration[0]));
  const Report report = client_.report();
  EXPECT_EQ(report.health, Health::ERROR);
  EXPECT_TRUE(report.sensors[0].is_connected);
  EXPECT_FALSE(report.sensors[1].is_connected);

  bridge_.tell("");
  EXPECT_TRUE(waitUntil([this] { return client_.report().health != Health::ERROR; }));
  EXPECT_EQ(read(errors_).size(), 1U);
}

TEST_F(ClientTest, ASensorThatIsNotCriticalIsOnlyAWarning)
{
  settings_.critical = {"right_thigh"};
  connect();
  bridge_.tell("lose_7");
  ASSERT_TRUE(
    waitUntil([this] { return warnsOf(client_.report(), "No data from: right_shank."); }));
  EXPECT_EQ(client_.report().health, Health::WARNING);
  bridge_.tell("");
  EXPECT_TRUE(waitUntil([this] { return !warnsOf(client_.report(), "No data"); }));
  EXPECT_TRUE(read(errors_).empty());
}

TEST_F(ClientTest, WhenNothingComesItIsAlwaysAnErrorAndTheConnectionStays)
{
  settings_.critical = {"none"};
  connect();
  bridge_.tell("silent");
  ASSERT_TRUE(waitUntil([this] { return !read(errors_).empty(); }));
  EXPECT_EQ(read(errors_).front().code, ErrorCode::SILENT);
  EXPECT_TRUE(client_.isConnected());
  EXPECT_EQ(client_.report().health, Health::ERROR);
  bridge_.tell("");
  EXPECT_TRUE(waitUntil([this] { return client_.report().health != Health::ERROR; }));
  EXPECT_EQ(read(errors_).size(), 1U);
}

TEST_F(ClientTest, WithoutDataTheCalibrationIsLost)
{
  settings_.calibration_duration = milliseconds(500);
  settings_.lost_timeout = milliseconds(5000);
  settings_.critical = {"right_thigh"};
  connect();
  EXPECT_TRUE(warnsOf(client_.report(), "Not calibrated: right_thigh, right_shank."));
  ASSERT_FALSE(client_.calibrate());
  EXPECT_EQ(client_.report().health, Health::GOOD) << client_.report().message;

  bridge_.tell("lose_7");
  const std::string text = "Not calibrated any more, because the data stopped: right_shank.";
  EXPECT_TRUE(waitUntil([&] { return warnsOf(client_.report(), text); }));
  EXPECT_FALSE(client_.calibration()[1].is_done);
  EXPECT_TRUE(read(errors_).empty());
  bridge_.tell("silent");
  EXPECT_TRUE(waitUntil([this] { return !read(errors_).empty(); }));
  EXPECT_EQ(read(errors_).at(0).code, ErrorCode::CALIBRATION_LOST) << "long before lost_timeout";
}

TEST_F(ClientTest, TheStopTriggerEndsIt)
{
  connect();
  bridge_.tell("stop");
  ASSERT_TRUE(waitUntil([this] { return !read(errors_).empty(); }));
  EXPECT_EQ(read(errors_).front().code, ErrorCode::STOPPED);
  EXPECT_FALSE(client_.isConnected());
  EXPECT_NE(client_.report().message.find("trigger"), std::string::npos);
  bridge_.tell("");
  connect();
}

TEST_F(ClientTest, DataThatCannotBeReadAnyMoreEndsIt)
{
  connect();
  bridge_.tell("fail");
  ASSERT_TRUE(waitUntil([this] { return !read(errors_).empty(); }));
  EXPECT_EQ(read(errors_).front().code, ErrorCode::LINK_LOST);
  EXPECT_NE(read(errors_).front().message.find("the cable is out"), std::string::npos);
}

TEST_F(ClientTest, ABridgeThatCrashesIsToldAndCanBeStartedAgain)
{
  connect();
  bridge_.tell("crash");
  ASSERT_TRUE(waitUntil([this] { return !read(errors_).empty(); }));
  EXPECT_EQ(read(errors_).front().code, ErrorCode::LINK_LOST);
  EXPECT_FALSE(client_.isConnected());
  EXPECT_EQ(client_.startStreaming().code, ErrorCode::NOT_CONNECTED);
  bridge_.tell("");
  connect();
  EXPECT_EQ(read(errors_).size(), 1U);
}

TEST_F(ClientTest, ConnectNamesTheSensorThatSendsNothing)
{
  bridge_.tell("lose_7");
  const Error error = client_.connect(settings_);
  EXPECT_EQ(error.code, ErrorCode::SENSORS_MISSING);
  EXPECT_NE(error.message.find("right_shank"), std::string::npos) << error.message;
  EXPECT_FALSE(client_.isConnected());
  EXPECT_EQ(bridge_.asked("END"), 1U);
}

TEST_F(ClientTest, DisconnectEndsAConnectThatWaits)
{
  bridge_.tell("slow");
  settings_.connect_timeout = milliseconds(10000);
  auto waits = std::async(std::launch::async, [this] { return client_.connect(settings_); });
  std::this_thread::sleep_for(milliseconds(200));
  EXPECT_LT(timeOf([this] { client_.disconnect(); }), kMargin);
  EXPECT_EQ(waits.get().code, ErrorCode::CANCELLED);
}

TEST_F(ClientTest, AnExceptionInACallbackIsOnlyCounted)
{
  client_.onEmg([](const Emg &) { throw std::runtime_error("full"); });
  connect();
  static_cast<void>(client_.report());
  ASSERT_FALSE(client_.startStreaming());
  ASSERT_TRUE(waitUntil([this] { return read(inertial_).size() > 10; }));
  const Report report = client_.report();
  EXPECT_GT(report.callback_errors, 0U);
  EXPECT_TRUE(warnsOf(report, "A callback failed: full.")) << report.message;
}

TEST_F(ClientTest, ACallThatWaitsIsNotPossibleInsideACallback)
{
  std::atomic<ErrorCode> code{ErrorCode::NONE};
  client_.onEmg([&](const Emg &) { code = client_.disconnect().code; });
  connect();
  ASSERT_FALSE(client_.startStreaming());
  EXPECT_TRUE(waitUntil([&] { return code == ErrorCode::WRONG_THREAD; }));
  client_.disconnect(); /* before `code` is gone */
}

/* -- Calibration, trigger and the other calls -------------------------------------------------- */

TEST_F(ClientTest, ACalibrationTakesTheOffsetOff)
{
  settings_.calibration_duration = milliseconds(500);
  bridge_.tell("turn");
  connect();
  InertialFrame inertial;
  ASSERT_TRUE(waitUntil([&] { return client_.getLatest(inertial); }));
  EXPECT_NEAR(inertial.sensors[0].angular_velocity[0], M_PI / 180.0, 1e-6);
  const Error error = client_.calibrate();
  ASSERT_FALSE(error) << error.message;
  EXPECT_NEAR(client_.calibration()[0].offset[0], M_PI / 180.0, 1e-6);
  std::this_thread::sleep_for(milliseconds(50));
  ASSERT_TRUE(client_.getLatest(inertial));
  EXPECT_NEAR(inertial.sensors[0].angular_velocity[0], 0.0, 1e-6);
}

TEST_F(ClientTest, WithoutAGyroscopeThereIsNoCalibration)
{
  settings_.sensors[0].mode = kSmoothMode;
  settings_.sensors[1].mode = kSmoothMode;
  connect();
  EXPECT_EQ(client_.calibrate().code, ErrorCode::NO_GYROSCOPE);
  EXPECT_EQ(client_.report().health, Health::GOOD) << "there is nothing to calibrate";
}

TEST_F(ClientTest, WithTheStartTriggerItWaits)
{
  bridge_.tell("silent");
  settings_.trigger.start.enabled = true;
  connect();
  std::this_thread::sleep_for(milliseconds(300)); /* longer than lost_timeout */
  EXPECT_TRUE(client_.report().waits_for_trigger);
  EXPECT_EQ(client_.report().health, Health::GOOD);
  bridge_.tell("");
  EXPECT_TRUE(waitUntil([this] { return !client_.report().waits_for_trigger; }));
  EXPECT_TRUE(read(errors_).empty());
  EXPECT_TRUE(read(warnings_).empty());
}

TEST_F(ClientTest, TheReportHasTheRates)
{
  settings_.inertial = false;
  connect();
  EXPECT_TRUE(std::isnan(client_.report().rate)) << "not known yet";
  std::this_thread::sleep_for(milliseconds(2300));
  const Report report = client_.report();
  EXPECT_EQ(report.health, Health::GOOD) << report.message;
  EXPECT_NEAR(report.rate, 74.1, 5.0);
  EXPECT_NEAR(report.sensors[1].rate, 74.1, 5.0);
  EXPECT_LT(report.sensors[1].age, 0.1);
  EXPECT_GT(report.sensors[1].received, 100U);
}

TEST_F(ClientTest, AScanNeedsNoSensors)
{
  settings_.sensors.clear();
  BaseInfo found;
  const Error error = client_.scan(settings_, found);
  ASSERT_FALSE(error) << error.message;
  ASSERT_EQ(found.sensors.size(), 2U);
  EXPECT_EQ(found.sensors[1].number, 7);
  EXPECT_EQ(found.sensors[1].modes.at(1), kSmoothMode);
  EXPECT_FALSE(client_.isConnected());
  EXPECT_EQ(bridge_.asked("PREPARE"), 0U) << "nothing was changed";
}

TEST_F(ClientTest, ASensorIsPairedWithAPersonsHelp)
{
  int waits_for = 0;
  const auto tell = [&](int number) { waits_for = number; };
  EXPECT_EQ(client_.pairSensor(settings_, -1, milliseconds(100)).code, ErrorCode::BAD_SETTINGS);
  EXPECT_EQ(client_.pairSensor(settings_, 0, milliseconds(100)).code, ErrorCode::PLACE_TAKEN);
  EXPECT_EQ(client_.pairSensor(settings_, 7, milliseconds(100)).code, ErrorCode::PLACE_TAKEN);
  EXPECT_EQ(
    client_.pairSensor(settings_, 5, milliseconds(100), false, tell).code, ErrorCode::NOT_PAIRED);
  EXPECT_EQ(waits_for, 5);
  EXPECT_EQ(bridge_.asked("CANCEL_PAIR"), 1U);

  bridge_.tell("press only_1");
  EXPECT_FALSE(client_.pairSensor(settings_, 0, milliseconds(1000), false, tell));
  EXPECT_EQ(waits_for, 7) << "the first one that is not found";
  EXPECT_FALSE(client_.pairSensor(settings_, 1, milliseconds(1000), true, tell));
  EXPECT_EQ(bridge_.asked("PAIR 1 replace"), 1U);
}

TEST_F(ClientTest, ManyThreadsAtOnce)
{
  settings_.connect_timeout = milliseconds(500);
  auto user = std::async(std::launch::async, [this] {
    for (int i = 0; i < 15; ++i) {
      static_cast<void>(client_.connect(settings_));
      static_cast<void>(client_.startStreaming());
    }
  });
  auto stopper = std::async(std::launch::async, [this] {
    for (int i = 0; i < 30; ++i) {
      client_.disconnect();
      std::this_thread::sleep_for(milliseconds(15));
    }
  });
  Emg emg;
  while (user.wait_for(milliseconds(1)) != std::future_status::ready) {
    static_cast<void>(client_.report());
    static_cast<void>(client_.getLatest(emg));
  }
  stopper.get();
}

}  // namespace
}  // namespace delsys_api_client::test
