/**
 * @file sensor_test.cpp
 * @brief Tests the calculations of one sensor: units, lost data, calibration and orientation.
 */

#include "sensors/sensor.hpp"

#include <gtest/gtest.h>

#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

namespace delsys_api_client::test
{
namespace
{

constexpr double kRate = 100.0;          /**< moments per second in these tests [Hz] */
constexpr double kGravity = 9.80665;     /**< one g [m/s^2] */
constexpr std::size_t kAcceleration = 1; /**< its first channel; the EMG is 0 */
constexpr std::size_t kGyroscope = 4;    /**< the same */
constexpr std::size_t kMagnetometer = 7; /**< the same */
constexpr std::size_t kChannels = 10;    /**< all of them */

/** @brief Settings with one filter. */
Settings with(Filter filter)
{
  Settings settings;
  settings.sensors.resize(1);
  settings.sensors[0].name = "right_foot";
  settings.filter = filter;
  return settings;
}

/** @brief Three channels, one after the other. */
Axes axesFrom(std::size_t first, double scale)
{
  return {
    Place{first, 1, kRate, scale}, Place{first + 1, 1, kRate, scale},
    Place{first + 2, 1, kRate, scale}};
}

/** @brief A sensor with one electrode, ACC in g and GYRO and MAG in SI units. */
SensorLayout layoutOf()
{
  SensorLayout layout;
  layout.is_on = true;
  layout.emg = {Place{0, 2, 2.0 * kRate, 1e-3}};
  layout.acceleration = axesFrom(kAcceleration, kGravity);
  layout.angular_velocity = axesFrom(kGyroscope, 1.0);
  layout.magnetic_field = axesFrom(kMagnetometer, 1e-6);
  return layout;
}

/** @brief Finds the heading of a sensor that lies flat [rad]. */
double headingOf(const Quaternion & q)
{
  return 2.0 * std::atan2(q[3], q[0]);
}

/** @brief Finds how far the vertical of a sensor is from up [rad]. */
double tiltOf(const Quaternion & q)
{
  return 2.0 * std::atan2(std::hypot(q[1], q[2]), std::hypot(q[0], q[3]));
}

/** @brief Checks that two vectors are the same. */
void expectSame(const Vector3 & a, const Vector3 & b)
{
  for (std::size_t i = 0; i < a.size(); ++i) {
    EXPECT_NEAR(a[i], b[i], 1e-5) << "axis " << i;
  }
}

/** @brief One sensor. */
class SensorTest : public testing::Test
{
protected:
  /** @brief Makes the sensor. */
  void make(const Settings & settings, const SensorLayout & sensor = layoutOf())
  {
    Layout layout;
    layout.frame_interval = 1.0 / kRate;
    layout.channels = kChannels;
    layout.moments = 1;
    layout.sensors.push_back(sensor);
    sensor_ = std::make_unique<Sensor>(settings, 0, layout);
    counter_ = 0;
  }

  /** @brief A radio frame with only zeros. */
  RadioFrame zeros()
  {
    RadioFrame frame;
    frame.counter = counter_++;
    frame.arrival = Clock::now();
    frame.channels.assign(kChannels, {0.0});
    frame.channels[0] = {0.0, 0.0};
    return frame;
  }

  /** @brief Sends moments with the same values, and gives what comes of the last. */
  InertialSample send(
    int count, const Vector3 & angular_velocity, const Vector3 & up = {0.0, 0.0, 1.0})
  {
    InertialSample last;
    for (int n = 0; n < count; ++n) {
      RadioFrame frame = zeros();
      for (std::size_t i = 0; i < 3; ++i) {
        frame.channels[kAcceleration + i] = {up[i]};
        frame.channels[kGyroscope + i] = {angular_velocity[i]};
      }
      frame.channels[kMagnetometer] = {20.0}; /* north is along x, and down */
      frame.channels[kMagnetometer + 2] = {-40.0};
      last = give(frame);
    }
    return last;
  }

  /** @brief Sends moments that the radio has lost. */
  InertialSample lose(int count)
  {
    InertialSample last;
    for (int n = 0; n < count; ++n) {
      last = give(zeros());
    }
    return last;
  }

  /** @brief Gives a radio frame, and returns what comes of it. */
  InertialSample give(const RadioFrame & frame)
  {
    InertialFrame inertial;
    sensor_->take(frame);
    sensor_->addInertial(frame, 0, inertial);
    return inertial.sensors.at(0);
  }

  /** @brief Calibrates, with the sensor still for 3 s. */
  void calibrate(const Vector3 & offset)
  {
    sensor_->chips().beginCalibration();
    send(300, offset);
    const Error error = sensor_->chips().finishCalibration(150);
    ASSERT_FALSE(error) << error.message;
  }

  std::unique_ptr<Sensor> sensor_;
  std::uint64_t counter_{0}; /**< of the next radio frame */
};

/* -- The values -------------------------------------------------------------------------------- */

TEST_F(SensorTest, TheEmgGetsItsUnit)
{
  make(with(Filter::VQF));
  RadioFrame frame = zeros();
  frame.channels[0] = {0.25, -0.5};
  Emg emg;
  sensor_->take(frame);
  sensor_->addEmg(frame, emg);
  ASSERT_EQ(emg.channels.size(), 1U);
  EXPECT_DOUBLE_EQ(emg.channels[0].rate, 2.0 * kRate);
  EXPECT_EQ(emg.channels[0].voltage, (std::vector<double>{0.25e-3, -0.5e-3}));
  EXPECT_EQ(sensor_->received(), 1U);
  EXPECT_EQ(sensor_->lastSeen(), frame.arrival);
}

TEST_F(SensorTest, OnlyZerosAreLostData)
{
  make(with(Filter::VQF));
  const RadioFrame frame = zeros();
  Emg emg;
  sensor_->take(frame);
  sensor_->addEmg(frame, emg);
  EXPECT_TRUE(std::isnan(emg.channels.at(0).voltage.at(1)));
  EXPECT_EQ(sensor_->received(), 0U);
  EXPECT_TRUE(std::isnan(lose(1).acceleration[2]));
  EXPECT_FALSE(std::isnan(send(1, {}).acceleration[2]));
}

TEST_F(SensorTest, AChannelThatIsMissingIsNaN)
{
  make(with(Filter::VQF));
  RadioFrame frame = zeros();
  frame.channels[0].clear();
  frame.channels[kAcceleration + 2] = {1.0};
  Emg emg;
  sensor_->take(frame);
  sensor_->addEmg(frame, emg);
  EXPECT_EQ(sensor_->received(), 1U);
  ASSERT_EQ(emg.channels.at(0).voltage.size(), 2U);
  EXPECT_TRUE(std::isnan(emg.channels.at(0).voltage.at(1)));
}

TEST_F(SensorTest, AFootSwitchThatShows0IsNotLost)
{
  SensorLayout layout;
  layout.is_on = true;
  layout.others.push_back({{0, 2, 2.0 * kRate, 1.0}, 0, ChannelKind::OTHER});
  make(with(Filter::VQF), layout);
  RadioFrame frame = zeros();
  Others others;
  sensor_->take(frame);
  sensor_->addOthers(frame, others);
  EXPECT_EQ(others.channels.at(0).values, (std::vector<double>{0.0, 0.0}));
  EXPECT_EQ(sensor_->received(), 1U);

  frame = zeros();
  frame.channels[0].clear();
  others.channels.clear();
  sensor_->take(frame);
  sensor_->addOthers(frame, others);
  EXPECT_TRUE(std::isnan(others.channels.at(0).values.at(0)));
  EXPECT_EQ(sensor_->received(), 1U);
}

TEST_F(SensorTest, ASlowerPartKeepsItsLastValue)
{
  Layout layout;
  layout.frame_interval = 0.01;
  layout.channels = kChannels;
  layout.moments = 4;
  SensorLayout & sensor = layout.sensors.emplace_back(layoutOf());
  for (Place & place : *sensor.acceleration) {
    place.count = 4;
  }
  for (Place & place : *sensor.angular_velocity) {
    place.count = 2;
  }
  sensor_ = std::make_unique<Sensor>(with(Filter::NONE), 0, layout);
  RadioFrame frame = zeros();
  for (std::size_t i = 0; i < 3; ++i) {
    frame.channels[kAcceleration + i] = {1.0, 2.0, 3.0, 4.0};
    frame.channels[kGyroscope + i] = {5.0, 6.0};
  }
  sensor_->take(frame);
  InertialFrame inertial;
  for (std::size_t row = 0; row < 4; ++row) {
    sensor_->addInertial(frame, row, inertial);
  }
  const std::vector<double> gyroscope{5.0, 5.0, 6.0, 6.0};
  for (std::size_t row = 0; row < 4; ++row) {
    const auto number = static_cast<double>(row + 1);
    EXPECT_NEAR(inertial.sensors[row].acceleration[0], number * kGravity, 1e-9);
    EXPECT_DOUBLE_EQ(inertial.sensors[row].angular_velocity[0], gyroscope[row]);
  }
}

TEST_F(SensorTest, AMissingPartOfTheInertialSensorIsNaN)
{
  SensorLayout layout = layoutOf();
  layout.angular_velocity.reset();
  layout.magnetic_field.reset();
  make(with(Filter::VQF), layout);
  const InertialSample values = send(1, {});
  expectSame(values.acceleration, {0.0, 0.0, kGravity});
  EXPECT_TRUE(std::isnan(values.angular_velocity[0]));
  EXPECT_TRUE(std::isnan(values.magnetic_field[0]));
  EXPECT_TRUE(std::isnan(values.orientation[0]));
  EXPECT_FALSE(sensor_->hasGyroscope());
  EXPECT_FALSE(sensor_->chips().problem()) << "there is nothing to calibrate";
}

TEST_F(SensorTest, WithoutAnAccelerometerOnlyTheGyroscopeIsCalibrated)
{
  SensorLayout layout = layoutOf();
  layout.acceleration.reset();
  layout.magnetic_field.reset();
  make(with(Filter::VQF), layout);
  calibrate({0.0, 0.0, 0.03});
  const InertialSample values = send(1, {0.0, 0.0, 1.03});
  expectSame(values.angular_velocity, {0.0, 0.0, 1.0});
  EXPECT_TRUE(std::isnan(values.acceleration[0]));
  EXPECT_TRUE(std::isnan(values.orientation[0]));
}

TEST_F(SensorTest, TheInertialSensorCanBeOff)
{
  Settings settings = with(Filter::VQF);
  settings.inertial = false;
  make(settings);
  InertialFrame inertial;
  sensor_->addInertial(zeros(), 0, inertial);
  EXPECT_TRUE(inertial.sensors.empty());
  EXPECT_FALSE(sensor_->hasGyroscope());
  EXPECT_FALSE(sensor_->chips().problem());
}

/* -- The filter -------------------------------------------------------------------------------- */

TEST_F(SensorTest, TheOrientationComesFromTheFilter)
{
  make(with(Filter::VQF));
  EXPECT_NEAR(send(1, {}).orientation[0], 1.0, 1e-6);
  make(with(Filter::NONE));
  EXPECT_TRUE(std::isnan(send(1, {}).orientation[0]));
}

TEST_F(SensorTest, LostDataIsFilledIn)
{
  for (const Filter filter : {Filter::VQF, Filter::COMPLEMENTARY}) {
    make(with(filter));
    send(21, {0.0, 0.0, 1.0});
    lose(9);
    /* Each of the 101 moments turned it, also those that were lost. */
    EXPECT_NEAR(headingOf(send(71, {0.0, 0.0, 1.0}).orientation), 1.01, 0.02);
  }
}

TEST_F(SensorTest, AfterALongerGapItIsNotCalibratedAndBeginsAgain)
{
  make(with(Filter::VQF));
  lose(50); /* before the first moment it is no gap */
  calibrate({0.0, 0.0, 0.03});
  const Clock::time_point start = send(100, {0.0, 0.0, 1.03}).start;
  lose(29); /* 0.29 s: not too long */
  InertialSample sample = send(1, {0.0, 0.0, 0.03});
  EXPECT_TRUE(sensor_->chips().calibration().is_done);
  EXPECT_EQ(sample.start, start);
  EXPECT_GT(headingOf(sample.orientation), 0.9);

  lose(40);
  sample = send(1, {0.0, 0.0, 0.03}, {0.0, 1.0, 0.0}); /* its y axis points up now */
  const Quaternion & q = sample.orientation;
  EXPECT_NEAR(2.0 * (q[2] * q[3] + q[0] * q[1]), 1.0, 1e-6) << "the tilt is right";
  EXPECT_NE(sample.start, start);
  EXPECT_FALSE(sensor_->chips().calibration().is_done);
  EXPECT_NEAR(sample.angular_velocity[2], 0.03, 1e-6) << "the old offset is gone too";
  EXPECT_EQ(
    sensor_->chips().problem().message,
    "The sensor right_foot is not calibrated any more: its data stopped.");
}

TEST_F(SensorTest, OneMissingValueDoesNotStayInTheFilter)
{
  make(with(Filter::VQF));
  send(1, {});
  EXPECT_TRUE(std::isnan(send(1, {kNaN, 0.0, 0.0}).orientation[0]));
  EXPECT_NEAR(send(1, {}).orientation[0], 1.0, 1e-6);
}

TEST_F(SensorTest, TheMagnetometerGivesTheHeading)
{
  Settings settings = with(Filter::VQF);
  settings.magnetometer = true;
  make(settings);
  /* x of the sensor points north: in the frame of VQF north is y. */
  const InertialSample values = send(2000, {});
  EXPECT_NEAR(headingOf(values.orientation), M_PI / 2.0, 0.02);
  EXPECT_NEAR(values.magnetic_field[0], 20e-6, 1e-9);
}

TEST_F(SensorTest, TheComplementaryFilterPullsTheTiltToTheAccelerometer)
{
  make(with(Filter::COMPLEMENTARY));
  EXPECT_NEAR(tiltOf(send(1, {}).orientation), 0.0, 1e-6);
  const Vector3 tilted{0.0, std::sin(0.2), std::cos(0.2)};
  EXPECT_NEAR(tiltOf(send(1, {}, tilted).orientation), 0.02 * 0.2, 1e-4) << "0.01 s of 0.5 s";
  EXPECT_NEAR(tiltOf(send(300, {}, tilted).orientation), 0.2, 1e-3);
  EXPECT_NEAR(headingOf(send(100, {0.0, 0.0, 1.0}).orientation), 1.0, 0.02)
    << "the gyroscope alone";
}

TEST_F(SensorTest, TheComplementaryFilterIsAsFastAtEachRate)
{
  const Vector3 flat{0.0, 0.0, 9.81};
  const Vector3 tilted{0.0, 9.81 * std::sin(0.2), 9.81 * std::cos(0.2)};
  for (const double rate : {50.0, 148.0, 963.0}) {
    const auto filter = makeOrientationFilter(Filter::COMPLEMENTARY, false, rate);
    filter->update({{}, flat, {}});
    for (int i = 0; i < std::lround(0.5 * rate); ++i) {
      filter->update({{}, tilted, {}});
    }
    EXPECT_NEAR(tiltOf(filter->orientation()), 0.2 * (1.0 - std::exp(-1.0)), 1e-3) << rate << " Hz";
  }
}

TEST_F(SensorTest, TheComplementaryFilterIgnoresAStrongShake)
{
  make(with(Filter::COMPLEMENTARY));
  send(1, {});
  EXPECT_NEAR(tiltOf(send(50, {}, {1.0, 0.0, 1.0}).orientation), 0.0, 1e-6);
  EXPECT_NEAR(tiltOf(send(1, {}, {0.0, 0.0, 0.0}).orientation), 0.0, 1e-6) << "it falls";
}

TEST_F(SensorTest, TheComplementaryFilterNeedsTheCalibration)
{
  make(with(Filter::COMPLEMENTARY));
  const Vector3 offset{0.0, 0.0, 0.0175}; /* one degree per second about the vertical */
  EXPECT_NEAR(headingOf(send(3000, offset).orientation), 0.525, 0.01) << "it does not learn it";
  calibrate(offset);
  EXPECT_NEAR(headingOf(send(3000, offset).orientation), 0.0, 1e-3) << "it does not drift";
}

TEST_F(SensorTest, TheFilterKnowsWhenItIsStill)
{
  make(with(Filter::VQF));
  EXPECT_FALSE(send(10, {}).is_at_rest);
  EXPECT_TRUE(send(300, {}).is_at_rest);
  EXPECT_FALSE(send(1, {}).is_disturbed) << "nobody uses the magnetometer";
}

/* -- The calibration --------------------------------------------------------------------------- */

TEST_F(SensorTest, ACalibrationTakesTheOffsetOffAndBeginsTheHeadingAgain)
{
  make(with(Filter::VQF));
  EXPECT_EQ(sensor_->chips().problem().code, ErrorCode::NOT_CALIBRATED);
  EXPECT_GT(headingOf(send(100, {0.0, 0.0, 1.0}).orientation), 0.9);
  calibrate({0.01, 0.0, 0.03});
  expectSame(sensor_->chips().calibration().offset, {0.01, 0.0, 0.03});
  const InertialSample sample = send(1, {0.01, 0.0, 0.03});
  expectSame(sample.angular_velocity, {0.0, 0.0, 0.0});
  EXPECT_NEAR(headingOf(sample.orientation), 0.0, 1e-6);

  /* A second time it measures the whole offset, not what is left of it. */
  calibrate({0.02, 0.0, 0.03});
  expectSame(sensor_->chips().calibration().offset, {0.02, 0.0, 0.03});
}

TEST_F(SensorTest, AfterAFaultTheOldCalibrationStays)
{
  make(with(Filter::NONE));
  calibrate({0.02, 0.0, 0.0});

  sensor_->chips().beginCalibration();
  for (int i = 0; i < 200; ++i) {
    send(1, {std::sin(0.1 * i), 0.0, 0.0});
  }
  EXPECT_EQ(sensor_->chips().finishCalibration(150).code, ErrorCode::MOVED);

  sensor_->chips().beginCalibration();
  send(100, {0.1, 0.0, 0.0});
  EXPECT_EQ(sensor_->chips().finishCalibration(150).code, ErrorCode::TOO_FEW_SAMPLES);
  expectSame(sensor_->chips().calibration().offset, {0.02, 0.0, 0.0});
}

}  // namespace
}  // namespace delsys_api_client::test
