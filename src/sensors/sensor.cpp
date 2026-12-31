/**
 * @file sensor.cpp
 * @brief One Trigno: from the numbers of the base to its finished values.
 */

#include "sensors/sensor.hpp"

namespace delsys_api_client
{
Sensor::Sensor(const Settings & settings, std::size_t index, const Layout & layout)
: settings_(settings),
  index_(index),
  layout_(layout.sensors.at(index)),
  moments_(layout.moments),
  chips_(
    "sensor " + settings.sensors.at(index).name, hasGyroscope(),
    layout_.acceleration ? settings.filter : Filter::NONE, settings.magnetometer,
    static_cast<double>(layout.moments) / layout.frame_interval)
{
}

/* -- The values -------------------------------------------------------------------------------- */

bool Sensor::isLost(const RadioFrame & frame) const
{
  bool is_empty = true;
  bool is_zero = true;
  forEachPlace(layout_, [&](const Place & place) {
    for (const double value : frame.channels[place.index]) {
      is_empty = false;
      is_zero = is_zero && value == 0.0;
    }
  });
  return is_empty || (is_zero && layout_.showsLoss());
}

void Sensor::take(const RadioFrame & frame)
{
  is_lost_ = !layout_.is_on || isLost(frame);
  if (!is_lost_) {
    ++received_;
    last_seen_ = frame.arrival;
    rate_.add(frame.arrival, 1);
  }
}

std::vector<double> Sensor::read(const RadioFrame & frame, const Place & place) const
{
  std::vector<double> values = frame.channels[place.index];
  if (is_lost_ || values.empty()) {
    values.assign(place.count, kNaN);
  }
  for (double & value : values) {
    value *= place.scale;
  }
  return values;
}

Vector3 Sensor::readAxes(
  const RadioFrame & frame, std::size_t row, const std::optional<Axes> & axes) const
{
  Vector3 vector{kNaN, kNaN, kNaN};
  for (std::size_t i = 0; axes && i < vector.size(); ++i) {
    const Place & place = (*axes)[i];
    const std::vector<double> & values = frame.channels[place.index];
    if (!values.empty()) {
      vector[i] = values[row * place.count / moments_] * place.scale;
    }
  }
  return vector;
}

void Sensor::addEmg(const RadioFrame & frame, Emg & emg) const
{
  for (std::size_t i = 0; i < layout_.emg.size(); ++i) {
    const Place & place = layout_.emg[i];
    emg.channels.push_back({index_, i, place.rate, read(frame, place)});
  }
}

void Sensor::addOthers(const RadioFrame & frame, Others & others) const
{
  for (const OtherPlace & other : layout_.others) {
    others.channels.push_back(
      {index_, other.channel, other.kind, other.place.rate, read(frame, other.place)});
  }
}

void Sensor::addInertial(const RadioFrame & frame, std::size_t row, InertialFrame & inertial)
{
  if (!settings_.inertial || !layout_.isInertial()) {
    return;
  }
  InertialSample & values = inertial.sensors.emplace_back();
  values.sensor = index_;
  if (is_lost_) {
    return; /* the number of the next one shows how many are lost */
  }
  values.acceleration = readAxes(frame, row, layout_.acceleration);
  values.angular_velocity = readAxes(frame, row, layout_.angular_velocity);
  values.magnetic_field = readAxes(frame, row, layout_.magnetic_field);
  chips_.finish(frame.counter * moments_ + row, values);
}

}  // namespace delsys_api_client
