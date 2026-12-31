/**
 * @file client.hpp
 * @brief Reads the sensors of one Trigno base through the Delsys API.
 *
 * Threads:
 *  - From connect() to disconnect() the client has one thread of its own. It reads the network and
 *    calls all your callbacks: return quickly from them.
 *  - Every function may be called from any thread. Those that wait are not possible inside a
 *    callback: there they only return WRONG_THREAD.
 */

#pragma once

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "delsys_api_client/types.hpp"

namespace delsys_api_client
{

/** @brief The connection to one base and its sensors. */
class Client
{
public:
  using EmgCallback = std::function<void(const Emg &)>;
  using InertialCallback = std::function<void(const InertialFrame &)>;
  using OtherCallback = std::function<void(const Others &)>;
  using AnalogCallback = std::function<void(const Analog &)>;
  using ErrorCallback = std::function<void(const Error &)>;
  using WarningCallback = std::function<void(const std::string &)>;

  Client();

  /** @brief Disconnects. Do not destroy a client inside one of its own callbacks. */
  ~Client();

  Client(const Client &) = delete;
  Client & operator=(const Client &) = delete;
  Client(Client &&) = delete;
  Client & operator=(Client &&) = delete;

  /* -- Callbacks: set them before connect() ------------------------------------------------------
   *
   * The base sends the data of all sensors together. For each radio frame the EMG comes first, then
   * the moments of the inertial sensors, then all the rest. */

  /**
   * @brief Sets who gets the raw EMG of all sensors.
   * @param callback Called once for each radio frame, 74 times per second, after startStreaming().
   */
  void onEmg(EmgCallback callback);

  /**
   * @brief Sets who gets the data of the inertial sensors.
   * @param callback Called once for each moment, after startStreaming().
   */
  void onInertial(InertialCallback callback);

  /**
   * @brief Sets who gets what is no raw EMG and no inertial data: an EKG, load cells, goniometers,
   * foot switches, the check of the skin contact.
   * @param callback Called once for each radio frame, after startStreaming().
   */
  void onOther(OtherCallback callback);

  /**
   * @brief Sets who gets the analog inputs of a Trigno Centro.
   * @param callback Called when values have come, after startStreaming().
   */
  void onAnalog(AnalogCallback callback);

  /**
   * @brief Sets who hears about an error while the data comes: SILENT, STOPPED or LINK_LOST. After
   * the last two the connection has ended. The errors of a call do not come here.
   * @param callback Called once for each error.
   */
  void onError(ErrorCallback callback);

  /**
   * @brief Sets who hears about what does not stop the data, as a sensor that is silent.
   * @param callback Called once for each warning.
   */
  void onWarning(WarningCallback callback);

  /* -- Connection ------------------------------------------------------------------------------ */

  /**
   * @brief Connects, sets each sensor up, starts the data and waits until it comes.
   *
   * It starts the bridge and looks for the sensors, for Settings::connect_timeout at most, and then
   * waits up to 5 s for the data. The sensors measure until disconnect(), so the filters know the
   * orientation when the data is turned on.
   * With TriggerSettings::start it does not wait for the data.
   * @param settings All settings.
   * @return An error that says what to do, or nothing. After an error nothing is connected.
   */
  [[nodiscard]] Error connect(const Settings & settings);

  /**
   * @brief Stops the data and ends the bridge, within Settings::end_timeout. It is allowed at any
   * time, also twice. It ends a call of another thread that waits.
   * @return WRONG_THREAD inside a callback, otherwise nothing.
   */
  Error disconnect();

  /**
   * @brief Says if there is a connection.
   * @return True from connect() until disconnect(), STOPPED or LINK_LOST.
   */
  [[nodiscard]] bool isConnected() const;

  /* -- Data ------------------------------------------------------------------------------------ */

  /**
   * @brief Turns the callbacks of the data on.
   * @return An error, or nothing.
   */
  [[nodiscard]] Error startStreaming();

  /**
   * @brief Turns the callbacks of the data off. The sensors go on measuring. It waits for a
   * callback that is running: after it, no more data comes.
   * @return An error, or nothing.
   */
  [[nodiscard]] Error stopStreaming();

  /**
   * @brief Copies the last data of one kind, also without startStreaming().
   * @tparam Data Emg, InertialFrame, Others or Analog.
   * @param data Gets it.
   * @return False without a connection, or when none has come: then `data` is as before.
   */
  template <typename Data>
  [[nodiscard]] bool getLatest(Data & data) const;

  /* -- Calibration ----------------------------------------------------------------------------- */

  /**
   * @brief Calibrates each sensor with a gyroscope: keep all still. It takes `calibration_duration`,
   * and the data goes on. It has nothing to do with the EMG.
   *
   * It measures the offset of the gyroscope, and the orientation begins again with heading 0. It
   * holds until disconnect(), or until no data comes for 0.3 s. A sensor that moved keeps its old
   * calibration.
   * @return An error with the names of the sensors that are not calibrated now, or nothing.
   */
  [[nodiscard]] Error calibrate();

  /**
   * @brief Gives the calibrations that are in use.
   * @return One for each of Settings::sensors, or nothing before connect().
   */
  [[nodiscard]] std::vector<Calibration> calibration() const;

  /* -- State ----------------------------------------------------------------------------------- */

  /**
   * @brief Says how well the base and each sensor work. Look at it regularly, for example each
   * second.
   * @return The report.
   */
  [[nodiscard]] Report report();

  /**
   * @brief Says what the base and its sensors are, also after a connect() that failed.
   * @return What the base has said.
   */
  [[nodiscard]] BaseInfo info() const;

  /* -- Without a connection -------------------------------------------------------------------- */

  /**
   * @brief Looks which sensors the base finds, and which modes they can have. Nothing is changed.
   * @param settings Only the files of Delsys and the two timeouts count.
   * @param found Gets the base and its sensors.
   * @return An error, or nothing. It is no error when there is no sensor.
   */
  [[nodiscard]] Error scan(const Settings & settings, BaseInfo & found);

  /**
   * @brief Pairs a sensor with a number. While it waits, a person must hold the button of the
   * sensor for 3 s, or touch it with a magnet when it has none.
   *
   * The base finds only sensors that are on. So the number of a sensor that is off looks free.
   * @param settings The same as for scan().
   * @param number The number, from 1 on; 0: the first of Settings::sensors that is not found.
   * @param duration Longest wait for the person, 1 s or more.
   * @param replace True: also when a sensor has the number, which loses it.
   * @param on_waiting Gets the number when the base waits for the person: this takes some seconds.
   * @return PLACE_TAKEN, NOT_PAIRED or another error, or nothing.
   */
  [[nodiscard]] Error pairSensor(
    const Settings & settings, int number, std::chrono::milliseconds duration, bool replace = false,
    const std::function<void(int)> & on_waiting = nullptr);

private:
  class Impl;
  std::unique_ptr<Impl> impl_; /**< keeps the thread and the bridge out of this header */
};

}  // namespace delsys_api_client
