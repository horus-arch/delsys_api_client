/**
 * @file base.cpp
 * @brief Finds the sensors of the base, gets them ready, and finds out where their values are.
 */

#include "connection/base.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <iterator>
#include <optional>
#include <utility>

#include "client/critical.hpp"

namespace delsys_api_client
{
namespace
{

constexpr double kGravity = 9.80665;            /**< one g [m/s^2] */
constexpr double kDegree = M_PI / 180.0;        /**< one degree [rad] */
constexpr double kLowestEmgRate = 500.0;        /**< slower EMG is not raw: it is smoothed [Hz] */
constexpr double kSameCount = 0.05;             /**< rate * interval may differ so much from it */
constexpr double kSameInterval = 1e-6;          /**< two intervals are the same [s] */
constexpr double kSameRange = 1e-9;             /**< two ranges are the same [V] */
constexpr const char * kDigits = "0123456789."; /**< of a number in the text of a mode */

/** @brief The ranges of an analog input [V]. The place in this list is the number for Delsys. */
constexpr std::array<double, 4> kRanges{10.0, 5.0, 1.0, 0.1};

/** @brief A unit that this library knows. */
struct Unit
{
  ChannelKind kind;  /**< the channels that can have it */
  const char * name; /**< in the words of the library of Delsys, in small letters */
  double scale;      /**< to the SI unit */
};

/**
 * @brief Only words that stand in a document of Delsys: a wrong guess between V and mV would be a
 * factor of 1000 that nobody sees.
 */
constexpr Unit kUnits[] = {
  {ChannelKind::EMG, "volts", 1.0},
  {ChannelKind::EMG, "millivolts", 1e-3},
  {ChannelKind::EKG, "volts", 1.0},
  {ChannelKind::EKG, "millivolts", 1e-3},
  {ChannelKind::ACCELERATION, "g", kGravity},
  {ChannelKind::ANGULAR_VELOCITY, "deg_s", kDegree},
  {ChannelKind::ANGULAR_VELOCITY, "degs", kDegree},
  {ChannelKind::MAGNETIC_FIELD, "microtesla", 1e-6},
};

/**
 * @brief Writes a text in small letters.
 * @param text The text.
 * @return The same text in small letters.
 */
std::string small(std::string text)
{
  std::transform(text.begin(), text.end(), text.begin(), [](unsigned char letter) {
    return static_cast<char>(std::tolower(letter));
  });
  return text;
}

/**
 * @brief Finds out what a channel measures.
 * @param channel What the base says about it.
 * @return The kind.
 */
ChannelKind kindOf(const ReadyChannel & channel)
{
  const std::string type = small(channel.type);
  if (type == "emg") {
    return channel.rate < kLowestEmgRate ? ChannelKind::OTHER : ChannelKind::EMG;
  }
  if (type == "acc") {
    return ChannelKind::ACCELERATION;
  }
  if (type == "gyro") {
    return ChannelKind::ANGULAR_VELOCITY;
  }
  if (type == "mag") {
    return ChannelKind::MAGNETIC_FIELD;
  }
  if (type == "ekg" || type == "ecg") {
    return ChannelKind::EKG;
  }
  return type == "skincheck" ? ChannelKind::SKIN_CHECK : ChannelKind::OTHER;
}

/**
 * @brief Finds the factor from the unit of a channel to the SI unit.
 * @param kind What the channel measures.
 * @param unit The word for its unit.
 * @return The factor, or nothing when the word does not fit.
 */
std::optional<double> scaleOf(ChannelKind kind, const std::string & unit)
{
  const std::string word = small(unit);
  const auto * const found = std::find_if(
    std::begin(kUnits), std::end(kUnits),
    [&](const Unit & known) { return known.kind == kind && word == known.name; });
  return found == std::end(kUnits) ? std::nullopt : std::optional<double>(found->scale);
}

/**
 * @brief Finds the three axes that a channel belongs to.
 * @param layout The sensor.
 * @param kind What the channel measures.
 * @return Them, or null for a channel that is no axis.
 */
std::optional<Axes> * axesOf(SensorLayout & layout, ChannelKind kind)
{
  switch (kind) {
    case ChannelKind::ACCELERATION:
      return &layout.acceleration;
    case ChannelKind::ANGULAR_VELOCITY:
      return &layout.angular_velocity;
    case ChannelKind::MAGNETIC_FIELD:
      return &layout.magnetic_field;
    default:
      return nullptr;
  }
}

/**
 * @brief Reads the number that ends at a place in a text, as the 450 in "20-450Hz".
 * @param text The text.
 * @param end The place after it; gets the place where the number begins.
 * @return The number; NaN when there is none.
 */
double numberBefore(const std::string & text, std::size_t & end)
{
  while (end > 0 && text[end - 1] == ' ') {
    --end;
  }
  const std::size_t after = end;
  while (end > 0 && std::string(kDigits).find(text[end - 1]) != std::string::npos) {
    --end;
  }
  return end == after ? kNaN : std::strtod(text.substr(end, after - end).c_str(), nullptr);
}

/**
 * @brief Reads the range and the filter of the EMG from the text of a mode, as
 * "EMG raw (1259 Hz), ..., +/-11mv, 20-450Hz". Delsys writes "mV" in some modes and "mv" in others.
 * @param info The sensor. It gets them; what is not in the text stays NaN.
 */
void readMode(SensorInfo & info)
{
  const std::string sign = "+/-";
  const std::string mode = small(info.mode);
  std::size_t end = mode.find("mv");
  if (end != std::string::npos) {
    const double range = numberBefore(mode, end);
    if (end >= sign.size() && mode.compare(end - sign.size(), sign.size(), sign) == 0) {
      info.emg_range = range * 1e-3;
    }
  }
  for (std::size_t unit = mode.find("hz"); unit != std::string::npos;
       unit = mode.find("hz", unit + 1)) {
    end = unit;
    const double high = numberBefore(mode, end);
    if (!std::isnan(high) && end > 0 && mode[end - 1] == '-') {
      --end;
      info.high_pass = numberBefore(mode, end);
      info.low_pass = high;
    }
  }
}

/**
 * @brief Names a sensor for a person.
 * @param sensor Its settings.
 * @return For example "right_thigh (number 3)".
 */
std::string nameOf(const SensorSettings & sensor)
{
  return sensor.name + " (number " + std::to_string(sensor.number) + ")";
}

/**
 * @brief Turns what the base has found into what a person gets.
 * @param sensor What the base has found.
 * @return The same.
 */
SensorInfo infoOf(const FoundSensor & sensor)
{
  SensorInfo info;
  info.number = sensor.number;
  info.is_on = true;
  info.type = sensor.type;
  info.serial = sensor.serial;
  info.mode = sensor.mode;
  info.modes = sensor.modes;
  readMode(info);
  return info;
}

/**
 * @brief Checks if x, y and z are there, and have the same number of values in a radio frame.
 * @param axes Where they are.
 * @return True when they do.
 */
bool fitTogether(const Axes & axes)
{
  return std::all_of(axes.begin(), axes.end(), [&axes](const Place & place) {
    return place.count > 0 && place.count == axes.front().count;
  });
}

}  // namespace

Base::Base(Bridge & bridge, Settings settings) : bridge_(bridge), settings_(std::move(settings))
{
}

/* -- The base and its sensors ------------------------------------------------------------------ */

Error Base::find()
{
  Message answer;
  if (Error error = bridge_.findBase(Clock::now() + settings_.connect_timeout, answer)) {
    return error;
  }
  const std::optional<BaseMessage> base = readBase(answer);
  if (!base) {
    return {ErrorCode::WRONG_ANSWER, "The bridge says about the base what cannot be read."};
  }
  kind_ = base->kind;
  found_ = base->sensors;
  info_.version = base->version;
  info_.type = base->type;
  info_.serial = base->serial;
  info_.sensors.clear();
  std::transform(found_.begin(), found_.end(), std::back_inserter(info_.sensors), infoOf);
  return {};
}

Error Base::setUp()
{
  PrepareRequest request;
  request.frame_throughput = settings_.frame_throughput;
  Error error = chooseSockets(request);
  error = error ? error : chooseSensors(request);
  if (error) {
    return error;
  }
  Message answer;
  bridge_.send(prepareRequest(request));
  error =
    bridge_.waitForAnswer(MessageKind::READY, Clock::now() + settings_.connect_timeout, answer);
  if (error) {
    return error;
  }
  const std::optional<ReadyMessage> ready = readReady(answer);
  if (!ready || ready->sensors.size() != request.sensors.size()) {
    return {ErrorCode::WRONG_ANSWER, "The bridge says about the sensors what cannot be read."};
  }

  layout_.sensors.resize(settings_.sensors.size());
  auto next = ready->sensors.begin();
  for (std::size_t i = 0; i < settings_.sensors.size(); ++i) {
    if (info_.sensors[i].is_on) {
      if (error = locate(i, *next++); error) {
        return error;
      }
      findWarnings(i);
    }
  }
  info_.frame_interval = layout_.frame_interval;
  info_.inertial_rate = static_cast<double>(layout_.moments) / layout_.frame_interval;

  for (const ReadyChannel & channel : ready->analog) {
    layout_.analog.push_back(layout_.channels++);
    layout_.analog_rate = channel.rate;
  }
  const bool has_rate = layout_.analog_rate > 0.0 || layout_.analog.empty();
  if (layout_.analog.size() != settings_.analog.inputs.size() || !has_rate) {
    return {
      ErrorCode::WRONG_ANSWER, "The library of Delsys does not show all of the analog inputs."};
  }
  return {};
}

Error Base::chooseSensors(PrepareRequest & request)
{
  std::vector<SensorInfo> chosen;
  std::string missing;
  bool is_critical_missing = false;
  for (const SensorSettings & sensor : settings_.sensors) {
    const auto has_number = [&](const SensorInfo & info) { return info.number == sensor.number; };
    const auto found = std::find_if(info_.sensors.begin(), info_.sensors.end(), has_number);
    if (found == info_.sensors.end()) {
      SensorInfo & info = chosen.emplace_back();
      info.number = sensor.number;
      info.name = sensor.name;
      missing += (missing.empty() ? "" : ", ") + nameOf(sensor);
      is_critical_missing |= isCritical(settings_.critical, sensor.name);
      continue;
    }
    const auto second = std::find_if(std::next(found), info_.sensors.end(), has_number);
    if (second != info_.sensors.end()) {
      return {
        ErrorCode::WRONG_ANSWER, "Two sensors have the number " + std::to_string(sensor.number) +
                                   ", with the serial numbers " + found->serial + " and " +
                                   second->serial +
                                   ". Switch one off, or pair it with another number."};
    }
    if (
      !sensor.mode.empty() &&
      std::find(found->modes.begin(), found->modes.end(), sensor.mode) == found->modes.end()) {
      std::string modes;
      for (const std::string & mode : found->modes) {
        modes += "\n  " + mode;
      }
      return {
        ErrorCode::BAD_SETTINGS, nameOf(sensor) + " has no mode \"" + sensor.mode +
                                   "\". Write one of these, letter by letter:" + modes};
    }
    request.sensors.push_back({sensor.number, sensor.mode});
    chosen.push_back(*found);
    chosen.back().name = sensor.name;
  }
  info_.sensors = std::move(chosen);
  if (!missing.empty()) {
    if (is_critical_missing || request.sensors.empty()) {
      return {
        ErrorCode::SENSORS_MISSING,
        "Missing: " + missing + ". Are they on, near the base and paired with it?"};
    }
    warnings_.push_back("Without: " + missing + ". They stay out until the next connection.");
  }
  return {};
}

Error Base::chooseSockets(PrepareRequest & request) const
{
  const TriggerSettings & trigger = settings_.trigger;
  const AnalogSettings & analog = settings_.analog;
  const bool has_inputs = trigger.start.enabled || trigger.stop.enabled;
  const bool needs_centro = trigger.start_output.enabled || trigger.stop_output.enabled ||
                            settings_.sync_output.enabled || !analog.inputs.empty();
  if (kind_ == BaseKind::LITE && has_inputs) {
    return {ErrorCode::BAD_SETTINGS, "A Trigno Lite has no triggers: turn them off."};
  }
  if (kind_ != BaseKind::CENTRO && needs_centro) {
    return {
      ErrorCode::BAD_SETTINGS,
      "Only a Trigno Centro has trigger outputs, a sync output and analog inputs. This base is: " +
        info_.type + "."};
  }
  request.trigger = trigger;
  request.sync_output = settings_.sync_output;
  request.microphone = analog.microphone;
  for (const AnalogInput & input : analog.inputs) {
    const auto * const range = std::find_if(kRanges.begin(), kRanges.end(), [&](double known) {
      return std::abs(known - input.range) < kSameRange;
    });
    const auto number = analog.microphone ? 0 : std::distance(kRanges.begin(), range);
    request.inputs.push_back({input.name, static_cast<std::uint8_t>(number)});
  }
  /* Without any of these the base gets the calls that were tried with a real Centro. */
  request.uses_sockets = kind_ == BaseKind::CENTRO && (needs_centro || has_inputs);
  return {};
}

/* -- Where the values are ---------------------------------------------------------------------- */

Error Base::locate(std::size_t index, const ReadySensor & ready)
{
  const SensorSettings & sensor = settings_.sensors[index];
  SensorInfo & info = info_.sensors[index];
  SensorLayout & layout = layout_.sensors[index];
  info.mode = ready.mode;
  readMode(info);
  if (ready.number != sensor.number || (!sensor.mode.empty() && ready.mode != sensor.mode)) {
    return {
      ErrorCode::WRONG_ANSWER, nameOf(sensor) + " was set to the mode \"" + sensor.mode +
                                 "\", but it has \"" + ready.mode + "\"."};
  }

  layout.is_on = true;
  for (const ReadyChannel & channel : ready.channels) {
    if (channel.is_enabled) {
      if (Error error = sort(index, channel)) {
        return error;
      }
    }
    ++layout_.channels; /* also one that is of no use has a place */
  }
  for (const std::optional<Axes> & axes :
       {layout.acceleration, layout.angular_velocity, layout.magnetic_field}) {
    if (axes && !fitTogether(*axes)) {
      return {
        ErrorCode::WRONG_ANSWER,
        nameOf(sensor) + ": x, y and z of its inertial sensor do not fit together."};
    }
    layout_.moments = std::max(layout_.moments, axes ? axes->front().count : 0);
  }
  if (info.channels.empty()) {
    return {
      ErrorCode::BAD_SETTINGS,
      nameOf(sensor) + " measures nothing in the mode \"" + info.mode + "\". Choose another one."};
  }
  return {};
}

Error Base::sort(std::size_t index, const ReadyChannel & channel)
{
  SensorLayout & layout = layout_.sensors[index];
  std::vector<ChannelInfo> & known = info_.sensors[index].channels;
  const std::string who =
    nameOf(settings_.sensors[index]) + ": its channel \"" + channel.name + "\"";

  ChannelKind kind = kindOf(channel);
  const std::optional<double> scale = scaleOf(kind, channel.unit);
  if (kind == ChannelKind::EKG && !scale) {
    kind = ChannelKind::OTHER; /* it keeps its unit */
  }
  std::optional<Axes> * const axes = axesOf(layout, kind);
  const bool is_other = kind != ChannelKind::EMG && axes == nullptr;
  if (!scale && !is_other) {
    return {
      ErrorCode::WRONG_ANSWER, who + " has the unit \"" + channel.unit +
                                 "\". This library does not know it, and does not guess."};
  }

  Place place{layout_.channels, 0, 0.0, scale.value_or(1.0)};
  if (!countValues(channel, place.count)) {
    const std::string text =
      who + " has " + std::to_string(channel.rate) + " values per second in radio frames of " +
      std::to_string(channel.frame_interval) + " s: not the same number in each one.";
    if (is_other) {
      warnings_.push_back(text + " It is not read.");
      return {};
    }
    return {ErrorCode::WRONG_ANSWER, text};
  }
  place.rate = static_cast<double>(place.count) / layout_.frame_interval;

  if (is_other) {
    layout.others.push_back({place, known.size(), kind});
  } else if (axes == nullptr) {
    layout.emg.push_back(place);
  } else {
    Axes all = axes->value_or(Axes{});
    const char letter = channel.name.empty() ? ' ' : small(channel.name).back();
    const std::size_t axis = std::string("xyz").find(letter);
    if (axis == std::string::npos || all.at(axis).count > 0) {
      return {ErrorCode::WRONG_ANSWER, who + " should be one of x, y and z, and be there once."};
    }
    all.at(axis) = place;
    *axes = all;
  }
  known.push_back({kind, channel.name, channel.type, channel.unit, place.rate});
  return {};
}

bool Base::countValues(const ReadyChannel & channel, std::size_t & count)
{
  const double values = channel.rate * channel.frame_interval;
  const double whole = std::round(values);
  if (!(channel.frame_interval > 0.0 && whole >= 1.0 && std::abs(values - whole) <= kSameCount)) {
    return false; /* also for NaN */
  }
  if (layout_.frame_interval == 0.0) {
    layout_.frame_interval = channel.frame_interval;
  }
  count = static_cast<std::size_t>(whole);
  return std::abs(layout_.frame_interval - channel.frame_interval) <= kSameInterval;
}

void Base::findWarnings(std::size_t index)
{
  const SensorLayout & layout = layout_.sensors[index];
  const std::string name = nameOf(settings_.sensors[index]);
  for (const OtherPlace & other : layout.others) {
    const ChannelInfo & channel = info_.sensors[index].channels[other.channel];
    if (other.kind == ChannelKind::OTHER && small(channel.type) == "emg") {
      warnings_.push_back(
        name + ": \"" + channel.name +
        "\" is no raw EMG. It comes with onOther(), as the base "
        "sends it.");
    }
  }
  if (settings_.magnetometer && layout.isInertial() && !layout.magnetic_field) {
    warnings_.push_back(name + " has no magnetometer in this mode: its heading can drift.");
  }
}

/* -- Commands ---------------------------------------------------------------------------------- */

Error Base::start()
{
  Message answer;
  bridge_.send(simpleRequest(MessageKind::START));
  return bridge_.waitForAnswer(MessageKind::DONE, Clock::now() + settings_.connect_timeout, answer);
}

Error Base::pair(
  int number, std::chrono::milliseconds duration, bool replace,
  const std::function<void(int)> & on_waiting)
{
  const auto is_found = [this](int wanted) {
    return std::any_of(found_.begin(), found_.end(), [&](const FoundSensor & sensor) {
      return sensor.number == wanted;
    });
  };
  if (number == 0) {
    const auto missing = std::find_if(
      settings_.sensors.begin(), settings_.sensors.end(),
      [&](const SensorSettings & sensor) { return !is_found(sensor.number); });
    if (missing == settings_.sensors.end()) {
      return {ErrorCode::PLACE_TAKEN, "The base finds all sensors of the settings already."};
    }
    number = missing->number;
  }
  if (is_found(number) && !replace) {
    return {
      ErrorCode::PLACE_TAKEN, "A sensor has the number " + std::to_string(number) +
                                " already. It loses it only when it may be replaced."};
  }

  bridge_.send(pairRequest(number, replace));
  if (on_waiting) {
    on_waiting(number);
  }
  Message answer;
  Error error = bridge_.waitForAnswer(MessageKind::PAIRED, Clock::now() + duration, answer);
  if (error.code == ErrorCode::NO_ANSWER) {
    bridge_.send(simpleRequest(MessageKind::CANCEL_PAIR));
    error =
      bridge_.waitForAnswer(MessageKind::PAIRED, Clock::now() + settings_.end_timeout, answer);
  }
  if (error && error.code != ErrorCode::NO_ANSWER) {
    return error;
  }
  if (error || !readPaired(answer).value_or(false)) {
    return {
      ErrorCode::NOT_PAIRED, "No sensor was paired with the number " + std::to_string(number) +
                               " in time. Hold its button for 3 s, or touch it with a magnet."};
  }
  return {};
}

}  // namespace delsys_api_client
