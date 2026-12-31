/**
 * @file delsys_api_monitor.cpp
 * @brief Lists the sensors of a base, pairs one, or prints their data. An example to start from.
 *
 *   delsys_api_monitor           lists the sensors and their modes
 *   delsys_api_monitor 1 2       prints the data of the sensors 1 and 2
 *   delsys_api_monitor pair 3    pairs a sensor with the number 3
 *
 * The files of Delsys must be at the places that types.hpp has for them, see Settings.
 */

#include <chrono>
#include <cmath>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <future>
#include <string>
#include <thread>
#include <vector>

#include <delsys_api_client/client.hpp>

namespace
{

using namespace std::chrono_literals;
namespace trigno = delsys_api_client;

constexpr int kTries = 3; /**< so often it connects again after a loss */

volatile std::sig_atomic_t stop = 0; /**< Ctrl-C was pressed */

/**
 * @brief Prints an error.
 * @param error The error.
 * @return The number for the end of the program: 0 without an error.
 */
int finish(const trigno::Error & error)
{
  if (!error) {
    return 0;
  }
  std::fprintf(stderr, "%s\n", error.message.c_str());
  return 1;
}

/**
 * @brief Waits for a call that can take long, so that Ctrl-C can end it.
 * @param client The client.
 * @param call The call.
 * @return Its error, or nothing.
 */
template <typename Call>
trigno::Error waitFor(trigno::Client & client, Call call)
{
  std::future<trigno::Error> running = std::async(std::launch::async, call);
  while (running.wait_for(100ms) != std::future_status::ready) {
    if (stop != 0) {
      client.disconnect();
    }
  }
  return running.get();
}

/**
 * @brief Connects again after a loss. The library only says that the connection has ended: what to
 * do then is up to your program.
 * @param client The client.
 * @param settings The settings.
 * @return The error of the last try, or nothing.
 */
trigno::Error connectAgain(trigno::Client & client, const trigno::Settings & settings)
{
  trigno::Error error;
  for (int i = 1; i <= kTries && stop == 0; ++i) {
    std::printf("Connecting again, %d of %d.\n", i, kTries);
    error = waitFor(client, [&] { return client.connect(settings); });
    if (!error) {
      std::puts("It is connected, without its calibration.");
      break;
    }
    finish(error);
  }
  return error;
}

/**
 * @brief Prints which sensors the base has.
 * @param client The client.
 * @param settings The settings.
 * @return The number for the end of the program.
 */
int list(trigno::Client & client, const trigno::Settings & settings)
{
  trigno::BaseInfo base;
  const trigno::Error error = waitFor(client, [&] { return client.scan(settings, base); });
  if (error) {
    return finish(error);
  }
  std::printf("%s, serial number %s\n", base.type.c_str(), base.serial.c_str());
  if (base.sensors.empty()) {
    std::puts("No sensor: they must be on, out of the charging case, and paired with this base.");
  }
  for (const trigno::SensorInfo & sensor : base.sensors) {
    std::printf(
      "%2d  %s, serial number %s, mode: %s\n", sensor.number, sensor.type.c_str(),
      sensor.serial.c_str(), sensor.mode.c_str());
    for (const std::string & mode : sensor.modes) {
      std::printf("      %s\n", mode.c_str());
    }
  }
  return 0;
}

/**
 * @brief Prints the last data of each sensor: how strong its EMG is, and where up is.
 * @param client The client.
 * @param settings The settings.
 */
void print(const trigno::Client & client, const trigno::Settings & settings)
{
  trigno::Emg emg;
  if (client.getLatest(emg)) {
    for (const trigno::EmgChannel & channel : emg.channels) {
      double squares = 0.0;
      for (const double voltage : channel.voltage) {
        squares += voltage * voltage;
      }
      std::printf(
        "  %s: EMG %.1f uV RMS\n", settings.sensors[channel.sensor].name.c_str(),
        1e6 * std::sqrt(squares / static_cast<double>(channel.voltage.size())));
    }
  }
  trigno::InertialFrame inertial;
  if (client.getLatest(inertial)) {
    for (const trigno::InertialSample & sensor : inertial.sensors) {
      const trigno::Vector3 & a = sensor.acceleration;
      const trigno::Quaternion & q = sensor.orientation;
      std::printf(
        "  %s: acceleration %5.1f %5.1f %5.1f m/s^2, orientation %.2f %.2f %.2f %.2f\n",
        settings.sensors[sensor.sensor].name.c_str(), a[0], a[1], a[2], q[0], q[1], q[2], q[3]);
    }
  }
}

/**
 * @brief Prints the data once per second, until Ctrl-C.
 * @param client The client.
 * @param settings The settings, with the sensors.
 * @return The number for the end of the program.
 */
int stream(trigno::Client & client, const trigno::Settings & settings)
{
  /* Without callbacks for the data: getLatest() is enough here. To get all of it, set onEmg() and
   * onInertial() before connect(), and call startStreaming() after it. */
  client.onError([](const trigno::Error & error) { finish(error); });
  client.onWarning([](const std::string & text) { std::fprintf(stderr, "%s\n", text.c_str()); });
  std::puts("Connecting. The base looks for its sensors, this takes some seconds.");
  trigno::Error error = waitFor(client, [&] { return client.connect(settings); });
  if (error) {
    return finish(error);
  }
  std::puts("Keep all sensors still for 3 s.");
  error = waitFor(client, [&] { return client.calibrate(); });
  finish(error); /* without it the data comes too */

  while (stop == 0 && (client.isConnected() || !connectAgain(client, settings))) {
    std::this_thread::sleep_for(1s);
    std::puts(client.report().message.c_str());
    print(client, settings);
  }
  return finish(client.disconnect());
}

}  // namespace

/**
 * @brief The program.
 * @param argc Number of words of the command.
 * @param argv The words, see the top of this file.
 * @return 0 when all is well.
 */
int main(int argc, char ** argv)
{
  std::signal(SIGINT, [](int) { stop = 1; });
  const std::vector<std::string> words(argv + 1, argv + argc);
  trigno::Settings settings; /* all of them are explained in types.hpp */
  trigno::Client client;
  if (words.empty()) {
    return list(client, settings);
  }
  if (words[0] == "pair" && words.size() == 2) {
    const auto tell = [](int number) {
      std::printf(
        "Hold the button of the sensor for number %d for 3 s, or touch it with a magnet.\n",
        number);
    };
    return finish(waitFor(client, [&] {
      return client.pairSensor(settings, std::atoi(words[1].c_str()), 30s, false, tell);
    }));
  }
  for (const std::string & word : words) {
    trigno::SensorSettings & sensor = settings.sensors.emplace_back();
    sensor.name = "sensor_" + word;
    sensor.number = std::atoi(word.c_str());
  }
  return stream(client, settings);
}
