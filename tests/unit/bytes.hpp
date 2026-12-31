/**
 * @file bytes.hpp
 * @brief The bytes of a message, written and read a second time, without the code of the library.
 */

#pragma once

#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include "connection/messages.hpp"

namespace delsys_api_client::test
{

/** @brief Writes a message as the bridge does. */
class Written
{
public:
  explicit Written(MessageKind kind) { byte(static_cast<std::uint8_t>(kind)); }

  Written & byte(std::uint8_t value)
  {
    values_.push_back(value);
    return *this;
  }

  Written & number(std::uint32_t value) { return raw(&value, sizeof(value)); }

  Written & real(double value) { return raw(&value, sizeof(value)); }

  Written & text(const std::string & value)
  {
    number(static_cast<std::uint32_t>(value.size()));
    return raw(value.data(), value.size());
  }

  /** @brief The whole message, with its length. */
  [[nodiscard]] Bytes bytes() const
  {
    const auto length = static_cast<std::uint32_t>(values_.size());
    Bytes all(sizeof(length));
    std::memcpy(all.data(), &length, sizeof(length)); /* this computer is little-endian too */
    all.insert(all.end(), values_.begin(), values_.end());
    return all;
  }

  /** @brief The message as the library sees it. */
  [[nodiscard]] Message message() const
  {
    return {static_cast<MessageKind>(values_[0]), {values_.begin() + 1, values_.end()}};
  }

private:
  Written & raw(const void * data, std::size_t size)
  {
    const auto * const begin = static_cast<const std::uint8_t *>(data);
    values_.insert(values_.end(), begin, begin + size);
    return *this;
  }

  Bytes values_;
};

/** @brief Reads a request as the bridge does. One that is too short throws. */
class Read
{
public:
  explicit Read(Bytes values) : values_(std::move(values)) {}

  std::uint8_t byte() { return values_.at(position_++); }

  std::uint32_t number()
  {
    std::uint32_t value = 0;
    for (unsigned i = 0; i < sizeof(value); ++i) {
      value |= static_cast<std::uint32_t>(byte()) << (8 * i);
    }
    return value;
  }

  std::string text()
  {
    std::string value(number(), ' ');
    for (char & letter : value) {
      letter = static_cast<char>(byte());
    }
    return value;
  }

  [[nodiscard]] bool isAtEnd() const { return position_ == values_.size(); }

private:
  Bytes values_;
  std::size_t position_{0};
};

}  // namespace delsys_api_client::test
