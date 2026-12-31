/**
 * @file layout.hpp
 * @brief Where the values of each sensor are in the data. The base says it, see Base.
 *
 * The base gives a list of channels for each radio frame, first those of all sensors, then the
 * analog inputs. Each channel of a sensor has the same number of values in each radio frame.
 */

#pragma once

#include <array>
#include <cstddef>
#include <optional>
#include <vector>

#include "delsys_api_client/types.hpp"

namespace delsys_api_client
{

/** @brief Where one channel is. */
struct Place
{
  std::size_t index{0}; /**< its place in RadioFrame::channels */
  std::size_t count{0}; /**< its values in one radio frame */
  double rate{0.0};     /**< its values per second [Hz] */
  double scale{1.0};    /**< to SI units */
};

using Axes = std::array<Place, 3>; /**< x, y and z of one part of the inertial sensor */

/** @brief One channel for Others. */
struct OtherPlace
{
  Place place;
  std::size_t channel{0}; /**< its place in SensorInfo::channels */
  ChannelKind kind{ChannelKind::OTHER};
};

/** @brief Where the values of one sensor are. */
struct SensorLayout
{
  bool is_on{false};                    /**< false: it has none */
  std::vector<Place> emg;               /**< raw EMG */
  std::optional<Axes> acceleration;     /**< nothing: not in this mode */
  std::optional<Axes> angular_velocity; /**< the same */
  std::optional<Axes> magnetic_field;   /**< the same */
  std::vector<OtherPlace> others;       /**< the rest */

  /** @brief True when the sensor gives inertial data. */
  [[nodiscard]] bool isInertial() const
  {
    return acceleration || angular_velocity || magnetic_field;
  }

  /**
   * @brief True when all of its values are 0 only when the radio has lost them. A load cell or a
   * foot switch can really be 0 for long.
   */
  [[nodiscard]] bool showsLoss() const { return !emg.empty() || isInertial(); }
};

/** @brief Where all values are. */
struct Layout
{
  double frame_interval{0.0}; /**< time between two radio frames [s] */
  std::size_t channels{0};    /**< in one radio frame, also those that are not used */
  std::size_t moments{0};     /**< of Inertial in one radio frame: those of the fastest one */
  std::vector<SensorLayout> sensors; /**< in the order of Settings::sensors */
  std::vector<std::size_t> analog; /**< places of the analog inputs, in the order of the settings */
  double analog_rate{0.0};         /**< of each analog input [Hz] */
};

/**
 * @brief Calls a function for each channel of a sensor that is used.
 * @param sensor Where its values are.
 * @param use Gets each Place.
 */
template <typename Function>
void forEachPlace(const SensorLayout & sensor, const Function & use)
{
  for (const Place & place : sensor.emg) {
    use(place);
  }
  for (const std::optional<Axes> * axes :
       {&sensor.acceleration, &sensor.angular_velocity, &sensor.magnetic_field}) {
    for (std::size_t i = 0; *axes && i < (*axes)->size(); ++i) {
      use((**axes)[i]);
    }
  }
  for (const OtherPlace & other : sensor.others) {
    use(other.place);
  }
}

}  // namespace delsys_api_client
