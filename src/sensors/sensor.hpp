/**
 * @file sensor.hpp
 * @brief One Trigno: from the numbers of the base to its finished values.
 */

#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

#include "connection/frames.hpp"
#include "sensors/inertial_sensor.hpp"
#include "sensors/layout.hpp"
#include "timing/rate_meter.hpp"

namespace delsys_api_client
{

/**
 * @brief Calculates the values of one sensor. It needs no other sensor.
 *
 * It is not safe for two threads at once: the client has a mutex for all its sensors.
 */
class Sensor
{
public:
  /**
   * @brief Makes the calculations of one sensor.
   * @param settings The settings, checked before.
   * @param index The place of the sensor in Settings::sensors.
   * @param layout Where its values are.
   */
  Sensor(const Settings & settings, std::size_t index, const Layout & layout);

  /**
   * @brief Takes its values of one radio frame. They come in order.
   * @param frame The values of all sensors.
   */
  void take(const RadioFrame & frame);

  /* -- The values of the radio frame that take() got last -- */

  /**
   * @brief Adds its raw EMG.
   * @param frame The values of all sensors.
   * @param emg Gets a channel for each electrode.
   */
  void addEmg(const RadioFrame & frame, Emg & emg) const;

  /**
   * @brief Calculates its inertial values at one moment, and adds them. The moments come in order.
   * @param frame The values of all sensors.
   * @param row The moment, from 0 on.
   * @param inertial Gets the sensor, when it has inertial data and the settings want it.
   */
  void addInertial(const RadioFrame & frame, std::size_t row, InertialFrame & inertial);

  /**
   * @brief Adds its channels that are something else.
   * @param frame The values of all sensors.
   * @param others Gets the channels.
   */
  void addOthers(const RadioFrame & frame, Others & others) const;

  /* -- Calibration -- */

  /**
   * @brief Says if the sensor has a gyroscope in its mode, and the settings want it.
   * @return True when it can be calibrated.
   */
  [[nodiscard]] bool hasGyroscope() const
  {
    return settings_.inertial && layout_.angular_velocity.has_value();
  }

  /**
   * @brief Gives its inertial chips, for the calibration.
   * @return The chips.
   */
  [[nodiscard]] InertialSensor & chips() { return chips_; }

  /**
   * @brief Gives its inertial chips, to look at the calibration.
   * @return The chips.
   */
  [[nodiscard]] const InertialSensor & chips() const { return chips_; }

  /* -- Counting -- */

  /**
   * @brief Counts its radio frames that arrived.
   * @return The number.
   */
  [[nodiscard]] std::uint64_t received() const { return received_; }

  /**
   * @brief Counts how fast its radio frames arrive.
   * @param now The time.
   * @return Radio frames per second, see RateMeter.
   */
  [[nodiscard]] double rate(Clock::time_point now) const { return rate_.rate(now); }

  /**
   * @brief Says when its last radio frame arrived.
   * @return The time; the default one before the first.
   */
  [[nodiscard]] Clock::time_point lastSeen() const { return last_seen_; }

private:
  /**
   * @brief Checks if its radio frame was lost.
   * @param frame The values of all sensors.
   * @return True when nothing came, or only zeros from a sensor that really never shows them.
   */
  [[nodiscard]] bool isLost(const RadioFrame & frame) const;

  /**
   * @brief Reads one channel.
   * @param frame The values of all sensors.
   * @param place Where it is.
   * @return Its values in SI units; NaN for those that are lost.
   */
  [[nodiscard]] std::vector<double> read(const RadioFrame & frame, const Place & place) const;

  /**
   * @brief Reads three axes.
   * @param frame The values of all sensors.
   * @param row The moment. A channel that is slower has the same value at several moments.
   * @param axes Where they are; nothing: the sensor does not have them.
   * @return The values in SI units; NaN when it does not have them.
   */
  [[nodiscard]] Vector3 readAxes(
    const RadioFrame & frame, std::size_t row, const std::optional<Axes> & axes) const;

  Settings settings_;
  std::size_t index_;    /**< see InertialSample::sensor */
  SensorLayout layout_;  /**< where its values are */
  std::size_t moments_;  /**< in one radio frame */
  InertialSensor chips_; /**< the calibration, and the filter */

  bool is_lost_{true}; /**< the last radio frame */
  std::uint64_t received_{0};
  Clock::time_point last_seen_;
  RateMeter rate_; /**< counts the radio frames */
};

}  // namespace delsys_api_client
