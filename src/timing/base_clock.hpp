/**
 * @file base_clock.hpp
 * @brief Finds the time of each radio frame.
 */

#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>

#include "delsys_api_client/types.hpp"
#include "timing/sample_clock.hpp"

namespace delsys_api_client
{

/** @brief When the values of one radio frame were measured: after `begin`, until `end`. */
struct Span
{
  Clock::time_point begin; /**< the end of the frame before it */
  Clock::time_point end;   /**< the time of its last value */
};

/** @brief Gives each radio frame its time. */
class BaseClock
{
public:
  /**
   * @brief Makes the clock. The first radio frame starts it.
   * @param interval Time between two radio frames [s].
   * @param source How it finds the time.
   */
  BaseClock(double interval, TimeSource source);

  /**
   * @brief Finds the time of a radio frame.
   * @param counter Its number. They come in order.
   * @param arrival When it arrived.
   * @param later How many radio frames came after it in the same message.
   * @return Its time. It ends after the one before it.
   */
  Span spanOf(std::uint64_t counter, Clock::time_point arrival, std::size_t later = 0);

private:
  Clock::duration interval_; /**< time between two radio frames */
  SampleClock clock_;
  std::uint64_t counter_{0};              /**< of the last radio frame */
  std::optional<Clock::time_point> last_; /**< its end */
};

}  // namespace delsys_api_client
