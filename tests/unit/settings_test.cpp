/**
 * @file settings_test.cpp
 * @brief Settings that are not possible are refused with their name.
 */

#include <gtest/gtest.h>

#include <string>

#include "delsys_api_client/types.hpp"

namespace delsys_api_client
{
namespace
{

using std::chrono::milliseconds;

/** @brief Settings with the files of Delsys and two sensors. */
Settings good()
{
  Settings settings;
  settings.api_folder = "~/delsys/bridge";
  settings.key_file = "~/delsys/key";
  settings.license_file = "~/delsys/licence";
  settings.sensors = {{"right_thigh", 1, ""}, {"right_shank", 16, "EMG raw"}};
  return settings;
}

TEST(Settings, TheDefaultsArePossibleWithTheFiles)
{
  EXPECT_FALSE(check(good()));
  Settings settings = good();
  settings.sensors.clear();
  EXPECT_FALSE(check(settings)) << "scan() needs no sensor";
}

TEST(Settings, AWrongOneIsNamed)
{
  const auto refuses = [](auto change, const std::string & name) {
    Settings settings = good();
    change(settings);
    const Error error = check(settings);
    EXPECT_EQ(error.code, ErrorCode::BAD_SETTINGS) << name;
    EXPECT_EQ(error.message.rfind(name, 0), 0U) << error.message;
  };
  refuses([](Settings & s) { s.api_folder.clear(); }, "api_folder must be");
  refuses([](Settings & s) { s.key_file.clear(); }, "key_file must be");
  refuses([](Settings & s) { s.license_file.clear(); }, "license_file must be");
  refuses([](Settings & s) { s.connect_timeout = milliseconds(0); }, "connect_timeout and");
  refuses([](Settings & s) { s.frame_throughput = 0; }, "frame_throughput must be");
  refuses([](Settings & s) { s.trigger.stop.socket = 5; }, "trigger.stop.socket must be");
  refuses([](Settings & s) { s.trigger.start_output.volts = 4.0; }, "trigger.start_output.volts");
  refuses([](Settings & s) { s.sync_output.rate = 100; }, "sync_output.rate must be");
  refuses([](Settings & s) { s.analog.inputs.resize(3); }, "analog.inputs must have");
  refuses([](Settings & s) { s.analog.microphone = true; }, "analog.microphone needs");
  refuses([](Settings & s) { s.analog.inputs = {{"a"}, {"a"}}; }, "analog.inputs: each one");
  refuses([](Settings & s) { s.analog.inputs = {{"a", 2.0}}; }, "analog.inputs: the range of a");
  refuses([](Settings & s) { s.lost_timeout = milliseconds(0); }, "lost_timeout must be");
  refuses(
    [](Settings & s) {
      s.magnetometer = true;
      s.filter = Filter::COMPLEMENTARY;
    },
    "magnetometer needs the filter");
  refuses(
    [](Settings & s) { s.calibration_duration = milliseconds(100); }, "calibration_duration must");
  refuses([](Settings & s) { s.critical = {"head"}; }, "critical must be");
  refuses([](Settings & s) { s.critical = {"none", "right_shank"}; }, "critical must be");
  refuses([](Settings & s) { s.critical.clear(); }, "critical must be");
}

TEST(Settings, SomeOfTheSensorsCanBeCritical)
{
  Settings settings = good();
  settings.critical = {"right_shank"};
  EXPECT_FALSE(check(settings));
  settings.critical = {"none"};
  EXPECT_FALSE(check(settings));
}

TEST(Settings, AWrongSensorIsNamed)
{
  const auto refuses = [](auto change, const std::string & word) {
    Settings settings = good();
    change(settings.sensors[1]);
    const Error error = check(settings);
    EXPECT_EQ(error.code, ErrorCode::BAD_SETTINGS) << word;
    EXPECT_NE(error.message.find(word), std::string::npos) << error.message;
  };
  refuses([](SensorSettings & s) { s.name.clear(); }, "needs a name");
  refuses([](SensorSettings & s) { s.name = "right_thigh"; }, "right_thigh is there twice");
  refuses([](SensorSettings & s) { s.number = 0; }, "right_shank must be the one");
  refuses([](SensorSettings & s) { s.number = 1; }, "number 1 is there twice");
}

TEST(Settings, OnlyTheTwoTriggerInputsCanShareASocket)
{
  Settings settings = good();
  settings.trigger.start = {true, 2};
  settings.trigger.stop = {true, 2};
  EXPECT_FALSE(check(settings));
  settings.sync_output = {true, 2};
  EXPECT_NE(check(settings).message.find("have the same socket"), std::string::npos);
  settings.sync_output.enabled = false;
  EXPECT_FALSE(check(settings)) << "it is not used";
}

}  // namespace
}  // namespace delsys_api_client
