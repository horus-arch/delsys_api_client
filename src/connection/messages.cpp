/**
 * @file messages.cpp
 * @brief What this library and the bridge say to each other.
 */

#include "connection/messages.hpp"

#include <cstddef>
#include <cstring>
#include <utility>

namespace delsys_api_client
{
namespace
{

constexpr std::size_t kLengthSize = 4;         /**< bytes of a length */
constexpr std::uint32_t kLongest = 64U << 20U; /**< a longer message is a mistake */
constexpr std::size_t kUsualSize = 256;        /**< room for a request */
constexpr unsigned kBitsPerByte = 8;           /**< for shifts */
constexpr double kBetweenVolts = 4.0;          /**< between the two voltages 3.3 and 5 */
static_assert(sizeof(double) == 8, "a number with a comma has 8 bytes");

/** @brief Writes a message. */
class Writer
{
public:
  /**
   * @brief Begins a message.
   * @param kind Its kind.
   */
  explicit Writer(MessageKind kind)
  {
    bytes_.reserve(kUsualSize);
    bytes_.resize(kLengthSize); /* finish() writes it */
    byte(static_cast<std::uint8_t>(kind));
  }

  /**
   * @brief Adds one byte.
   * @param value The byte.
   */
  void byte(std::uint8_t value) { bytes_.push_back(value); }

  /**
   * @brief Adds a yes or a no.
   * @param value The value.
   */
  void flag(bool value) { byte(value ? 1 : 0); }

  /**
   * @brief Adds a whole number, or a length.
   * @param value The number.
   */
  void number(std::size_t value)
  {
    for (std::size_t i = 0; i < kLengthSize; ++i) {
      byte(static_cast<std::uint8_t>(value >> (kBitsPerByte * i)));
    }
  }

  /**
   * @brief Adds a text.
   * @param value The text.
   */
  void text(const std::string & value)
  {
    number(value.size());
    bytes_.insert(bytes_.end(), value.begin(), value.end());
  }

  /**
   * @brief Ends the message.
   * @return All of its bytes, with the length in front.
   */
  Bytes finish()
  {
    const std::size_t length = bytes_.size() - kLengthSize;
    for (std::size_t i = 0; i < kLengthSize; ++i) {
      bytes_[i] = static_cast<std::uint8_t>(length >> (kBitsPerByte * i));
    }
    return std::move(bytes_);
  }

private:
  Bytes bytes_; /**< what is written until now */
};

/** @brief Reads the values of a message. After one that is missing it gives only zeros. */
class Reader
{
public:
  /**
   * @brief Begins to read.
   * @param message The message; it must live longer.
   */
  explicit Reader(const Message & message) : bytes_(&message.values) {}

  /**
   * @brief Reads a whole number without a sign.
   * @tparam Number Its type.
   * @return The number.
   */
  template <typename Number>
  Number whole()
  {
    std::uint64_t value = 0;
    if (has(sizeof(Number))) {
      for (std::size_t i = 0; i < sizeof(Number); ++i) {
        value |= static_cast<std::uint64_t>((*bytes_)[position_ + i]) << (kBitsPerByte * i);
      }
      position_ += sizeof(Number);
    }
    return static_cast<Number>(value);
  }

  /**
   * @brief Reads a whole number.
   * @return The number.
   */
  int number() { return static_cast<int>(whole<std::uint32_t>()); }

  /**
   * @brief Reads a yes or a no.
   * @return True for yes.
   */
  bool flag() { return whole<std::uint8_t>() != 0; }

  /**
   * @brief Reads a number with a comma.
   * @return The number.
   */
  double real()
  {
    const auto bits = whole<std::uint64_t>();
    double value = 0.0;
    std::memcpy(&value, &bits, sizeof(value));
    return value;
  }

  /**
   * @brief Reads a text.
   * @return The text.
   */
  std::string text()
  {
    const std::size_t size = length(1);
    const auto begin = bytes_->begin() + static_cast<std::ptrdiff_t>(position_);
    position_ += size;
    return {begin, begin + static_cast<std::ptrdiff_t>(size)};
  }

  /**
   * @brief Reads a list.
   * @param smallest Bytes that an entry has at least: a wrong length must not fill the memory.
   * @param read Reads one entry.
   * @return The entries.
   */
  template <typename Function>
  auto list(std::size_t smallest, Function read)
  {
    std::vector<decltype(read())> entries;
    const std::size_t size = length(smallest);
    entries.reserve(size);
    for (std::size_t i = 0; i < size; ++i) {
      entries.push_back(read());
    }
    return entries;
  }

  /**
   * @brief Says if the message was what it should be.
   * @return True when nothing was missing and nothing is left.
   */
  [[nodiscard]] bool isComplete() const { return !is_short_ && position_ == bytes_->size(); }

private:
  /**
   * @brief Reads the length of a text or a list.
   * @param smallest Bytes that an entry has at least.
   * @return The length; 0 when so many are not there.
   */
  std::size_t length(std::size_t smallest)
  {
    const std::size_t size = whole<std::uint32_t>();
    return has(size * smallest) ? size : 0;
  }

  /**
   * @brief Looks if there are enough bytes, and remembers it when not.
   * @param size How many are needed.
   * @return True when they are there.
   */
  bool has(std::size_t size)
  {
    is_short_ = is_short_ || bytes_->size() - position_ < size;
    return !is_short_;
  }

  const Bytes * bytes_;     /**< the values */
  std::size_t position_{0}; /**< of the next one */
  bool is_short_{false};    /**< something was missing */
};

/**
 * @brief Reads the length at the beginning of the bytes.
 * @param bytes At least kLengthSize bytes.
 * @return The length.
 */
std::uint32_t lengthOf(const Bytes & bytes)
{
  std::uint32_t length = 0;
  for (std::size_t i = 0; i < kLengthSize; ++i) {
    length |= static_cast<std::uint32_t>(bytes[i]) << (kBitsPerByte * i);
  }
  return length;
}

/**
 * @brief Reads the values of a message, and checks that they are all of it.
 * @param message The message.
 * @param fits True when it is of the right kind.
 * @param read Reads the values.
 * @return The values, or nothing.
 */
template <typename Function>
auto readAll(const Message & message, bool fits, Function read)
{
  Reader reader(message);
  using Values = decltype(read(reader));
  std::optional<Values> values;
  if (fits) {
    values = read(reader);
  }
  return reader.isComplete() ? values : std::nullopt;
}

/**
 * @brief Reads channels that are ready.
 * @param reader Reads the message.
 * @return The channels.
 */
std::vector<ReadyChannel> readChannels(Reader & reader)
{
  constexpr std::size_t kSmallest = 3 * kLengthSize + 2 * sizeof(double) + 1;
  return reader.list(kSmallest, [&] {
    ReadyChannel channel;
    channel.name = reader.text();
    channel.type = reader.text();
    channel.unit = reader.text();
    channel.rate = reader.real();
    channel.frame_interval = reader.real();
    channel.is_enabled = reader.flag();
    return channel;
  });
}

/**
 * @brief Writes what a socket does.
 * @param writer Gets it.
 * @param line What it does. One that is off has the socket 0.
 */
void write(Writer & writer, const TriggerLine & line)
{
  writer.flag(line.enabled);
  writer.byte(line.enabled ? static_cast<std::uint8_t>(line.socket) : 0);
  writer.flag(line.volts > kBetweenVolts);
  writer.flag(line.edge == Edge::RISING);
}

}  // namespace

/* -- Messages of the bridge -------------------------------------------------------------------- */

bool isBroken(const Bytes & bytes)
{
  return bytes.size() >= kLengthSize && (lengthOf(bytes) == 0 || lengthOf(bytes) > kLongest);
}

std::optional<Message> takeMessage(Bytes & bytes)
{
  if (bytes.size() < kLengthSize || isBroken(bytes)) {
    return std::nullopt;
  }
  const std::size_t size = kLengthSize + lengthOf(bytes);
  if (bytes.size() < size) {
    return std::nullopt;
  }
  const auto begin = bytes.begin() + kLengthSize;
  const auto end = bytes.begin() + static_cast<std::ptrdiff_t>(size);
  Message message{static_cast<MessageKind>(*begin), {begin + 1, end}};
  bytes.erase(bytes.begin(), end);
  return message;
}

std::optional<HelloMessage> readHello(const Message & message)
{
  return readAll(message, message.kind == MessageKind::HELLO, [](Reader & reader) {
    HelloMessage values;
    values.version = reader.number();
    values.runtime = reader.text();
    return values;
  });
}

std::optional<BaseMessage> readBase(const Message & message)
{
  return readAll(message, message.kind == MessageKind::BASE, [](Reader & reader) {
    BaseMessage values;
    values.version = reader.text();
    values.type = reader.text();
    values.serial = reader.text();
    values.kind = static_cast<BaseKind>(reader.whole<std::uint8_t>());
    values.sensors = reader.list(5 * kLengthSize, [&] {
      FoundSensor sensor;
      sensor.number = reader.number();
      sensor.type = reader.text();
      sensor.serial = reader.text();
      sensor.mode = reader.text();
      sensor.modes = reader.list(kLengthSize, [&] { return reader.text(); });
      return sensor;
    });
    return values;
  });
}

std::optional<ReadyMessage> readReady(const Message & message)
{
  return readAll(message, message.kind == MessageKind::READY, [](Reader & reader) {
    ReadyMessage values;
    values.sensors = reader.list(3 * kLengthSize, [&] {
      ReadySensor sensor;
      sensor.number = reader.number();
      sensor.mode = reader.text();
      sensor.channels = readChannels(reader);
      return sensor;
    });
    values.analog = readChannels(reader);
    return values;
  });
}

std::optional<FrameMessage> readFrame(const Message & message)
{
  return readAll(message, message.kind == MessageKind::FRAME, [](Reader & reader) {
    FrameMessage values;
    values.channels = reader.list(sizeof(double) + kLengthSize, [&] {
      ChannelValues channel;
      channel.time = reader.real();
      channel.values = reader.list(sizeof(double), [&] { return reader.real(); });
      return channel;
    });
    return values;
  });
}

std::optional<FailedMessage> readFailed(const Message & message)
{
  const bool fits = message.kind == MessageKind::FAILED || message.kind == MessageKind::DATA_FAILED;
  return readAll(message, fits, [](Reader & reader) {
    FailedMessage values;
    values.reason = static_cast<FailedMessage::Reason>(reader.whole<std::uint8_t>());
    values.text = reader.text();
    return values;
  });
}

std::optional<bool> readPaired(const Message & message)
{
  return readAll(
    message, message.kind == MessageKind::PAIRED, [](Reader & reader) { return reader.flag(); });
}

/* -- Requests ---------------------------------------------------------------------------------- */

Bytes connectRequest(const std::string & key_file, const std::string & license_file)
{
  Writer writer(MessageKind::CONNECT);
  writer.text(key_file);
  writer.text(license_file);
  return writer.finish();
}

Bytes prepareRequest(const PrepareRequest & request)
{
  Writer writer(MessageKind::PREPARE);
  writer.number(static_cast<std::size_t>(request.frame_throughput));
  writer.flag(request.trigger.start.enabled);
  writer.flag(request.trigger.stop.enabled);
  writer.flag(request.uses_sockets);
  /* The place of a line in this list is the number that the library of Delsys has for it. */
  write(writer, request.trigger.start);
  write(writer, request.trigger.start_output);
  write(writer, request.trigger.stop);
  write(writer, request.trigger.stop_output);
  const SyncOutputSettings & sync = request.sync_output;
  write(writer, {sync.enabled, sync.socket, sync.volts, Edge::RISING});
  writer.number(static_cast<std::size_t>(sync.rate));
  writer.flag(request.microphone);
  writer.number(request.inputs.size());
  for (const PrepareRequest::Input & input : request.inputs) {
    writer.text(input.name);
    writer.byte(input.range);
  }
  writer.number(request.sensors.size());
  for (const PrepareRequest::Sensor & sensor : request.sensors) {
    writer.number(static_cast<std::size_t>(sensor.number));
    writer.text(sensor.mode);
  }
  return writer.finish();
}

Bytes pairRequest(int number, bool replace)
{
  Writer writer(MessageKind::PAIR);
  writer.number(static_cast<std::size_t>(number));
  writer.flag(replace);
  return writer.finish();
}

Bytes simpleRequest(MessageKind kind)
{
  return Writer(kind).finish();
}

}  // namespace delsys_api_client
