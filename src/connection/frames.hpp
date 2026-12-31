/**
 * @file frames.hpp
 * @brief From the messages of the bridge to radio frames with a number, without a gap.
 */

#pragma once

#include <cstddef>
#include <cstdint>
#include <deque>
#include <optional>
#include <vector>

#include "connection/messages.hpp"
#include "sensors/layout.hpp"

namespace delsys_api_client
{

/** @brief What all sensors have sent in one radio frame. */
struct RadioFrame
{
  std::uint64_t counter{0}; /**< its number, from 0 on */
  Clock::time_point arrival;
  std::size_t later{0};                      /**< how many came after it in the same message */
  std::vector<std::vector<double>> channels; /**< see Layout; empty: nothing came */
};

/** @brief Takes the messages apart, and counts the radio frames, also those that are missing. */
class Frames
{
public:
  /**
   * @brief Begins to count.
   * @param layout Where the values are.
   */
  explicit Frames(const Layout & layout);

  /**
   * @brief Takes a message.
   * @param message One radio frame, several, or none: then it has only analog inputs.
   * @param arrival When it arrived.
   */
  void add(FrameMessage message, Clock::time_point arrival);

  /**
   * @brief Gives the next radio frame. One that is missing has no values in it. After a gap of more
   * than 1 s the older ones of it are only counted.
   * @return The oldest one, or nothing.
   */
  std::optional<RadioFrame> next();

private:
  /**
   * @brief Counts the radio frames in a message.
   * @param message The message.
   * @return The number, by the channel with the most values.
   */
  [[nodiscard]] std::size_t countIn(const FrameMessage & message) const;

  /**
   * @brief Finds out how many radio frames are missing before a message. Only its time shows it.
   *
   * No document says what these times count from, or that they rise without a break. So they are
   * compared with the clock of this computer, and when they do not fit, nothing is missing.
   * @param message The message.
   * @param frames The radio frames in it.
   * @param arrival When it arrived.
   * @return The number.
   */
  std::uint64_t missing(
    const FrameMessage & message, std::size_t frames, Clock::time_point arrival);

  /**
   * @brief Adds a radio frame.
   * @param arrival When it arrived.
   * @param later How many come after it in the same message.
   * @return The new one, without values.
   */
  RadioFrame & append(Clock::time_point arrival, std::size_t later);

  double interval_;                /**< time between two radio frames [s] */
  std::uint64_t longest_gap_;      /**< in radio frames, see next() */
  std::vector<std::size_t> sizes_; /**< for each channel: its values in one frame; 0: not used */
  std::deque<RadioFrame> frames_;
  std::uint64_t counter_{0}; /**< of the next one */
  double last_time_{kNaN};   /**< of the last one, on the clock of the base [s] */
  Clock::time_point last_arrival_;
};

}  // namespace delsys_api_client
