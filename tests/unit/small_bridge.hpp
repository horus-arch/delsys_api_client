/**
 * @file small_bridge.hpp
 * @brief The program that plays the bridge in these tests: small_bridge.cpp. It has the sensors 1
 * and 7, which lie flat.
 *
 * It does not need the two files of Delsys. So the test uses their names: in the first one it
 * writes what the bridge must do, and in the second one the bridge writes what it was asked.
 */

#pragma once

#include <unistd.h>

#include <chrono>
#include <cstddef>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

#include "delsys_api_client/types.hpp"

namespace delsys_api_client::test
{

/** @brief EMG, ACC and GYRO. */
inline const std::string kNormalMode =
  "EMG raw (1259 Hz), skin check (74 Hz), ACC 16g (148 Hz), GYRO 2000 dps (148 Hz), +/-11mv, "
  "20-450Hz";
inline const std::string kSmoothMode = "EMG RMS (148 Hz)"; /**< no raw EMG, no inertial data */

/** @brief Tells the small bridge what to do. */
class SmallBridge
{
public:
  SmallBridge()
  {
    std::string name = (std::filesystem::temp_directory_path() / "small_bridge_XXXXXX").string();
    folder_ = mkdtemp(name.data());
    tell("");
    std::ofstream(folder_ / "asked").close();
  }
  ~SmallBridge() { std::filesystem::remove_all(folder_); }
  SmallBridge(const SmallBridge &) = delete;
  SmallBridge & operator=(const SmallBridge &) = delete;
  SmallBridge(SmallBridge &&) = delete;
  SmallBridge & operator=(SmallBridge &&) = delete;

  /** @brief Settings with both sensors. */
  [[nodiscard]] Settings settings() const
  {
    Settings settings;
    settings.api_folder = SMALL_BRIDGE_FOLDER;
    settings.key_file = (folder_ / "told").string();
    settings.license_file = (folder_ / "asked").string();
    settings.sensors = {{"right_thigh", 1, ""}, {"right_shank", 7, ""}};
    settings.connect_timeout = std::chrono::milliseconds(3000);
    settings.lost_timeout = std::chrono::milliseconds(200);
    return settings;
  }

  /**
   * @brief Says what it must do from now on: words of small_bridge.cpp, with a space between them.
   * @param words The words. Empty: everything works.
   */
  void tell(const std::string & words) const
  {
    const std::filesystem::path next = folder_ / "next";
    std::ofstream(next) << words << " ";
    std::filesystem::rename(next, folder_ / "told"); /* it never sees half of the words */
  }

  /** @brief Counts how often it was asked for something. */
  [[nodiscard]] std::size_t asked(const std::string & word) const
  {
    std::ifstream file(folder_ / "asked");
    std::size_t count = 0;
    for (std::string line; std::getline(file, line);) {
      count += static_cast<std::size_t>(line.rfind(word, 0) == 0);
    }
    return count;
  }

private:
  std::filesystem::path folder_;
};

}  // namespace delsys_api_client::test
