/**
 * @file types.cpp
 * @brief The check of the settings.
 */

#include "delsys_api_client/types.hpp"

#include <cmath>
#include <set>
#include <utility>

#include "client/critical.hpp"

namespace delsys_api_client
{
namespace
{

using std::chrono::milliseconds;

constexpr int kSockets = 4;            /**< BNC sockets of a Centro */
constexpr int kLongestThroughput = 16; /**< of the library of Delsys */
constexpr double kSame = 1e-9;         /**< two settings are the same number */

/**
 * @brief Makes the error of a setting.
 * @param text Its name, and what is possible.
 * @return The error.
 */
Error bad(std::string text)
{
  return {ErrorCode::BAD_SETTINGS, std::move(text)};
}

/**
 * @brief Checks the list of sensors.
 * @param sensors The list.
 * @return An error, or nothing.
 */
Error checkSensors(const std::vector<SensorSettings> & sensors)
{
  std::set<std::string> names;
  std::set<int> numbers;
  for (const SensorSettings & sensor : sensors) {
    if (sensor.name.empty()) {
      return bad("sensors: each sensor needs a name.");
    }
    if (sensor.number < 1) {
      return bad(
        "sensors: the number of " + sensor.name +
        " must be the one that it was paired with, from 1 on.");
    }
    if (!names.insert(sensor.name).second) {
      return bad("sensors: the name " + sensor.name + " is there twice.");
    }
    if (!numbers.insert(sensor.number).second) {
      return bad("sensors: the number " + std::to_string(sensor.number) + " is there twice.");
    }
  }
  return {};
}

/**
 * @brief Checks how the base is reached.
 * @param settings The settings.
 * @return An error, or nothing.
 */
Error checkBase(const Settings & settings)
{
  if (settings.api_folder.empty()) {
    return bad("api_folder must be the folder that tools/build_bridge.sh has made.");
  }
  const std::pair<const char *, const std::string *> files[] = {
    {"key_file", &settings.key_file}, {"license_file", &settings.license_file}};
  for (const auto & [name, file] : files) {
    if (file->empty()) {
      return bad(std::string(name) + " must be the name of the file that Delsys has given you.");
    }
  }
  if (settings.connect_timeout <= milliseconds(0) || settings.end_timeout <= milliseconds(0)) {
    return bad("connect_timeout and end_timeout must be more than 0.");
  }
  if (settings.lost_timeout <= milliseconds(0)) {
    return bad("lost_timeout must be more than 0.");
  }
  if (
    settings.calibration_duration < milliseconds(500) ||
    settings.calibration_duration > milliseconds(30000)) {
    return bad("calibration_duration must be 0.5 to 30 s.");
  }
  if (settings.magnetometer && settings.filter == Filter::COMPLEMENTARY) {
    return bad("magnetometer needs the filter VQF.");
  }
  if (settings.frame_throughput < 1 || settings.frame_throughput > kLongestThroughput) {
    return bad("frame_throughput must be 1 to 16.");
  }
  return {};
}

/**
 * @brief Checks the triggers and the sync output.
 * @param settings The settings.
 * @return An error, or nothing.
 */
Error checkSockets(const Settings & settings)
{
  struct Use
  {
    const char * name;
    bool enabled;
    int socket;
    double volts;
    bool is_input;
  };
  const TriggerSettings & trigger = settings.trigger;
  const SyncOutputSettings & sync = settings.sync_output;
  const auto use = [](const char * name, const TriggerLine & line, bool is_input) {
    return Use{name, line.enabled, line.socket, line.volts, is_input};
  };
  const Use uses[] = {
    use("trigger.start", trigger.start, true),
    use("trigger.stop", trigger.stop, true),
    use("trigger.start_output", trigger.start_output, false),
    use("trigger.stop_output", trigger.stop_output, false),
    {"sync_output", sync.enabled, sync.socket, sync.volts, false},
  };
  for (const Use & one : uses) {
    const std::string name = one.name;
    if (one.socket < 1 || one.socket > kSockets) {
      return bad(name + ".socket must be 1 to 4.");
    }
    if (!(std::abs(one.volts - 3.3) < kSame || std::abs(one.volts - 5.0) < kSame)) {
      return bad(name + ".volts must be 3.3 or 5.");
    }
    for (const Use & other : uses) {
      const bool can_share = one.is_input && other.is_input;
      if (
        &one != &other && one.enabled && other.enabled && one.socket == other.socket &&
        !can_share) {
        return bad(
          name + " and " + other.name + " have the same socket. Only the two trigger inputs can " +
          "share one.");
      }
    }
  }
  if (sync.rate != 37 && sync.rate != 74 && sync.rate != 148) {
    return bad("sync_output.rate must be 37, 74 or 148.");
  }
  return {};
}

/**
 * @brief Checks the analog inputs.
 * @param analog Their settings.
 * @return An error, or nothing.
 */
Error checkAnalog(const AnalogSettings & analog)
{
  const std::size_t count = analog.inputs.size();
  if (analog.microphone && count != 1) {
    return bad("analog.microphone needs exactly one of analog.inputs: its name.");
  }
  if (count != 0 && count != 1 && count != 2 && count != 4 && count != 6) {
    return bad("analog.inputs must have 1, 2, 4 or 6 entries, or none.");
  }
  std::set<std::string> names;
  for (const AnalogInput & input : analog.inputs) {
    if (input.name.empty() || !names.insert(input.name).second) {
      return bad("analog.inputs: each one needs a name of its own.");
    }
    bool is_known = analog.microphone;
    for (const double range : {10.0, 5.0, 1.0, 0.1}) {
      is_known = is_known || std::abs(input.range - range) < kSame;
    }
    if (!is_known) {
      return bad("analog.inputs: the range of " + input.name + " must be 10, 5, 1 or 0.1.");
    }
  }
  return {};
}

}  // namespace

Error check(const Settings & settings)
{
  std::vector<std::string> names;
  for (const SensorSettings & sensor : settings.sensors) {
    names.push_back(sensor.name);
  }
  Error error = checkBase(settings);
  error = error ? error : checkSensors(settings.sensors);
  error = error ? error : checkSockets(settings);
  error = error ? error : checkAnalog(settings.analog);
  return error ? error : checkCritical(settings.critical, names);
}

}  // namespace delsys_api_client
