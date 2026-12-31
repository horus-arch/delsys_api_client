/**
 * @file bridge.cpp
 * @brief The connection to the bridge, where every wait has an end.
 */

#include "connection/bridge.hpp"

#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cstddef>
#include <cstdlib>
#include <filesystem>
#include <utility>

#include <asio/buffer.hpp>
#include <asio/write.hpp>

namespace delsys_api_client
{
namespace
{

using std::chrono::milliseconds;

constexpr milliseconds kLongestWait{100};   /**< then is_done is asked again */
constexpr milliseconds kLookAgain{20};      /**< whether the bridge still runs, while it starts */
constexpr std::size_t kBufferSize = 65536;  /**< for one read */
constexpr std::size_t kLongestErrors = 600; /**< letters of the errors that are kept */

/**
 * @brief Writes the whole name of a file.
 * @param name Its name; a leading ~ is the home folder.
 * @return The whole name.
 */
std::filesystem::path wholeName(const std::string & name)
{
  std::filesystem::path path(name);
  /* Only reads: a fault only if another thread changes the environment at the same time. */
  const char * const home = std::getenv("HOME");  // NOLINT(concurrency-mt-unsafe)
  if (home != nullptr && (name == "~" || name.rfind("~/", 0) == 0)) {
    path = home + name.substr(1);
  }
  std::error_code code;
  const std::filesystem::path whole = std::filesystem::absolute(path, code);
  return code ? path : whole;
}

/**
 * @brief Finds one of the two files of Delsys.
 * @param setting Name of the setting.
 * @param name Its value.
 * @param file Gets the whole name.
 * @return BAD_SETTINGS, or nothing.
 */
Error findFile(const std::string & setting, const std::string & name, std::string & file)
{
  file = wholeName(name).string();
  std::error_code ignored;
  if (std::filesystem::is_regular_file(file, ignored) && access(file.c_str(), R_OK) == 0) {
    return {};
  }
  /* Its value is not repeated: somebody could have written the key itself there. */
  return {
    ErrorCode::BAD_SETTINGS,
    setting + " must be the name of a file that this program can read, not the text in it."};
}

/**
 * @brief Turns the words of the bridge into an error.
 * @param failed Its words.
 * @return The error.
 */
Error errorOf(const FailedMessage & failed)
{
  switch (failed.reason) {
    case FailedMessage::Reason::NO_BASE:
      return {ErrorCode::NOT_FOUND, failed.text};
    case FailedMessage::Reason::CREDENTIALS:
      return {ErrorCode::NOT_ALLOWED, failed.text};
    default:
      return {ErrorCode::WRONG_ANSWER, "The library of Delsys says: " + failed.text};
  }
}

}  // namespace

Bridge::Bridge(std::function<bool()> is_cancelled)
: is_cancelled_(std::move(is_cancelled)),
  acceptor_(io_),
  socket_(io_),
  errors_(io_),
  buffer_(kBufferSize),
  error_buffer_(kBufferSize)
{
}

/* -- Start and end ----------------------------------------------------------------------------- */

Error Bridge::open(const Settings & settings)
{
  close();
  end_timeout_ = settings.end_timeout;
  const std::string program = (wholeName(settings.api_folder) / "delsys_api_bridge").string();
  if (access(program.c_str(), X_OK) != 0) {
    return {
      ErrorCode::BAD_SETTINGS, "There is no program " + program +
                                 ". Build it with tools/build_bridge.sh, and write its folder into "
                                 "api_folder."};
  }
  Error error = findFile("key_file", settings.key_file, key_file_);
  error = error ? error : findFile("license_file", settings.license_file, license_file_);
  error = error ? error : makeSocket();
  int errors = -1;
  error = error ? error : process_.start(program, folder_ + "/bridge", errors);
  if (error) {
    close();
    return error;
  }
  errors_.assign(errors);
  listenForErrors();

  /* Nothing wakes this program when the bridge ends before it connects: look now and then. */
  const Clock::time_point until = Clock::now() + settings.connect_timeout;
  const auto has_answer = [this] { return answer_ || is_cancelled_(); };
  while (!has_answer() && process_.isRunning() && Clock::now() < until) {
    wait(std::min(until, Clock::now() + kLookAgain), has_answer);
  }
  if (!answer_ && !is_cancelled_()) {
    const bool is_running = process_.isRunning();
    wait(Clock::now() + kLookAgain, [] { return false; }); /* its last words */
    error = {
      ErrorCode::NOT_FOUND, "The bridge " + program +
                              (is_running ? " does not answer in time." : " has ended at once.") +
                              (error_text_.empty() ? "" : " It says: " + error_text_)};
  } else {
    Message answer;
    error = waitForAnswer(MessageKind::HELLO, until, answer);
    const std::optional<HelloMessage> hello = readHello(answer);
    if (!error && (!hello || hello->version != kProtocolVersion)) {
      error = {
        ErrorCode::WRONG_ANSWER, "The bridge " + program +
                                   " is of another version than this library. Build it again with "
                                   "tools/build_bridge.sh."};
    }
  }
  if (error) {
    close();
  }
  return error;
}

Error Bridge::makeSocket()
{
  /* Only reads: a fault only if another thread changes the environment at the same time. */
  const char * const own = std::getenv("XDG_RUNTIME_DIR");  // NOLINT(concurrency-mt-unsafe)
  for (const std::string & where : {std::string(own == nullptr ? "" : own), std::string("/tmp")}) {
    std::string name = where + "/delsys_api_XXXXXX";
    if (!where.empty() && mkdtemp(name.data()) != nullptr) { /* only this user can open it */
      folder_ = name;
      break;
    }
  }
  if (folder_.empty()) {
    return {
      ErrorCode::NOT_FOUND,
      "No folder for the socket of the bridge: " + std::generic_category().message(errno) + "."};
  }

  std::error_code code;
  acceptor_.open(asio::local::stream_protocol(), code);
  if (!code) {
    acceptor_.bind(asio::local::stream_protocol::endpoint(folder_ + "/bridge"), code);
  }
  if (!code) {
    acceptor_.listen(1, code);
  }
  if (code) {
    return {ErrorCode::NOT_FOUND, "No socket for the bridge: " + code.message() + "."};
  }
  ++busy_;
  acceptor_.async_accept(socket_, [this](const std::error_code & failure) {
    --busy_;
    removeSocket();
    if (!failure) {
      is_open_ = true;
      listen();
    }
  });
  return {};
}

void Bridge::removeSocket()
{
  std::error_code ignored;
  acceptor_.close(ignored);
  if (!folder_.empty()) {
    std::filesystem::remove(folder_ + "/bridge", ignored);
    std::filesystem::remove(folder_, ignored);
    folder_.clear();
  }
}

void Bridge::close()
{
  std::error_code ignored;
  removeSocket();
  socket_.close(ignored); /* the bridge sees this, stops the base and ends */
  const Clock::time_point until = Clock::now() + end_timeout_;
  while (process_.isRunning() && Clock::now() < until) {
    wait(std::min(until, Clock::now() + kLookAgain), [] { return false; }); /* reads its errors */
  }
  process_.stop(milliseconds(0));
  errors_.close(ignored);
  while (busy_ > 0) { /* asio must let go of the members */
    io_.run_one();
  }
  is_open_ = false;
  reason_.clear();
  bytes_.clear();
  keeps_errors_ = true;
  error_text_.clear();
  answer_.reset();
  arrived_.clear();
}

/* -- Questions --------------------------------------------------------------------------------- */

void Bridge::send(const Bytes & request)
{
  answer_.reset();
  if (!is_open_) {
    return;
  }
  std::error_code code;
  asio::write(socket_, asio::buffer(request), code);
  if (code) {
    fail(code.message());
  }
}

Error Bridge::waitForAnswer(MessageKind kind, Clock::time_point until, Message & answer)
{
  wait(until, [this] { return answer_ || !is_open_ || is_cancelled_(); });
  if (is_cancelled_()) {
    return {ErrorCode::CANCELLED, "disconnect() was called."};
  }
  if (!answer_) {
    return is_open_ ? Error{ErrorCode::NO_ANSWER, "The bridge does not answer in time."} : lost();
  }
  answer = std::move(*answer_);
  answer_.reset();
  if (const std::optional<FailedMessage> failed = readFailed(answer)) {
    return errorOf(*failed);
  }
  if (answer.kind != kind) {
    return {ErrorCode::WRONG_ANSWER, "The bridge gives the answer to another question."};
  }
  return {};
}

Error Bridge::findBase(Clock::time_point until, Message & answer)
{
  keeps_errors_ = false; /* from here on it knows the key and the licence */
  error_text_.clear();
  send(connectRequest(key_file_, license_file_));
  return waitForAnswer(MessageKind::BASE, until, answer);
}

/* -- What arrives ------------------------------------------------------------------------------ */

bool Bridge::wait(Clock::time_point until, const std::function<bool()> & is_done)
{
  while (!is_done()) {
    const Clock::time_point now = Clock::now();
    if (now >= until) {
      return false;
    }
    io_.run_one_until(std::min(until, now + kLongestWait));
  }
  return true;
}

std::optional<Arrived> Bridge::next()
{
  if (arrived_.empty()) {
    return std::nullopt;
  }
  Arrived oldest = std::move(arrived_.front());
  arrived_.pop_front();
  return oldest;
}

Error Bridge::lost() const
{
  if (is_open_) {
    return {};
  }
  return {
    ErrorCode::LINK_LOST,
    "The bridge has ended (" + reason_ + "). The library of Delsys runs in it. Connect again."};
}

void Bridge::listen()
{
  ++busy_;
  socket_.async_read_some(
    asio::buffer(buffer_), [this](const std::error_code & code, std::size_t size) {
      --busy_;
      if (code) {
        fail(code.message());
        return;
      }
      bytes_.insert(
        bytes_.end(), buffer_.begin(), buffer_.begin() + static_cast<std::ptrdiff_t>(size));
      sort();
      if (is_open_) {
        listen();
      }
    });
}

void Bridge::listenForErrors()
{
  ++busy_;
  errors_.async_read_some(
    asio::buffer(error_buffer_), [this](const std::error_code & code, std::size_t size) {
      --busy_;
      if (keeps_errors_) {
        size = std::min(size, kLongestErrors - error_text_.size());
        error_text_.append(
          error_buffer_.begin(), error_buffer_.begin() + static_cast<std::ptrdiff_t>(size));
      }
      if (!code) {
        listenForErrors();
      }
    });
}

void Bridge::sort()
{
  while (std::optional<Message> message = takeMessage(bytes_)) {
    switch (message->kind) {
      case MessageKind::FRAME:
      case MessageKind::STOPPED:
      case MessageKind::DATA_FAILED:
        arrived_.push_back({std::move(*message), Clock::now()});
        break;
      default:
        answer_ = std::move(*message);
        break;
    }
  }
  if (isBroken(bytes_)) {
    fail("it sends no messages");
  }
}

void Bridge::fail(const std::string & reason)
{
  std::error_code ignored;
  is_open_ = false;
  reason_ = reason;
  socket_.close(ignored);
}

}  // namespace delsys_api_client
