/**
 * @file messages.hpp
 * @brief What this library and the bridge say to each other.
 *
 * The bridge is the small .NET program in the folder bridge: only it calls the library of Delsys.
 * bridge/Messages.cs is the other side of this file. When one of them changes, change both, and
 * count kProtocolVersion up.
 *
 * A message is its length (4 bytes, which do not count), its kind (1 byte) and its values. The low
 * byte of a number comes first. A text is its length and its bytes, a list its length and its
 * entries. A length has 4 bytes, a number with a comma 8, a yes or no 1.
 */

#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "delsys_api_client/types.hpp"

namespace delsys_api_client
{

using Bytes = std::vector<std::uint8_t>; /**< as they come from the bridge */

inline constexpr int kProtocolVersion = 6; /**< both sides must have the same */

/** @brief The kinds of messages. */
enum class MessageKind : std::uint8_t
{
  /* from the bridge */
  HELLO = 1,       /**< it runs. HelloMessage */
  BASE = 2,        /**< answer to CONNECT. BaseMessage */
  READY = 3,       /**< answer to PREPARE. ReadyMessage */
  DONE = 4,        /**< answer to START and STOP. No values */
  FAILED = 5,      /**< answer to any request that did not work. FailedMessage */
  FRAME = 6,       /**< data. FrameMessage */
  STOPPED = 7,     /**< the data has ended by itself. No values */
  DATA_FAILED = 8, /**< the data cannot be read any more. FailedMessage */
  PAIRED = 9,      /**< answer to PAIR. One byte: 1 when a sensor came */

  /* to the bridge */
  CONNECT = 65, /**< find the base and its sensors. Texts: name of the key file, of the licence */
  PREPARE = 66, /**< use these sensors. PrepareRequest */
  START = 67,   /**< data on. No values */
  STOP = 68,    /**< data off. No values */
  PAIR = 69,    /**< pair a sensor. Its number, and one byte: 1 replaces the one that is there */
  CANCEL_PAIR = 70, /**< ends the wait of PAIR, which is answered then. No values */
};

/** @brief One message. */
struct Message
{
  MessageKind kind{MessageKind::HELLO};
  Bytes values;
};

/** @brief The bridge runs. */
struct HelloMessage
{
  int version{0};      /**< its kProtocolVersion */
  std::string runtime; /**< version of .NET */
};

/** @brief The kinds of bases that can do different things. */
enum class BaseKind : std::uint8_t
{
  OTHER = 0,  /**< a base station, or one that is not known: it has two trigger inputs */
  CENTRO = 1, /**< Trigno Centro: it has sockets and analog inputs */
  LITE = 2,   /**< Trigno Lite, the USB stick: it has no triggers */
};

/** @brief One sensor that the base has found. */
struct FoundSensor
{
  int number{0}; /**< the one that it was paired with */
  std::string type;
  std::string serial;
  std::string mode;               /**< the text of its mode */
  std::vector<std::string> modes; /**< all that it can have */
};

/** @brief The base and all the sensors that it has found. */
struct BaseMessage
{
  std::string version;              /**< of the library of Delsys */
  std::string type;                 /**< kind of base, for a person */
  std::string serial;               /**< its serial number; can be empty */
  BaseKind kind{BaseKind::OTHER};   /**< the same for this library */
  std::vector<FoundSensor> sensors; /**< all that are paired and on */
};

/** @brief One channel that is ready, in the words of the library of Delsys. */
struct ReadyChannel
{
  std::string name;           /**< for example "ACC X" */
  std::string type;           /**< for example "ACC" */
  std::string unit;           /**< for example "G" */
  double rate{0.0};           /**< values per second [Hz] */
  double frame_interval{0.0}; /**< time between two radio frames [s]; 0: it does not say it */
  bool is_enabled{false};     /**< false: the library says that it is of no use */
};

/** @brief One sensor that is ready. */
struct ReadySensor
{
  int number{0};                      /**< the one that it was paired with */
  std::string mode;                   /**< the text of its mode */
  std::vector<ReadyChannel> channels; /**< in the order of the frames */
};

/** @brief The base is ready to start. */
struct ReadyMessage
{
  std::vector<ReadySensor> sensors; /**< in the order of the request */
  std::vector<ReadyChannel> analog; /**< the analog inputs: they come after the sensors */
};

/** @brief The values of one channel that have come at once. */
struct ChannelValues
{
  double time{0.0};           /**< of the first one, on the clock of the base [s]; NaN: none */
  std::vector<double> values; /**< in the unit of the channel; empty when nothing came */
};

/** @brief What has come at once: one radio frame, several, or only analog inputs. */
struct FrameMessage
{
  std::vector<ChannelValues> channels; /**< in the order of ReadyMessage */
};

/** @brief Why something did not work. */
struct FailedMessage
{
  /** @brief The reasons that this library must know. */
  enum class Reason : std::uint8_t
  {
    OTHER = 0,       /**< see the text */
    NO_BASE = 1,     /**< there is no base */
    CREDENTIALS = 2, /**< the key or the licence cannot be read */
  };
  Reason reason{Reason::OTHER}; /**< for this library */
  std::string text;             /**< for a person; never a part of the key or the licence */
};

/** @brief What the base must do. */
struct PrepareRequest
{
  /** @brief One sensor. */
  struct Sensor
  {
    int number{0};    /**< the one that it was paired with */
    std::string mode; /**< the text of its mode; empty: keep it */
  };
  /** @brief One analog input. */
  struct Input
  {
    std::string name;
    std::uint8_t range{0}; /**< the number that the library of Delsys has for its range */
  };
  int frame_throughput{1};
  bool uses_sockets{false}; /**< set the sockets of a Centro as the next two say */
  TriggerSettings trigger;
  SyncOutputSettings sync_output;
  bool microphone{false}; /**< see AnalogSettings */
  std::vector<Input> inputs;
  std::vector<Sensor> sensors;
};

/**
 * @brief Takes the oldest message out of the bytes that have arrived.
 * @param bytes The bytes; those of the message are taken out.
 * @return The message; nothing when none is complete.
 */
std::optional<Message> takeMessage(Bytes & bytes);

/**
 * @brief Says if the bytes can never become a message.
 * @param bytes The bytes that have arrived.
 * @return True when the length at their beginning is not possible.
 */
bool isBroken(const Bytes & bytes);

/**
 * @brief Reads a HELLO.
 * @param message The message.
 * @return Its values; nothing when it is of another kind, or when its bytes do not fit.
 */
std::optional<HelloMessage> readHello(const Message & message);

/**
 * @brief Reads a BASE.
 * @param message The message.
 * @return Its values; nothing when it is of another kind, or when its bytes do not fit.
 */
std::optional<BaseMessage> readBase(const Message & message);

/**
 * @brief Reads a READY.
 * @param message The message.
 * @return Its values; nothing when it is of another kind, or when its bytes do not fit.
 */
std::optional<ReadyMessage> readReady(const Message & message);

/**
 * @brief Reads a FRAME.
 * @param message The message.
 * @return Its values; nothing when it is of another kind, or when its bytes do not fit.
 */
std::optional<FrameMessage> readFrame(const Message & message);

/**
 * @brief Reads a FAILED or a DATA_FAILED.
 * @param message The message.
 * @return Its values; nothing when it is of another kind, or when its bytes do not fit.
 */
std::optional<FailedMessage> readFailed(const Message & message);

/**
 * @brief Reads a PAIRED.
 * @param message The message.
 * @return True: a sensor came; nothing when it is of another kind, or when its bytes do not fit.
 */
std::optional<bool> readPaired(const Message & message);

/**
 * @brief Writes a CONNECT.
 * @param key_file The whole name of the file with the key.
 * @param license_file The same of the file with the licence.
 * @return All bytes of the request.
 */
Bytes connectRequest(const std::string & key_file, const std::string & license_file);

/**
 * @brief Writes a PREPARE.
 * @param request What the base must do.
 * @return All bytes of the request.
 */
Bytes prepareRequest(const PrepareRequest & request);

/**
 * @brief Writes a PAIR.
 * @param number The number that the sensor gets.
 * @param replace True: a sensor that has it loses it.
 * @return All bytes of the request.
 */
Bytes pairRequest(int number, bool replace);

/**
 * @brief Writes a request without values.
 * @param kind START, STOP or CANCEL_PAIR.
 * @return All bytes of the request.
 */
Bytes simpleRequest(MessageKind kind);

}  // namespace delsys_api_client
