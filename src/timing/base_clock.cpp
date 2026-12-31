/**
 * @file base_clock.cpp
 * @brief Finds the time of each radio frame.
 */

#include "timing/base_clock.hpp"

#include <algorithm>
#include <chrono>

namespace delsys_api_client
{

BaseClock::BaseClock(double interval, TimeSource source)
: interval_(std::chrono::round<Clock::duration>(std::chrono::duration<double>(interval))),
  clock_(source)
{
}

Span BaseClock::spanOf(std::uint64_t counter, Clock::time_point arrival, std::size_t later)
{
  const std::uint64_t steps = last_ ? counter - counter_ : 1;
  Span span;
  span.end = clock_.stamp(
    interval_ * static_cast<Clock::rep>(steps), arrival,
    interval_ * static_cast<Clock::rep>(later));
  span.begin = span.end - interval_;
  if (last_) {
    span.begin = std::max(span.begin, *last_);
  }
  last_ = span.end;
  counter_ = counter;
  return span;
}

}  // namespace delsys_api_client
