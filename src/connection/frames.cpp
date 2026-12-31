/**
 * @file frames.cpp
 * @brief From the messages of the bridge to radio frames with a number, without a gap.
 */

#include "connection/frames.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <utility>

namespace delsys_api_client
{
namespace
{

constexpr double kLongestGiven = 1.0; /**< so much of a gap is given as lost radio frames [s] */
constexpr double kSlack = 0.5; /**< a message can be so much late, or the one before it [s] */

}  // namespace

Frames::Frames(const Layout & layout)
: interval_(layout.frame_interval),
  longest_gap_(static_cast<std::uint64_t>(std::ceil(kLongestGiven / interval_))),
  sizes_(layout.channels, 0)
{
  for (const SensorLayout & sensor : layout.sensors) {
    forEachPlace(sensor, [this](const Place & place) { sizes_.at(place.index) = place.count; });
  }
}

void Frames::add(FrameMessage message, Clock::time_point arrival)
{
  message.channels.resize(sizes_.size());
  const std::size_t frames = countIn(message);
  if (frames == 0) {
    return;
  }
  const std::uint64_t gap = missing(message, frames, arrival);
  const std::uint64_t given = std::min(gap, longest_gap_);
  counter_ += gap - given;
  for (std::uint64_t i = 0; i < given; ++i) {
    append(arrival, static_cast<std::size_t>(given - i) - 1 + frames);
  }
  for (std::size_t frame = 0; frame < frames; ++frame) {
    RadioFrame & one = append(arrival, frames - 1 - frame);
    for (std::size_t channel = 0; channel < sizes_.size(); ++channel) {
      const std::vector<double> & values = message.channels[channel].values;
      const std::size_t size = sizes_[channel];
      if (
        size > 0 && values.size() == size * frames) { /* otherwise it is not known which are lost */
        const auto begin = values.begin() + static_cast<std::ptrdiff_t>(frame * size);
        one.channels[channel].assign(begin, begin + static_cast<std::ptrdiff_t>(size));
      }
    }
  }
}

std::optional<RadioFrame> Frames::next()
{
  if (frames_.empty()) {
    return std::nullopt;
  }
  RadioFrame frame = std::move(frames_.front());
  frames_.pop_front();
  return frame;
}

std::size_t Frames::countIn(const FrameMessage & message) const
{
  std::size_t frames = 0;
  for (std::size_t i = 0; i < sizes_.size(); ++i) {
    const std::size_t values = message.channels[i].values.size();
    if (sizes_[i] > 0 && values > 0) {
      frames = std::max({frames, values / sizes_[i], std::size_t{1}});
    }
  }
  return frames;
}

std::uint64_t Frames::missing(
  const FrameMessage & message, std::size_t frames, Clock::time_point arrival)
{
  double time = kNaN;
  for (std::size_t i = 0; i < sizes_.size(); ++i) {
    if (sizes_[i] > 0 && !message.channels[i].values.empty()) {
      time = std::fmin(time, message.channels[i].time); /* the one that is not NaN */
    }
  }
  const double steps = std::round((time - last_time_) / interval_); /* 1: none */
  const double gap = (steps - 1.0) * interval_;
  const double passed = std::chrono::duration<double>(arrival - last_arrival_).count();
  const bool is_first = counter_ == 0;
  last_time_ = time + static_cast<double>(frames - 1) * interval_;
  last_arrival_ = arrival;
  if (is_first) {
    return 0;
  }
  if (!(steps >= 1.0 && gap <= passed + kSlack)) { /* also for NaN */
    return 0;
  }
  return static_cast<std::uint64_t>(steps) - 1;
}

RadioFrame & Frames::append(Clock::time_point arrival, std::size_t later)
{
  RadioFrame & frame = frames_.emplace_back();
  frame.counter = counter_++;
  frame.arrival = arrival;
  frame.later = later;
  frame.channels.resize(sizes_.size());
  return frame;
}

}  // namespace delsys_api_client
