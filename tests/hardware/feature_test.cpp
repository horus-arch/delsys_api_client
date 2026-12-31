/**
 * @file feature_test.cpp
 * @brief Tests each feature with a real base. Lay all sensors flat and still on a table.
 *
 *   feature_test                                all sensors that are on
 *   feature_test 1 2                            only these two
 *   feature_test --gtest_filter=-Interactive*   without the tests that need a person
 *
 * A sensor whose mode has no raw EMG, accelerometer or gyroscope gets one that has them.
 */

#include <gtest/gtest.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <future>
#include <iostream>
#include <memory>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "delsys_api_client/client.hpp"
#include "sensors.hpp"

namespace delsys_api_client::test
{
namespace
{

using namespace std::chrono_literals;

constexpr double kSmallAngle = 0.05;     /**< two directions are the same: 3 degrees [rad] */
constexpr double kSmallAccel = 0.5;      /**< two accelerations are the same [m/s^2] */
constexpr double kEnoughData = 0.9;      /**< part of the data that must arrive */
constexpr double kFrames = 1.0 / 0.0135; /**< radio frames per second [Hz] */

Settings the_settings; /**< the sensors that main() has found, and what all tests use */

/* -- Calculations ------------------------------------------------------------------------------ */

/**
 * @brief Gives the length of a vector.
 * @param v The vector.
 * @return Its length.
 */
double lengthOf(const Vector3 & v)
{
  return std::hypot(v[0], v[1], v[2]);
}

/**
 * @brief Turns a vector of the sensor into the fixed frame.
 * @param q The orientation of the sensor.
 * @param v The vector, along the axes of the sensor.
 * @return The same vector, along the axes of the fixed frame.
 */
Vector3 rotate(const Quaternion & q, const Vector3 & v)
{
  const auto & [w, x, y, z] = q;
  return {
    (1 - 2 * (y * y + z * z)) * v[0] + 2 * (x * y - w * z) * v[1] + 2 * (x * z + w * y) * v[2],
    2 * (x * y + w * z) * v[0] + (1 - 2 * (x * x + z * z)) * v[1] + 2 * (y * z - w * x) * v[2],
    2 * (x * z - w * y) * v[0] + 2 * (y * z + w * x) * v[1] + (1 - 2 * (x * x + y * y)) * v[2]};
}

/* -- The connection of all tests --------------------------------------------------------------- */

/** @brief What the client called back during FeatureTest::record(). */
struct Recording
{
  std::vector<Emg> emg;                /**< one for each radio frame */
  std::vector<InertialFrame> inertial; /**< one for each moment */
};

/** @brief One connection to the base, for all tests of a group. */
class FeatureTest : public testing::Test
{
protected:
  /** @brief Connects, and gives the filters some seconds to find the vertical. */
  static void SetUpTestSuite()
  {
    client_ = std::make_unique<Client>();
    client_->onEmg([](const Emg & emg) { recording_.emg.push_back(emg); });
    client_->onInertial(
      [](const InertialFrame & inertial) { recording_.inertial.push_back(inertial); });
    client_->onError([](const Error & error) { last_error_ = error.code; });
    client_->onWarning([](const std::string & text) { std::puts(text.c_str()); });
    connect(the_settings);
  }

  /** @brief Disconnects. */
  static void TearDownTestSuite() { client_.reset(); }

  /**
   * @brief Connects with other settings.
   * @param settings The settings.
   */
  static void connect(const Settings & settings)
  {
    client_->disconnect();
    last_error_ = ErrorCode::NONE;
    std::puts("Connecting. Lay the sensors flat and still on the table.");
    const Error error = client_->connect(settings);
    ASSERT_FALSE(error) << error.message;
    std::this_thread::sleep_for(8s);
  }

  /**
   * @brief Turns the data on for some time. Nobody writes the recording when it is off.
   * @param duration How long.
   * @return All that came.
   */
  static Recording record(std::chrono::milliseconds duration)
  {
    recording_ = {};
    const Error error = client_->startStreaming();
    EXPECT_FALSE(error) << error.message;
    std::this_thread::sleep_for(duration);
    EXPECT_FALSE(client_->stopStreaming());
    return std::exchange(recording_, {});
  }

  /**
   * @brief Names a sensor, for the message of a test.
   * @param sensor Its place in the settings.
   * @return Its name.
   */
  static std::string nameOf(std::size_t sensor) { return the_settings.sensors.at(sensor).name; }

  static inline std::unique_ptr<Client> client_;                     /**< the connection */
  static inline Recording recording_;                                /**< see record() */
  static inline std::atomic<ErrorCode> last_error_{ErrorCode::NONE}; /**< of onError() */
};

/* -- Without a connection ---------------------------------------------------------------------- */

TEST(BaseTest, AScanKnowsEachSensor)
{
  Client client;
  BaseInfo found;
  const Error error = client.scan(the_settings, found);
  ASSERT_FALSE(error) << error.message;
  EXPECT_FALSE(found.version.empty());
  EXPECT_FALSE(found.type.empty());
  for (const SensorSettings & wanted : the_settings.sensors) {
    const auto sensor = std::find_if(
      found.sensors.begin(), found.sensors.end(),
      [&](const SensorInfo & info) { return info.number == wanted.number; });
    ASSERT_NE(sensor, found.sensors.end()) << wanted.name;
    EXPECT_FALSE(sensor->serial.empty()) << wanted.name;
    EXPECT_EQ(std::count(sensor->modes.begin(), sensor->modes.end(), sensor->mode), 1)
      << wanted.name;
  }
}

/* -- Data -------------------------------------------------------------------------------------- */

TEST_F(FeatureTest, IsConnected)
{
  EXPECT_TRUE(client_->isConnected());
  EXPECT_EQ(client_->connect(the_settings).code, ErrorCode::ALREADY_CONNECTED);
  const BaseInfo info = client_->info();
  ASSERT_EQ(info.sensors.size(), the_settings.sensors.size());
  EXPECT_NEAR(info.frame_interval, 1.0 / kFrames, 1e-4);
  for (std::size_t i = 0; i < info.sensors.size(); ++i) {
    EXPECT_FALSE(info.sensors[i].channels.empty()) << nameOf(i);
    for (const ChannelInfo & channel : info.sensors[i].channels) {
      EXPECT_FALSE(channel.unit.empty()) << nameOf(i);
      EXPECT_GT(channel.rate, 0.0) << nameOf(i);
    }
  }
}

TEST_F(FeatureTest, TheDataComesInOrder)
{
  const Recording recording = record(3s);
  EXPECT_GT(static_cast<double>(recording.emg.size()), kEnoughData * 3 * kFrames);
  for (std::size_t i = 1; i < recording.emg.size(); ++i) {
    ASSERT_GT(recording.emg[i].time, recording.emg[i - 1].time);
    ASSERT_LT(recording.emg[i].time - recording.emg[i - 1].time, 500ms);
  }
  const double rate = client_->info().inertial_rate;
  EXPECT_GT(static_cast<double>(recording.inertial.size()), kEnoughData * 3 * rate);
  for (std::size_t i = 1; i < recording.inertial.size(); ++i) {
    ASSERT_GT(recording.inertial[i].time, recording.inertial[i - 1].time);
  }
}

TEST_F(FeatureTest, EachRadioFrameHasAllSensors)
{
  const Recording recording = record(1s);
  for (const Emg & emg : recording.emg) {
    ASSERT_EQ(emg.channels.size(), the_settings.sensors.size());
    for (const EmgChannel & channel : emg.channels) {
      const double interval = static_cast<double>(channel.voltage.size()) / channel.rate;
      ASSERT_NEAR(interval, 1.0 / kFrames, 1e-6);
    }
  }
  for (const InertialFrame & inertial : recording.inertial) {
    ASSERT_EQ(inertial.sensors.size(), the_settings.sensors.size());
  }
}

TEST_F(FeatureTest, GoesOnMeasuringWhileTheDataIsOff)
{
  Emg before;
  Emg after;
  ASSERT_TRUE(client_->getLatest(before));
  std::this_thread::sleep_for(500ms);
  ASSERT_TRUE(client_->getLatest(after));
  EXPECT_GT(after.time, before.time);
}

TEST_F(FeatureTest, TheEmgIsWithinItsRange)
{
  const Recording recording = record(1s);
  ASSERT_FALSE(recording.emg.empty());
  for (const EmgChannel & channel : recording.emg.back().channels) {
    const double range = client_->info().sensors.at(channel.sensor).emg_range;
    for (const double voltage : channel.voltage) {
      EXPECT_LE(std::abs(voltage), 1.1 * range) << nameOf(channel.sensor);
    }
  }
}

/* -- Calibration ------------------------------------------------------------------------------- */

TEST_F(FeatureTest, ACalibrationTakesTheOffsetAwayAndBeginsTheHeadingAgain)
{
  EXPECT_NE(client_->report().warning.find("Not calibrated"), std::string::npos);
  const Error error = client_->calibrate();
  ASSERT_FALSE(error) << error.message;
  for (const Calibration & calibration : client_->calibration()) {
    EXPECT_TRUE(calibration.is_done);
  }
  std::this_thread::sleep_for(200ms); /* it counts from the next moment on */
  const Recording recording = record(3s);
  ASSERT_FALSE(recording.inertial.empty());
  for (std::size_t i = 0; i < the_settings.sensors.size(); ++i) {
    Vector3 sum{};
    double count = 0.0;
    for (const InertialFrame & inertial : recording.inertial) {
      const Vector3 & values = inertial.sensors.at(i).angular_velocity;
      if (std::isnan(values[0])) {
        continue; /* lost on the radio */
      }
      count += 1.0;
      for (std::size_t axis = 0; axis < sum.size(); ++axis) {
        sum[axis] += values[axis];
      }
    }
    EXPECT_GT(count, 0.0) << nameOf(i);
    EXPECT_LT(lengthOf(sum) / count, 0.005) << nameOf(i);
    const InertialSample & last = recording.inertial.back().sensors.at(i);
    const Vector3 up = rotate(last.orientation, last.acceleration);
    EXPECT_NEAR(up[0], 0.0, kSmallAccel) << nameOf(i);
    EXPECT_NEAR(up[1], 0.0, kSmallAccel) << nameOf(i);
    EXPECT_NEAR(up[2], lengthOf(last.acceleration), kSmallAccel) << nameOf(i);
    const Vector3 x = rotate(last.orientation, {1.0, 0.0, 0.0});
    EXPECT_NEAR(std::atan2(x[1], x[0]), 0.0, kSmallAngle) << nameOf(i) << ": does it lie flat?";
  }
}

TEST_F(FeatureTest, OnlyOneCalibrationAtATime)
{
  std::future<Error> first = std::async(std::launch::async, [] { return client_->calibrate(); });
  std::this_thread::sleep_for(500ms);
  EXPECT_EQ(client_->calibrate().code, ErrorCode::CALIBRATING);
  const Error error = first.get();
  EXPECT_FALSE(error) << error.message;
}

/* -- Report and other settings ----------------------------------------------------------------- */

TEST_F(FeatureTest, TheReportKnowsEachSensor)
{
  std::this_thread::sleep_for(3s); /* the rates are of the last 2 s */
  const Report report = client_->report();
  EXPECT_NE(report.health, Health::ERROR) << report.message;
  EXPECT_NEAR(report.rate, kFrames, 2.0);
  ASSERT_EQ(report.sensors.size(), the_settings.sensors.size());
  for (const SensorReport & sensor : report.sensors) {
    EXPECT_TRUE(sensor.is_connected) << sensor.name;
    EXPECT_GT(sensor.rate, kEnoughData * kFrames) << sensor.name;
  }
}

TEST_F(FeatureTest, CanConnectAgainWithAnotherMode)
{
  const std::vector<SensorInfo> before = client_->info().sensors;
  const auto begin = std::chrono::steady_clock::now();
  EXPECT_FALSE(client_->disconnect());
  EXPECT_LT(std::chrono::steady_clock::now() - begin, the_settings.end_timeout)
    << "The bridge was killed before the base was free.";
  EXPECT_FALSE(client_->isConnected());
  for (const bool is_other : {true, false}) { /* the second time as they were before */
    Settings settings = the_settings;
    for (std::size_t i = 0; i < before.size(); ++i) {
      const std::vector<std::string> & modes = before[i].modes;
      const auto other = std::find_if(modes.begin(), modes.end(), [&](const std::string & mode) {
        return mode != before[i].mode;
      });
      ASSERT_NE(other, modes.end()) << nameOf(i);
      settings.sensors[i].mode = is_other ? *other : before[i].mode;
    }
    ASSERT_NO_FATAL_FAILURE(connect(settings));
    for (std::size_t i = 0; i < before.size(); ++i) {
      EXPECT_EQ(client_->info().sensors[i].mode, settings.sensors[i].mode) << nameOf(i);
    }
  }
}

/* -- With a person ----------------------------------------------------------------------------- */

/** @brief Tests that ask you to do something, with a new connection. */
class InteractiveTest : public FeatureTest
{
protected:
  /**
   * @brief Asks the person to do something.
   * @param what What to do.
   * @return False when the person does not want to, or nobody is there.
   */
  static bool ask(const std::string & what)
  {
    std::cout << "\n" << what << " Then press ENTER, or s and ENTER to leave this test out: ";
    std::string answer;
    return std::getline(std::cin, answer) && answer != "s";
  }

  /** @brief Waits up to 5 s for an error of the connection. */
  static ErrorCode waitForError()
  {
    for (int i = 0; i < 50 && last_error_ == ErrorCode::NONE; ++i) {
      std::this_thread::sleep_for(100ms);
    }
    return last_error_;
  }
};

TEST_F(InteractiveTest, ASensorThatIsAwayIsNoticed)
{
  if (!ask("Put the first sensor into its charging case.")) {
    GTEST_SKIP();
  }
  EXPECT_EQ(waitForError(), ErrorCode::SILENT);
  EXPECT_FALSE(client_->report().sensors.front().is_connected);
  EXPECT_TRUE(client_->isConnected());
  if (!ask("Take it out of the case, and wait until it is on.")) {
    GTEST_SKIP();
  }
  std::this_thread::sleep_for(2s);
  EXPECT_TRUE(client_->report().sensors.front().is_connected);
  EXPECT_FALSE(client_->calibration().front().is_done);
  last_error_ = ErrorCode::NONE;
}

TEST_F(InteractiveTest, AConnectionThatIsGoneIsNoticed)
{
  if (!ask("Pull the USB cable of the base.")) {
    GTEST_SKIP();
  }
  const ErrorCode error = waitForError();
  EXPECT_NE(error, ErrorCode::NONE);
  std::printf("The error has the number %d\n", static_cast<int>(error));
  if (!ask("Plug the base in again, and wait until it is ready.")) {
    GTEST_SKIP();
  }
  ASSERT_NO_FATAL_FAILURE(connect(the_settings));
  EXPECT_TRUE(client_->isConnected());
}

TEST_F(InteractiveTest, ItWaitsForTheStartTrigger)
{
  if (!ask("For this test the base needs something that gives a start trigger. Is it connected?")) {
    GTEST_SKIP();
  }
  Settings settings = the_settings;
  settings.trigger.start.enabled = true;
  ASSERT_NO_FATAL_FAILURE(connect(settings));
  EXPECT_TRUE(client_->report().waits_for_trigger);
  if (!ask("Give the start trigger.")) {
    GTEST_SKIP();
  }
  std::this_thread::sleep_for(1s);
  EXPECT_FALSE(client_->report().waits_for_trigger);
}

}  // namespace
}  // namespace delsys_api_client::test

/**
 * @brief Finds the sensors and runs the tests.
 * @param argc Number of words of the command.
 * @param argv The words: options of GoogleTest, and the numbers of the sensors.
 * @return 0 when all is well.
 */
int main(int argc, char ** argv)
{
  using namespace delsys_api_client;
  testing::InitGoogleTest(&argc, argv); /* takes its own options out */
  if (testing::GTEST_FLAG(list_tests)) {
    return RUN_ALL_TESTS();
  }
  if (!test::findSensors({argv + 1, argv + argc}, test::the_settings)) {
    return 1;
  }
  return RUN_ALL_TESTS();
}
