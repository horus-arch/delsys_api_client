/**
 * @file messages_test.cpp
 * @brief The bytes between this library and the bridge.
 */

#include "connection/messages.hpp"

#include <gtest/gtest.h>

#include <cmath>

#include "bytes.hpp"

namespace delsys_api_client::test
{
namespace
{

TEST(Messages, TheyAreTakenOutOneAfterTheOther)
{
  Bytes bytes = Written(MessageKind::DONE).bytes();
  const Bytes second = Written(MessageKind::PAIRED).byte(1).bytes();
  bytes.insert(bytes.end(), second.begin(), second.end() - 1);
  ASSERT_EQ(takeMessage(bytes)->kind, MessageKind::DONE);
  EXPECT_FALSE(takeMessage(bytes)) << "its last byte is missing";
  bytes.push_back(1);
  const std::optional<Message> message = takeMessage(bytes);
  ASSERT_TRUE(message);
  EXPECT_EQ(readPaired(*message), true);
  EXPECT_TRUE(bytes.empty());
}

TEST(Messages, ALengthThatIsNotPossibleIsBroken)
{
  EXPECT_FALSE(isBroken({0, 0, 0}));
  EXPECT_TRUE(isBroken({0, 0, 0, 0}));
  EXPECT_TRUE(isBroken({0, 0, 0, 0x7F}));
  Bytes bytes{0, 0, 0, 0x7F, 1};
  EXPECT_FALSE(takeMessage(bytes));
}

TEST(Messages, TheBaseIsRead)
{
  Written written(MessageKind::BASE);
  written.text("2.9.7.0").text("Trigno Centro").text("C-42").byte(1).number(1);
  written.number(7).text("Avanti").text("S-7").text("a").number(2).text("a").text("b");
  const std::optional<BaseMessage> base = readBase(written.message());
  ASSERT_TRUE(base);
  EXPECT_EQ(base->kind, BaseKind::CENTRO);
  EXPECT_EQ(base->serial, "C-42");
  ASSERT_EQ(base->sensors.size(), 1U);
  EXPECT_EQ(base->sensors[0].number, 7);
  EXPECT_EQ(base->sensors[0].modes, (std::vector<std::string>{"a", "b"}));
}

TEST(Messages, TheChannelsAreRead)
{
  Written written(MessageKind::READY);
  written.number(1).number(7).text("a").number(1);
  written.text("ACC X").text("ACC").text("G").real(148.148).real(0.0135).byte(1).number(0);
  const std::optional<ReadyMessage> ready = readReady(written.message());
  ASSERT_TRUE(ready);
  EXPECT_EQ(ready->sensors.at(0).channels.at(0).name, "ACC X");
  EXPECT_DOUBLE_EQ(ready->sensors.at(0).channels.at(0).frame_interval, 0.0135);
  EXPECT_TRUE(ready->sensors.at(0).channels.at(0).is_enabled);
  EXPECT_TRUE(ready->analog.empty());
}

TEST(Messages, AFrameIsRead)
{
  Written written(MessageKind::FRAME);
  written.number(2).real(5.5).number(2).real(-1.5).real(2.5).real(kNaN).number(0);
  const std::optional<FrameMessage> frame = readFrame(written.message());
  ASSERT_TRUE(frame);
  EXPECT_DOUBLE_EQ(frame->channels.at(0).time, 5.5);
  EXPECT_EQ(frame->channels.at(0).values, (std::vector<double>{-1.5, 2.5}));
  EXPECT_TRUE(std::isnan(frame->channels.at(1).time));
}

TEST(Messages, OneThatDoesNotFitIsNothing)
{
  EXPECT_FALSE(readHello(Written(MessageKind::DONE).message())) << "another kind";
  EXPECT_FALSE(readHello(Written(MessageKind::HELLO).number(1).message())) << "too short";
  EXPECT_FALSE(readPaired(Written(MessageKind::PAIRED).byte(1).byte(1).message())) << "too long";
  EXPECT_FALSE(readFrame(Written(MessageKind::FRAME).number(0xFFFFFFFF).message()))
    << "a wrong length must not fill the memory";
  EXPECT_FALSE(readHello(Written(MessageKind::HELLO).number(1).number(50).message()));
}

TEST(Messages, ARequestHasItsBytes)
{
  Bytes bytes = connectRequest("k", "l");
  std::optional<Message> message = takeMessage(bytes);
  ASSERT_TRUE(message);
  EXPECT_TRUE(bytes.empty());
  Read files(message->values);
  EXPECT_EQ(files.text(), "k");
  EXPECT_EQ(files.text(), "l");
  EXPECT_TRUE(files.isAtEnd());

  bytes = pairRequest(300, true);
  message = takeMessage(bytes);
  Read pair(message->values);
  EXPECT_EQ(pair.number(), 300U);
  EXPECT_EQ(pair.byte(), 1);
}

TEST(Messages, TheSocketsHaveThePlacesOfDelsys)
{
  PrepareRequest request;
  request.frame_throughput = 2;
  request.uses_sockets = true;
  request.trigger.stop = {true, 3, 5.0, Edge::FALLING};
  request.sync_output = {true, 4, 3.3, 148};
  request.inputs = {{"force", 2}};
  request.sensors = {{7, "a"}};
  Bytes bytes = prepareRequest(request);
  const std::optional<Message> message = takeMessage(bytes);
  ASSERT_TRUE(message);
  EXPECT_EQ(message->kind, MessageKind::PREPARE);
  Read values(message->values);
  EXPECT_EQ(values.number(), 2U);
  EXPECT_EQ(values.byte(), 0) << "no start trigger";
  EXPECT_EQ(values.byte(), 1) << "a stop trigger";
  EXPECT_EQ(values.byte(), 1);
  const auto line = [&] {
    std::vector<int> result;
    for (int i = 0; i < 4; ++i) {
      result.push_back(values.byte());
    }
    return result;
  };
  EXPECT_EQ(line(), (std::vector<int>{0, 0, 0, 1})) << "start input";
  EXPECT_EQ(line(), (std::vector<int>{0, 0, 0, 1})) << "start output";
  EXPECT_EQ(line(), (std::vector<int>{1, 3, 1, 0})) << "stop input";
  EXPECT_EQ(line(), (std::vector<int>{0, 0, 0, 1})) << "stop output";
  EXPECT_EQ(line(), (std::vector<int>{1, 4, 0, 1})) << "sync output";
  EXPECT_EQ(values.number(), 148U);
  EXPECT_EQ(values.byte(), 0);
  EXPECT_EQ(values.number(), 1U);
  EXPECT_EQ(values.text(), "force");
  EXPECT_EQ(values.byte(), 2);
  EXPECT_EQ(values.number(), 1U);
  EXPECT_EQ(values.number(), 7U);
  EXPECT_EQ(values.text(), "a");
  EXPECT_TRUE(values.isAtEnd());
}

}  // namespace
}  // namespace delsys_api_client::test
