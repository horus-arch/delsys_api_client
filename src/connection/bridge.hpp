/**
 * @file bridge.hpp
 * @brief The connection to the bridge, where every wait has an end. The only file that uses asio.
 */

#pragma once

#include <chrono>
#include <deque>
#include <functional>
#include <optional>
#include <string>
#include <system_error>

#include "connection/bridge_process.hpp"
#include "connection/messages.hpp"
#include <asio/executor_work_guard.hpp>
#include <asio/io_context.hpp>
#include <asio/local/stream_protocol.hpp>
#include <asio/posix/stream_descriptor.hpp>

namespace delsys_api_client
{

/** @brief Something that the bridge has sent without a question. */
struct Arrived
{
  Message message;        /**< the data, or why it has ended */
  Clock::time_point time; /**< when its last byte arrived */
};

/**
 * @brief Starts the bridge, asks it and gets the data. Only one thread may use it at a time.
 *
 * The two programs talk over a socket file in a folder that only this user can open. This program
 * waits there, and the bridge connects.
 */
class Bridge
{
public:
  /**
   * @brief Makes a bridge that does not run.
   * @param is_cancelled When it says true, every wait for an answer ends.
   */
  explicit Bridge(std::function<bool()> is_cancelled);
  ~Bridge() { close(); }
  Bridge(const Bridge &) = delete;
  Bridge & operator=(const Bridge &) = delete;
  Bridge(Bridge &&) = delete;
  Bridge & operator=(Bridge &&) = delete;

  /**
   * @brief Looks for the files of the settings, and starts the bridge.
   * @param settings The settings, checked before.
   * @return BAD_SETTINGS, NOT_FOUND, WRONG_ANSWER or another error, or nothing.
   */
  Error open(const Settings & settings);

  /** @brief Ends it, within Settings::end_timeout. It first stops the base. */
  void close();

  /**
   * @brief Sends a request. When that fails, the connection has ended.
   * @param request All of its bytes.
   */
  void send(const Bytes & request);

  /**
   * @brief Waits for the answer to the last request.
   * @param kind The kind that it must have.
   * @param until Ends the wait.
   * @param answer Gets it.
   * @return NO_ANSWER when none has come, CANCELLED, LINK_LOST, or the words of the bridge when the
   * request did not work. Or nothing.
   */
  Error waitForAnswer(MessageKind kind, Clock::time_point until, Message & answer);

  /**
   * @brief Sends the request to find the base, and waits for the answer.
   * @param until Ends the wait.
   * @param answer Gets it.
   * @return See waitForAnswer().
   */
  Error findBase(Clock::time_point until, Message & answer);

  /**
   * @brief Waits until something is true. Everything arrives only inside this function.
   * @param until Ends the wait.
   * @param is_done Is asked when something has arrived, and each 100 ms.
   * @return False when the time is over.
   */
  bool wait(Clock::time_point until, const std::function<bool()> & is_done);

  /**
   * @brief Says if there is something new. It does not wait.
   * @return True when next() gives something, or when the connection has ended.
   */
  [[nodiscard]] bool hasNews() const { return !arrived_.empty() || !is_open_; }

  /**
   * @brief Gives what has arrived without a question.
   * @return The oldest message, or nothing.
   */
  std::optional<Arrived> next();

  /**
   * @brief Says if the connection has ended.
   * @return LINK_LOST with the reason, or nothing.
   */
  [[nodiscard]] Error lost() const;

private:
  /**
   * @brief Makes the socket file, and waits there for the bridge.
   * @return NOT_FOUND, or nothing.
   */
  Error makeSocket();

  /** @brief Takes the socket file away: nobody else can connect after it. */
  void removeSocket();

  /** @brief Asks asio for the next bytes. */
  void listen();

  /** @brief Asks asio for what the bridge writes about errors: a full pipe would stop it. */
  void listenForErrors();

  /** @brief Takes the messages out of the bytes that have arrived. */
  void sort();

  /**
   * @brief Remembers why the connection has ended.
   * @param reason The words of the system, or our own.
   */
  void fail(const std::string & reason);

  std::function<bool()> is_cancelled_;
  std::chrono::milliseconds end_timeout_{0};
  std::string key_file_;     /**< the whole name */
  std::string license_file_; /**< the whole name */
  std::string folder_;       /**< of the socket file; empty: there is none */
  BridgeProcess process_;

  asio::io_context io_;
  asio::executor_work_guard<asio::io_context::executor_type> guard_{
    io_.get_executor()}; /**< without it, a wait without a connection ends at once */
  asio::local::stream_protocol::acceptor acceptor_; /**< waits for the bridge */
  asio::local::stream_protocol::socket socket_;
  asio::posix::stream_descriptor errors_; /**< what the bridge writes about errors */
  int busy_{0}; /**< how many times asio works with the members of this class */
  bool is_open_{false};
  std::string reason_; /**< why it is not any more */
  Bytes buffer_;
  Bytes error_buffer_;            /**< what the bridge writes about errors */
  Bytes bytes_;                   /**< what is no complete message yet */
  bool keeps_errors_{true};       /**< until the bridge gets the key and the licence */
  std::string error_text_;        /**< what it has written until then */
  std::optional<Message> answer_; /**< to the last request */
  std::deque<Arrived> arrived_;
};

}  // namespace delsys_api_client
