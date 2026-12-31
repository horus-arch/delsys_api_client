/**
 * @file types.hpp
 * @brief What goes in and out of the client: settings, data, errors, reports.
 *
 * All values are in SI units and rad. A value that is missing is NaN.
 */

#pragma once

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <string>
#include <vector>

namespace delsys_api_client
{

using Clock = std::chrono::steady_clock;  /**< the clock of all data */
using Vector3 = std::array<double, 3>;    /**< x, y, z */
using Quaternion = std::array<double, 4>; /**< w, x, y, z */

inline constexpr double kNaN = std::numeric_limits<double>::quiet_NaN(); /**< a missing value */

/* -- Errors ------------------------------------------------------------------------------------ */

/** @brief What went wrong. */
enum class ErrorCode : std::uint8_t
{
  NONE,

  /* connect(), scan() and pairSensor() */
  BAD_SETTINGS,    /**< a setting has a value that is not possible */
  NOT_FOUND,       /**< the bridge does not start, or it finds no base */
  NOT_ALLOWED,     /**< the key or the licence cannot be read */
  NO_ANSWER,       /**< the bridge does not answer */
  WRONG_ANSWER,    /**< the library of Delsys refuses something, or its answer makes no sense */
  SENSORS_MISSING, /**< the base does not find a sensor */
  NOTHING_ARRIVES, /**< the base has started, but nothing comes */
  NOT_PAIRED,      /**< nobody has finished the pairing in time */
  PLACE_TAKEN,     /**< a sensor has the number already */

  /* while the data comes, see Client::onError() */
  SILENT,    /**< a critical sensor, or all of them, send nothing any more; it can come back */
  STOPPED,   /**< the stop trigger or the base has ended the data: connect again */
  LINK_LOST, /**< the bridge has ended: connect again */

  /* a call that is not possible now */
  NOT_CONNECTED,     /**< it needs a connection */
  ALREADY_CONNECTED, /**< it needs a client that is free: call disconnect() first */
  WRONG_THREAD,      /**< it waits, so it is not possible inside a callback */
  CANCELLED,         /**< disconnect() ended it */

  /* the calibration of a sensor; an error only when it is critical, see Settings */
  NO_SIGNAL,        /**< its data has no values */
  CALIBRATION_LOST, /**< no data came for a while, so calibrate it again */
  NOT_CALIBRATED,   /**< it was never calibrated; this is never an error */

  /* calibrate() */
  CALIBRATING,     /**< a calibration runs already */
  NO_GYROSCOPE,    /**< no sensor has a gyroscope in its mode */
  MOVED,           /**< a sensor was not still */
  TOO_FEW_SAMPLES, /**< a sensor sent too little */
};

/** @brief An error, or nothing. As a condition it is true when there is an error. */
struct Error
{
  ErrorCode code{ErrorCode::NONE}; /**< for a program */
  std::string message;             /**< for a person: what is wrong, and what to do */

  /** @brief True when there is an error. */
  explicit operator bool() const { return code != ErrorCode::NONE; }
};

/* -- Settings ---------------------------------------------------------------------------------- */

/** @brief One sensor that is used. */
struct SensorSettings
{
  std::string name; /**< your own, as "right_shank" */
  int number{0};    /**< the one that it was paired with, from 1 on */
  std::string mode; /**< the text of its mode, letter by letter as in scan(); empty: keep it */
};

/**
 * @brief Who calculates the orientation. It needs a mode with both ACC and GYRO. The gains of a filter
 * are at the top of its .cpp file.
 */
enum class Filter : std::uint8_t
{
  VQF,           /**< the filter VQF: it learns the offset of the gyroscope by itself */
  COMPLEMENTARY, /**< a complementary filter: simple, and it learns nothing */
  NONE,          /**< nobody: the orientation is NaN */
};

/**
 * @brief How the time of the data is found.
 *
 * The base sends everything in radio frames of 13.5 ms, without a time. The last value of a radio
 * frame gets the time of the frame, and the others are before it. What the radio and the
 * library of Delsys need at least is not taken off.
 */
enum class TimeSource : std::uint8_t
{
  ESTIMATE, /**< when the frame was received, as well as its number and the arrivals tell it */
  ARRIVAL,  /**< when the frame arrived at this computer */
};

/** @brief Which change of a voltage counts. */
enum class Edge : std::uint8_t
{
  RISING,  /**< from low to high */
  FALLING, /**< from high to low */
};

/** @brief One trigger. Only a Trigno Centro has the choice of its socket, voltage and edge. */
struct TriggerLine
{
  bool enabled{false};     /**< it is used */
  int socket{1};           /**< the BNC socket on the Centro, 1 to 4 */
  double volts{3.3};       /**< the voltage of high: 3.3 or 5 [V] */
  Edge edge{Edge::RISING}; /**< what counts, or what the base sends */
};

/**
 * @brief The triggers of the base. The two inputs may share a socket, an output needs its own. A
 * Trigno Lite has none.
 */
struct TriggerSettings
{
  TriggerLine start{false, 1};        /**< input: the data begins with it, and not with connect() */
  TriggerLine stop{false, 2};         /**< input: it ends the data */
  TriggerLine start_output{false, 3}; /**< Centro: tells other devices that the data begins */
  TriggerLine stop_output{false, 4};  /**< Centro: tells other devices that the data ends */
};

/** @brief A steady beat for other devices, only of a Trigno Centro. */
struct SyncOutputSettings
{
  bool enabled{false}; /**< it is used */
  int socket{4};       /**< the BNC socket, 1 to 4 */
  double volts{3.3};   /**< the voltage of high: 3.3 or 5 [V] */
  int rate{74};        /**< 37, 74 or 148 [Hz] */
};

/** @brief One analog input. */
struct AnalogInput
{
  std::string name;   /**< your own */
  double range{10.0}; /**< it measures from -range to range: 10, 5, 1 or 0.1 [V] */
};

/** @brief The analog inputs, only of a Trigno Centro. They share 48000 values per second. */
struct AnalogSettings
{
  std::vector<AnalogInput> inputs; /**< the first 1, 2, 4 or 6 of the connector; empty: off */
  bool microphone{false};          /**< the only input is the socket for a microphone */
};

/** @brief All settings of the client. */
struct Settings
{
  std::string api_folder{"~/delsys/bridge"}; /**< the one that tools/build_bridge.sh has made */
  std::string key_file{"~/delsys/key.txt"};  /**< the file with the key, never the key itself */
  std::string license_file{"~/delsys/license.txt"}; /**< the file with the licence, the same */
  std::vector<SensorSettings> sensors;              /**< the sensors that are used; one is enough */

  std::chrono::milliseconds connect_timeout{30000}; /**< longest wait for the bridge and the base */
  /** To stop the base, which takes 3 s; then the bridge is killed. */
  std::chrono::milliseconds end_timeout{6000};
  std::chrono::milliseconds lost_timeout{1000}; /**< a sensor is lost after so long without data */
  int frame_throughput{1}; /**< radio frames that come together; each one more is 13.5 ms later */

  /**
   * @brief What must work: "all", "none", or the names of some sensors.
   *
   * Without such a sensor connect() fails. When it is lost later, or its calibration, it is an error.
   * What is not critical is only a warning in report(). Without any sensor it is always an error.
   */
  std::vector<std::string> critical{"all"};

  TimeSource time_source{TimeSource::ESTIMATE}; /**< how the time of the data is found */

  bool inertial{true}; /**< false: only the EMG and the rest are used, onInertial() is not called */
  std::chrono::milliseconds calibration_duration{3000}; /**< how long it measures, 0.5 to 30 s */
  Filter filter{Filter::VQF};                           /**< who calculates the orientation */
  bool magnetometer{false}; /**< only for VQF: heading from the magnetometer, if the mode has one */

  TriggerSettings trigger;        /**< start and stop from outside, and for other devices */
  SyncOutputSettings sync_output; /**< a beat for other devices */
  AnalogSettings analog;
};

/**
 * @brief Finds a setting with a value that is not possible. connect() does this too.
 * @param settings The settings. An empty list of sensors is no error here, only for connect().
 * @return BAD_SETTINGS with the name of the setting and what is possible, or nothing.
 */
[[nodiscard]] Error check(const Settings & settings);

/* -- Data -------------------------------------------------------------------------------------- */

/** @brief The EMG of one electrode in one radio frame. */
struct EmgChannel
{
  std::size_t sensor{0};       /**< its place in Settings::sensors */
  std::size_t channel{0};      /**< which one of the sensor; a Duo has two, a Quattro four */
  double rate{0.0};            /**< value i was measured i / rate after `time` [Hz] */
  std::vector<double> voltage; /**< [V]; all NaN when the radio has lost them */
};

/** @brief The EMG of all sensors in one radio frame. */
struct Emg
{
  Clock::time_point time;           /**< the begin of the radio frame, see TimeSource */
  std::vector<EmgChannel> channels; /**< in the order of the settings */
};

/** @brief What one inertial sensor measured. A missing value is NaN. */
struct Inertial
{
  Vector3 acceleration{kNaN, kNaN, kNaN};     /**< with gravity: up when at rest [m/s^2] */
  Vector3 angular_velocity{kNaN, kNaN, kNaN}; /**< without the offset, see Calibration [rad/s] */
  Vector3 magnetic_field{kNaN, kNaN, kNaN};   /**< only in the modes that have it [T] */
  Quaternion orientation{kNaN, kNaN, kNaN, kNaN}; /**< of the sensor in a fixed frame, z up */
  Clock::time_point start;  /**< when this orientation began. A new one begins with heading 0 */
  bool is_at_rest{false};   /**< the filter says that it is still */
  bool is_disturbed{false}; /**< the filter ignores the magnetometer now */
};

/** @brief What the inertial sensor of one Trigno measured at one moment. */
struct InertialSample : Inertial
{
  std::size_t sensor{0}; /**< its place in Settings::sensors */
};

/**
 * @brief All inertial sensors at one moment. A radio frame has several of them, as many as the
 * fastest one measures. A slower one keeps its last value in between.
 */
struct InertialFrame
{
  Clock::time_point time;              /**< see TimeSource; later than the one before */
  std::vector<InertialSample> sensors; /**< in the order of the settings */
};

/** @brief What one channel of a sensor measures. */
enum class ChannelKind : std::uint8_t
{
  EMG,              /**< the raw EMG */
  EKG,              /**< an electrocardiogram */
  SKIN_CHECK,       /**< how well the electrodes touch the skin */
  ACCELERATION,     /**< one axis of the accelerometer */
  ANGULAR_VELOCITY, /**< one axis of the gyroscope */
  MAGNETIC_FIELD,   /**< one axis of the magnetometer */
  OTHER,            /**< something else, see ChannelInfo::type */
};

/** @brief One channel that is neither raw EMG nor of the inertial sensor, in one radio frame. */
struct OtherChannel
{
  std::size_t sensor{0};  /**< its place in Settings::sensors */
  std::size_t channel{0}; /**< its place in SensorInfo::channels */
  ChannelKind kind{ChannelKind::OTHER};
  double rate{0.0};           /**< value i was measured i / rate after `time` [Hz] */
  std::vector<double> values; /**< an EKG in V, all others in ChannelInfo::unit */
};

/** @brief The channels that are neither raw EMG nor of an inertial sensor, in one radio frame. */
struct Others
{
  Clock::time_point time;             /**< the begin of the radio frame, see TimeSource */
  std::vector<OtherChannel> channels; /**< in the order of the settings */
};

/**
 * @brief The analog inputs of a Trigno Centro. They come beside the radio frames, and no document
 * says how the two fit together: the last value gets the time of the arrival.
 */
struct Analog
{
  Clock::time_point time;                   /**< of the first value */
  double rate{0.0};                         /**< value i was measured i / rate after `time` [Hz] */
  std::vector<std::vector<double>> voltage; /**< in the order of AnalogSettings::inputs [V] */
};

/**
 * @brief The calibration of one sensor, from calibrate(). After 0.3 s without data it is lost, and
 * this is empty again.
 */
struct Calibration
{
  bool is_done{false};                        /**< false: it is not calibrated */
  Vector3 offset{};                           /**< what the still gyroscope showed [rad/s] */
  std::chrono::system_clock::time_point time; /**< when it was measured */
};

/* -- State of the base and of the sensors ------------------------------------------------------ */

/** @brief How well it works. */
enum class Health : std::uint8_t
{
  GOOD,    /**< it works */
  WARNING, /**< it works, but a person should look at it */
  ERROR,   /**< there is no data, or something critical does not work */
};

/** @brief How well one sensor works. The numbers count since connect(). */
struct SensorReport
{
  std::string name;          /**< your own */
  int number{0};             /**< the one that it was paired with */
  bool is_connected{false};  /**< it sends data */
  double rate{kNaN};         /**< its radio frames per second, over the last 2 s; NaN before [Hz] */
  double age{kNaN};          /**< time since its last radio frame arrived [s] */
  std::uint64_t received{0}; /**< its radio frames that arrived */
};

/** @brief How well all of it works. The numbers count since connect(). */
struct Report
{
  Health health{Health::ERROR};      /**< good, or not */
  std::string message;               /**< why, in a short sentence */
  std::string warning;               /**< the part of it that a person should look at, or nothing */
  double rate{kNaN};                 /**< the lowest one of the sensors that send [Hz] */
  bool waits_for_trigger{false};     /**< the start trigger has not come yet */
  std::uint64_t callback_errors{0};  /**< exceptions that came out of your callbacks */
  std::string callback_error;        /**< text of the last one */
  std::vector<SensorReport> sensors; /**< in the order of Settings::sensors */
};

/** @brief What the base says about one channel. */
struct ChannelInfo
{
  ChannelKind kind{ChannelKind::OTHER};
  std::string name;  /**< in the words of the base, as "ACC X" */
  std::string type;  /**< the same, as "ACC" */
  std::string unit;  /**< the same, as "G" */
  double rate{kNaN}; /**< its values per second [Hz] */
};

/** @brief What the base says about one sensor. */
struct SensorInfo
{
  std::string name;  /**< your own; empty after scan() */
  int number{0};     /**< the one that it was paired with */
  bool is_on{false}; /**< the base finds it; when not, the rest is empty */
  std::string type;  /**< as "Avanti" */
  std::string serial;
  std::string mode;                  /**< the text of its mode */
  std::vector<std::string> modes;    /**< all that it can have */
  double emg_range{kNaN};            /**< the largest EMG voltage that it can measure [V] */
  double high_pass{kNaN};            /**< lower limit of its EMG filter [Hz] */
  double low_pass{kNaN};             /**< upper limit of its EMG filter [Hz] */
  std::vector<ChannelInfo> channels; /**< all of them; empty after scan() */
};

/** @brief The base and its sensors. */
struct BaseInfo
{
  std::string version; /**< of the library of Delsys */
  std::string type;    /**< kind of base, as "Trigno Centro" */
  std::string serial;
  double frame_interval{kNaN};     /**< time between two radio frames [s] */
  double inertial_rate{0.0};       /**< of InertialFrame [Hz] */
  std::vector<SensorInfo> sensors; /**< as Settings::sensors; from scan(): all that it finds */
};

}  // namespace delsys_api_client
