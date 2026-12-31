/**
 * @file bridge_process.hpp
 * @brief The bridge as a program that runs beside this one.
 */

#pragma once

#include <sys/types.h>

#include <chrono>
#include <string>

#include "delsys_api_client/types.hpp"

namespace delsys_api_client
{

/**
 * @brief Starts the bridge, and makes sure that it ends.
 *
 * It gets no Ctrl-C: first it must stop the base. It ends by itself when its connection to this
 * program ends, so also when this program crashes.
 */
class BridgeProcess
{
public:
  BridgeProcess() = default;
  ~BridgeProcess() { stop(std::chrono::milliseconds(0)); }
  BridgeProcess(const BridgeProcess &) = delete;
  BridgeProcess & operator=(const BridgeProcess &) = delete;
  BridgeProcess(BridgeProcess &&) = delete;
  BridgeProcess & operator=(BridgeProcess &&) = delete;

  /**
   * @brief Starts it.
   * @param program Name of the program.
   * @param argument What it gets on its command line. Everybody on this computer can see that.
   * @param errors Gets the end of a pipe with what it writes about errors. Close it later.
   * @return NOT_FOUND, or nothing.
   */
  Error start(const std::string & program, const std::string & argument, int & errors);

  /**
   * @brief Says if it runs.
   * @return True from start() until its end.
   */
  bool isRunning();

  /**
   * @brief Waits for its end, and kills it when it does not come. Its connection must be closed.
   * @param timeout Longest wait.
   */
  void stop(std::chrono::milliseconds timeout);

private:
  pid_t pid_{0}; /**< its number; 0: it does not run */
};

}  // namespace delsys_api_client
