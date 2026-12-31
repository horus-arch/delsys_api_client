/**
 * @file sensors.hpp
 * @brief Chooses the sensors for a test with hardware.
 */

#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include "delsys_api_client/client.hpp"

namespace delsys_api_client::test
{

/**
 * @brief Checks if a mode has all that the tests look at.
 * @param mode Its text.
 * @return True with raw EMG, the accelerometer and the gyroscope.
 */
inline bool hasAll(const std::string & mode)
{
  const auto has = [&mode](const char * part) { return mode.find(part) != std::string::npos; };
  return has("EMG raw") && has("ACC") && has("GYRO");
}

/**
 * @brief Makes the settings for the sensors of the command, or for all that are on.
 * @param words The numbers of the sensors.
 * @param settings Gets the sensors. One keeps its mode when it has all that the tests look at, and
 * gets the first one that has it otherwise.
 * @return False without a sensor: then it has printed why.
 */
inline bool findSensors(const std::vector<std::string> & words, Settings & settings)
{
  BaseInfo found;
  Client client;
  if (const Error error = client.scan(settings, found); error) {
    std::fprintf(stderr, "%s\n", error.message.c_str());
    return false;
  }
  std::vector<int> numbers;
  for (const std::string & word : words) {
    numbers.push_back(std::atoi(word.c_str()));
  }
  if (numbers.empty()) {
    for (const SensorInfo & info : found.sensors) {
      numbers.push_back(info.number);
    }
  }
  std::printf("%zu sensors:\n", numbers.size());
  for (const int number : numbers) {
    SensorSettings & sensor = settings.sensors.emplace_back();
    sensor.name = "sensor_" + std::to_string(number);
    sensor.number = number;
    const auto info = std::find_if(
      found.sensors.begin(), found.sensors.end(),
      [number](const SensorInfo & one) { return one.number == number; });
    if (info == found.sensors.end()) {
      continue; /* connect() says that it is missing */
    }
    const auto mode = std::find_if(info->modes.begin(), info->modes.end(), hasAll);
    sensor.mode = hasAll(info->mode) || mode == info->modes.end() ? info->mode : *mode;
    std::printf("  %s: %s\n", sensor.name.c_str(), sensor.mode.c_str());
  }
  return !numbers.empty();
}

}  // namespace delsys_api_client::test
