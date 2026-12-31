/**
 * @file bridge_process.cpp
 * @brief The bridge as a program that runs beside this one.
 */

#include "connection/bridge_process.hpp"

#include <fcntl.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>

#include <array>
#include <cerrno>
#include <csignal>
#include <system_error>
#include <thread>

namespace delsys_api_client
{
namespace
{

constexpr std::chrono::milliseconds kLookAgain{5}; /**< while it ends */

}  // namespace

Error BridgeProcess::start(const std::string & program, const std::string & argument, int & errors)
{
  std::array<int, 2> pipe{};
  if (pipe2(pipe.data(), O_CLOEXEC) != 0) {
    return {
      ErrorCode::NOT_FOUND, "No pipe for the bridge: " + std::generic_category().message(errno)};
  }

  /* It gets nothing of this program: no files, and no signals that are switched off. What it writes
   * goes to nobody: the USB driver of Delsys writes there too. */
  posix_spawn_file_actions_t files;
  posix_spawn_file_actions_init(&files);
  posix_spawn_file_actions_addopen(&files, STDIN_FILENO, "/dev/null", O_RDONLY, 0);
  posix_spawn_file_actions_addopen(&files, STDOUT_FILENO, "/dev/null", O_WRONLY, 0);
  posix_spawn_file_actions_adddup2(&files, pipe[1], STDERR_FILENO);
  posix_spawn_file_actions_addclosefrom_np(&files, STDERR_FILENO + 1);
  sigset_t none;
  sigemptyset(&none);
  sigset_t usual;
  sigemptyset(&usual);
  for (const int signal : {SIGINT, SIGTERM, SIGPIPE, SIGCHLD}) {
    sigaddset(&usual, signal);
  }
  posix_spawnattr_t attributes;
  posix_spawnattr_init(&attributes);
  posix_spawnattr_setpgroup(&attributes, 0); /* a group of its own: no Ctrl-C */
  posix_spawnattr_setsigmask(&attributes, &none);
  posix_spawnattr_setsigdefault(&attributes, &usual);
  posix_spawnattr_setflags(
    &attributes, POSIX_SPAWN_SETPGROUP | POSIX_SPAWN_SETSIGMASK | POSIX_SPAWN_SETSIGDEF);

  std::string name = program;
  std::string word = argument;
  std::array<char *, 3> words{name.data(), word.data(), nullptr};
  const int code = posix_spawn(&pid_, program.c_str(), &files, &attributes, words.data(), environ);
  posix_spawnattr_destroy(&attributes);
  posix_spawn_file_actions_destroy(&files);
  ::close(pipe[1]);
  if (code != 0) {
    pid_ = 0;
    ::close(pipe[0]);
    return {
      ErrorCode::NOT_FOUND,
      "The bridge " + program + " does not start: " + std::generic_category().message(code) + "."};
  }
  errors = pipe[0];
  return {};
}

bool BridgeProcess::isRunning()
{
  if (pid_ != 0) {
    int status = 0;
    const pid_t ended = waitpid(pid_, &status, WNOHANG);
    if (ended == pid_ || (ended < 0 && errno == ECHILD)) {
      pid_ = 0;
    }
  }
  return pid_ != 0;
}

void BridgeProcess::stop(std::chrono::milliseconds timeout)
{
  const Clock::time_point until = Clock::now() + timeout;
  while (isRunning() && Clock::now() < until) {
    std::this_thread::sleep_for(kLookAgain);
  }
  if (isRunning()) {
    ::kill(-pid_, SIGKILL);
    int status = 0;
    while (waitpid(pid_, &status, 0) < 0 && errno == EINTR) {
    }
    pid_ = 0;
  }
}

}  // namespace delsys_api_client
