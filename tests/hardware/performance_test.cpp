/**
 * @file performance_test.cpp
 * @brief Measures how fast and how regularly the data comes from a real base.
 *
 *   performance_test                    all sensors that are on, for 30 s
 *   performance_test 1 2                only these two
 *   performance_test --seconds 300      for longer
 *   performance_test --save /tmp/res    another folder than performance_results
 *
 * The way of the data has three layers here:
 *
 *   sensor --[radio and base]--> library of Delsys --[bridge]--> this library --> your callback
 *
 * The base says no time that fits to a clock of this computer, so nobody can measure the first one
 * from here. It records twice, each time for half of the seconds: with the time as the library finds
 * it, for the age of the data, and with the time of the arrival, for the rest.
 *
 * The licence of Delsys does not allow to publish how fast its library is: keep the results.
 *
 * The limits are at the top of this file. They are for a base near the sensors.
 */

#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <map>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "delsys_api_client/client.hpp"
#include "results.hpp"
#include "sensors.hpp"

namespace delsys_api_client::test
{
namespace
{

using Milliseconds = std::chrono::duration<double, std::milli>; /**< a time as a number */

constexpr double kPeriod = 13.5; /**< between two radio frames [ms] */

/* The limits. First guesses, made without a base: set them after the first runs with one. */
constexpr double kRateError = 0.02; /**< part that the rate may be wrong */
constexpr double kAge = 50.0;       /**< p95 from the time of the data to your callback [ms] */
constexpr double kLibrary = 5.0;    /**< p99 of the time that this library needs [ms] */

Settings the_settings;                          /**< what all tests use */
int the_duration = 30;                          /**< how long it measures [s] */
std::string the_folder = "performance_results"; /**< where the results go */

/** @brief The data of one radio frame, and when the callback got it. */
struct Arrival
{
  Clock::time_point time;   /**< what the client gives as its time */
  Clock::time_point called; /**< when the callback was called */
};

/** @brief What came during one connection. */
struct Recording
{
  std::vector<Arrival> emg; /**< the first value of each radio frame */
  std::vector<Arrival>
    inertial;                /**< the last moment of each radio frame: its time is the frame's */
  std::vector<double> rates; /**< radio frames per second that arrived, for each sensor [Hz] */
};

/**
 * @brief Gives the time between two moments.
 * @param from The first.
 * @param to The second.
 * @return The time [ms].
 */
double between(Clock::time_point from, Clock::time_point to)
{
  return Milliseconds(to - from).count();
}

/**
 * @brief Finds how long each radio frame was on its way, from its time to the callback.
 * @param recording The recording.
 * @return The times [ms].
 */
std::vector<double> agesOf(const Recording & recording)
{
  std::vector<double> all;
  all.reserve(recording.inertial.size());
  for (const Arrival & frame : recording.inertial) {
    all.push_back(between(frame.time, frame.called));
  }
  return all;
}

/**
 * @brief Two recordings, that all tests look at: one with the time as the library finds it, and one
 * with the time of the arrival.
 */
class PerformanceTest : public testing::Test
{
protected:
  /** @brief Connects and records, twice. */
  static void SetUpTestSuite()
  {
    results_ = std::make_unique<Results>(the_folder, "delsys_api_client");
    results_->print(
      "DELSYS API PERFORMANCE TEST\n  Sensors: %zu\n  Duration: %d s", the_settings.sensors.size(),
      the_duration);
    client_ = std::make_unique<Client>();
    ASSERT_NO_FATAL_FAILURE(record(TimeSource::ESTIMATE, estimates_));
    ASSERT_NO_FATAL_FAILURE(record(TimeSource::ARRIVAL, arrivals_));
  }

  /**
   * @brief Connects, and records for half of the time. The connection stays.
   * @param source How the time of the data is found.
   * @param recording Gets all that comes.
   */
  static void record(TimeSource source, Recording & recording)
  {
    client_->disconnect();
    std::size_t moments = 1; /* in one radio frame */
    std::size_t count = 0;
    client_->onEmg(
      [&recording](const Emg & emg) { recording.emg.push_back({emg.time, Clock::now()}); });
    client_->onInertial([&](const InertialFrame & inertial) {
      if (++count % moments == 0) {
        recording.inertial.push_back({inertial.time, Clock::now()});
      }
    });
    Settings settings = the_settings;
    settings.time_source = source;
    const Clock::time_point start = Clock::now();
    const Error error = client_->connect(settings);
    ASSERT_FALSE(error) << error.message;
    const BaseInfo info = client_->info();
    results_->print(
      "  Base: %s\n  Library of Delsys: %s\n  Inertial data: %.0f Hz\n  Connecting took: %.0f ms",
      info.type.c_str(), info.version.c_str(), info.inertial_rate, between(start, Clock::now()));
    for (const SensorInfo & sensor : info.sensors) {
      results_->print("  %s: %s", sensor.name.c_str(), sensor.mode.c_str());
    }
    std::this_thread::sleep_for(std::chrono::seconds(2));

    moments = static_cast<std::size_t>(std::lround(info.inertial_rate * info.frame_interval));
    ASSERT_GT(moments, 0U) << "no sensor has an inertial sensor in its mode";
    const Report before = client_->report();
    ASSERT_FALSE(client_->startStreaming());
    const Clock::time_point begin = Clock::now();
    const std::clock_t load = std::clock();
    std::this_thread::sleep_for(std::chrono::milliseconds(500 * the_duration));
    results_->print(
      "  Load: %.1f %% of one processor core",
      200.0 * static_cast<double>(std::clock() - load) / CLOCKS_PER_SEC / the_duration);
    const Report after = client_->report();
    const double seconds = between(begin, Clock::now()) / 1000.0;
    ASSERT_FALSE(client_->stopStreaming()); /* after it, nobody writes the lists any more */
    for (std::size_t i = 0; i < after.sensors.size(); ++i) {
      const auto received = after.sensors[i].received - before.sensors.at(i).received;
      recording.rates.push_back(static_cast<double>(received) / seconds);
    }
    ASSERT_GT(recording.emg.size(), 1U);
    ASSERT_GT(recording.inertial.size(), 1U);
  }

  /** @brief Disconnects, and saves the results. */
  static void TearDownTestSuite()
  {
    client_.reset();
    results_.reset();
  }

  static inline std::unique_ptr<Client> client_;   /**< the connection */
  static inline std::unique_ptr<Results> results_; /**< the screen and the files */
  static inline Recording estimates_;              /**< with the time as the library finds it */
  static inline Recording arrivals_;               /**< with the time of the arrival */
};

TEST_F(PerformanceTest, Rate)
{
  results_->begin("RATE", "radio frames that arrived, in both recordings");
  for (const Recording * const recording : {&estimates_, &arrivals_}) {
    for (std::size_t i = 0; i < the_settings.sensors.size(); ++i) {
      const std::string & name = the_settings.sensors[i].name;
      const double rate = recording->rates.at(i);
      results_->print("  %s: %.2f of %.2f per second", name.c_str(), rate, 1000.0 / kPeriod);
      EXPECT_NEAR(rate, 1000.0 / kPeriod, kRateError * 1000.0 / kPeriod) << name;
    }
  }
}

TEST_F(PerformanceTest, JitterOfTheArrival)
{
  results_->begin("JITTER OF THE ARRIVAL", "time between two radio frames from the bridge");
  std::vector<double> intervals;
  for (std::size_t i = 1; i < arrivals_.inertial.size(); ++i) {
    intervals.push_back(between(arrivals_.inertial[i - 1].time, arrivals_.inertial[i].time));
  }
  const Statistics all = results_->add("arrival_interval", intervals, {0.0, 3.0 * kPeriod});
  EXPECT_NEAR(all.mean, kPeriod, kPeriod / 4);
}

TEST_F(PerformanceTest, AgeOfTheData)
{
  results_->begin("AGE OF THE DATA", "from its time to your callback: the bridge and this library");
  EXPECT_LT(results_->add("age", agesOf(estimates_)).p95, kAge);
}

TEST_F(PerformanceTest, LayerOfThisLibrary)
{
  results_->begin("THIS LIBRARY", "bridge to callback: units, filter and calibration");
  EXPECT_LT(results_->add("library", agesOf(arrivals_)).p99, kLibrary);
}

/**
 * @brief Reads the command.
 * @param words The words of it, without the options of GoogleTest.
 * @return False when something is wrong: then it has printed what.
 */
bool readCommand(const std::vector<std::string> & words)
{
  std::vector<std::string> others;
  std::string seconds;
  const std::map<std::string, std::string *> options{
    {"--seconds", &seconds}, {"--save", &the_folder}};
  for (std::size_t i = 0; i < words.size(); ++i) {
    const auto option = options.find(words[i]);
    if (option != options.end() && i + 1 < words.size()) {
      *option->second = words[++i];
    } else if (words[i].front() == '-') {
      std::fprintf(stderr, "%s: only --seconds and --save, with a value.\n", words[i].c_str());
      return false;
    } else {
      others.push_back(words[i]);
    }
  }
  if (!seconds.empty()) {
    the_duration = std::max(1, std::atoi(seconds.c_str()));
  }
  return findSensors(others, the_settings);
}

}  // namespace
}  // namespace delsys_api_client::test

/**
 * @brief Finds the sensors, measures and prints the results.
 * @param argc Number of words of the command.
 * @param argv The words, see the top of this file.
 * @return 0 when all is within the limits.
 */
int main(int argc, char ** argv)
{
  using namespace delsys_api_client;
  testing::InitGoogleTest(&argc, argv); /* takes its own options out */
  if (testing::GTEST_FLAG(list_tests)) {
    return RUN_ALL_TESTS();
  }
  if (!test::readCommand({argv + 1, argv + argc})) {
    return 1;
  }
  return RUN_ALL_TESTS();
}
