/**
 * @file base.hpp
 * @brief Finds the sensors of the base, gets them ready, and finds out where their values are.
 */

#pragma once

#include <chrono>
#include <cstddef>
#include <functional>
#include <string>
#include <vector>

#include "connection/bridge.hpp"
#include "sensors/layout.hpp"

namespace delsys_api_client
{

/** @brief Asks the base, and tells it what to do. The bridge must be open. */
class Base
{
public:
  /**
   * @brief Begins to work with a base.
   * @param bridge The connection; it must live longer.
   * @param settings The settings, checked before.
   */
  Base(Bridge & bridge, Settings settings);

  /**
   * @brief Looks for the base and all of its sensors.
   * @return NOT_FOUND, NOT_ALLOWED or another error, or nothing.
   */
  Error find();

  /**
   * @brief Gives each sensor of the settings its mode, and finds out where its values are. It needs
   * find().
   * @return SENSORS_MISSING, WRONG_ANSWER or another error, or nothing.
   */
  Error setUp();

  /**
   * @brief Starts the data.
   * @return An error, or nothing.
   */
  Error start();

  /**
   * @brief Pairs a sensor, and waits for the person who must press its button. It needs find().
   * @param number The number; 0: the first of the settings that is not found.
   * @param duration Longest wait for the person.
   * @param replace True: also when a sensor has the number.
   * @param on_waiting See Client::pairSensor().
   * @return PLACE_TAKEN, NOT_PAIRED or another error, or nothing.
   */
  Error pair(
    int number, std::chrono::milliseconds duration, bool replace,
    const std::function<void(int)> & on_waiting);

  /**
   * @brief Says where the values are, after setUp().
   * @return The layout.
   */
  [[nodiscard]] const Layout & layout() const { return layout_; }

  /**
   * @brief Says what the base and its sensors are.
   * @return What it has said until now, also after an error. After find() all sensors that it has
   * found, after setUp() those of the settings.
   */
  [[nodiscard]] const BaseInfo & info() const { return info_; }

  /**
   * @brief Says what a person should know, although setUp() has worked.
   * @return The sentences.
   */
  [[nodiscard]] const std::vector<std::string> & warnings() const { return warnings_; }

private:
  /**
   * @brief Finds the sensors of the settings among those that the base has found.
   * @param request Gets the sensors and their modes.
   * @return An error, or nothing.
   */
  Error chooseSensors(PrepareRequest & request);

  /**
   * @brief Checks that the base can do what the settings want beside its sensors.
   * @param request Gets the triggers, the sync output and the analog inputs.
   * @return BAD_SETTINGS, or nothing.
   */
  Error chooseSockets(PrepareRequest & request) const;

  /**
   * @brief Finds out where the values of a sensor are.
   * @param index The place of the sensor in the settings.
   * @param ready What the base says about it.
   * @return An error, or nothing.
   */
  Error locate(std::size_t index, const ReadySensor & ready);

  /**
   * @brief Sorts one channel: raw EMG, inertial data, or something else.
   * @param index The place of the sensor in the settings.
   * @param channel What the base says about it.
   * @return An error, or nothing.
   */
  Error sort(std::size_t index, const ReadyChannel & channel);

  /**
   * @brief Finds out how many values a channel has in one radio frame.
   * @param channel What the base says about it.
   * @param count Gets the number.
   * @return True when it is the same for each radio frame.
   */
  bool countValues(const ReadyChannel & channel, std::size_t & count);

  /**
   * @brief Finds what is strange, but no error.
   * @param index The place of the sensor in the settings.
   */
  void findWarnings(std::size_t index);

  Bridge & bridge_;
  Settings settings_;
  BaseKind kind_{BaseKind::OTHER};
  std::vector<FoundSensor> found_; /**< all sensors that it has found */
  Layout layout_;
  BaseInfo info_;
  std::vector<std::string> warnings_;
};

}  // namespace delsys_api_client
