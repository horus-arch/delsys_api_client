/**
 * @file frames_test.cpp
 * @brief Radio frames get a number, also those that are missing.
 */

#include "connection/frames.hpp"

#include <gtest/gtest.h>

#include <chrono>
#include <cstddef>

namespace delsys_api_client::test
{
namespace
{

constexpr double kInterval = 0.01; /**< in these tests [s] */

/** @brief One sensor with a channel of 4 values and one of 1, and an analog input. */
Layout layoutOf()
{
  Layout layout;
  layout.frame_interval = kInterval;
  layout.channels = 3;
  SensorLayout & sensor = layout.sensors.emplace_back();
  sensor.is_on = true;
  sensor.emg.push_back({0, 4, 400.0, 1.0});
  sensor.others.push_back({{1, 1, 100.0, 1.0}, 1, ChannelKind::OTHER});
  layout.analog = {2};
  return layout;
}

/** @brief Gives messages with the time of the base and of this computer. */
class FramesTest : public testing::Test
{
protected:
  /** @brief Gives some radio frames at once. Both times are in s. */
  void add(double base, double arrival, std::size_t frames = 1)
  {
    FrameMessage message;
    message.channels = {
      {base, std::vector<double>(4 * frames, 1.0)}, {base, std::vector<double>(frames, 2.0)}, {}};
    for (std::size_t i = 0; i < 4 * frames; ++i) {
      message.channels[0].values[i] = static_cast<double>(i);
    }
    frames_.add(message, at(arrival));
  }

  static Clock::time_point at(double seconds)
  {
    return Clock::time_point(
      std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(seconds)));
  }

  /** @brief Takes all out: the counter of each, negative when it has no values. */
  std::vector<int> take()
  {
    std::vector<int> counters;
    while (const std::optional<RadioFrame> frame = frames_.next()) {
      const int counter = static_cast<int>(frame->counter);
      counters.push_back(frame->channels.at(0).empty() ? -counter : counter);
    }
    return counters;
  }

  Frames frames_{layoutOf()};
};

TEST_F(FramesTest, TheyAreCounted)
{
  add(100.0, 5.0);
  add(100.0 + kInterval, 5.01);
  EXPECT_EQ(take(), (std::vector<int>{0, 1}));
}

TEST_F(FramesTest, SeveralInOneMessageAreTakenApart)
{
  add(100.0, 5.0, 2);
  const std::optional<RadioFrame> first = frames_.next();
  const std::optional<RadioFrame> second = frames_.next();
  ASSERT_TRUE(first && second);
  EXPECT_EQ(first->later, 1U);
  EXPECT_EQ(second->later, 0U);
  EXPECT_EQ(first->channels[0], (std::vector<double>{0.0, 1.0, 2.0, 3.0}));
  EXPECT_EQ(second->channels[0], (std::vector<double>{4.0, 5.0, 6.0, 7.0}));
  EXPECT_EQ(second->channels[1].size(), 1U);
  add(100.0 + 2 * kInterval, 5.02);
  EXPECT_EQ(take(), std::vector<int>{2}) << "nothing is missing";
}

TEST_F(FramesTest, AGapIsFilled)
{
  add(100.0, 5.0);
  add(100.0 + 4 * kInterval, 5.04);
  EXPECT_EQ(take(), (std::vector<int>{0, -1, -2, -3, 4}));
}

TEST_F(FramesTest, OfALongGapOnlyTheLastSecondIsGiven)
{
  add(100.0, 5.0);
  add(103.0, 8.0);
  const std::vector<int> counters = take();
  ASSERT_EQ(counters.size(), 102U);
  EXPECT_EQ(counters[1], -200);
  EXPECT_EQ(counters.back(), 300);
}

TEST_F(FramesTest, ATimeThatDoesNotFitIsNoGap)
{
  add(100.0, 5.0);
  add(200.0, 5.01);
  add(50.0, 5.02);
  add(kNaN, 5.03);
  EXPECT_EQ(take(), (std::vector<int>{0, 1, 2, 3}));
}

TEST_F(FramesTest, AChannelWithAnotherNumberOfValuesIsMissing)
{
  FrameMessage message;
  message.channels = {{1.0, {1.0, 2.0, 3.0}}, {1.0, {5.0}}, {}};
  frames_.add(message, at(5.0));
  const std::optional<RadioFrame> frame = frames_.next();
  ASSERT_TRUE(frame);
  EXPECT_TRUE(frame->channels[0].empty());
  EXPECT_EQ(frame->channels[1], std::vector<double>{5.0});
}

TEST_F(FramesTest, OnlyAnalogInputsAreNoRadioFrame)
{
  FrameMessage message;
  message.channels = {{}, {}, {1.0, {1.0, 2.0}}};
  frames_.add(message, at(5.0));
  EXPECT_FALSE(frames_.next());
}

}  // namespace
}  // namespace delsys_api_client::test
