# delsys_api_client

[![Build](https://github.com/horus-arch/delsys_api_client/actions/workflows/build.yml/badge.svg)](https://github.com/horus-arch/delsys_api_client/actions/workflows/build.yml)
[![Test](https://github.com/horus-arch/delsys_api_client/actions/workflows/test.yml/badge.svg)](https://github.com/horus-arch/delsys_api_client/actions/workflows/test.yml)
[![Lint](https://github.com/horus-arch/delsys_api_client/actions/workflows/lint.yml/badge.svg)](https://github.com/horus-arch/delsys_api_client/actions/workflows/lint.yml)
[![License: MIT](https://img.shields.io/badge/License-MIT-blue.svg)](LICENSE)

C++ library for the **Delsys Trigno wireless EMG sensors** on Linux, through the [Delsys API](https://delsys.com/product/delsys-api/): the base is connected to this computer, without Windows.

<p align="center">
  <img src="docs/images/trigno_centro.png" width="48%" alt="Trigno Centro with its charging station">
  <img src="docs/images/trigno_lite.png" width="48%" alt="Trigno Lite with its charging case">
</p>

## Features

- Raw EMG of all sensors of the base, in volts
- Acceleration, angular velocity and magnetic field
- Orientation, with the filter VQF or a complementary filter
- Gyroscope calibration
- Foot switches, load cells, goniometers and EKG
- Mode of each sensor
- Pairing
- Start and stop trigger
- Trigno Centro: trigger outputs, sync output, analog inputs and microphone
- Critical and optional sensors
- Rate and calibration report

## Architecture

The library of Delsys is written for .NET. So a small .NET program, the **bridge**, calls it, and this library starts the bridge and talks to it. If the library of Delsys crashes, your program goes on, and gets an error.

The thread of this library reads the data, finds the values of each sensor, gives them their units and times, and calls your callbacks. The EMG and the inertial data get their times from the same clock.

The data can come to you, or you ask for it: each callback of the data has its `getLatest`, which copies the newest value and never waits. That is for a loop with its own rate, as a controller. A callback gets every value, `getLatest` only the last one.

```mermaid
flowchart LR
    subgraph caller["Caller thread"]
        direction TB
        connection["<b>Connection</b><br/>connect · disconnect<br/>startStreaming · stopStreaming"]
        setup["<b>Sensors</b><br/>scan · pairSensor"]
        calibration["<b>Calibration</b><br/>calibrate"]
    end

    subgraph program["The bridge, a program of its own"]
        direction TB
        api["library of Delsys<br/>.NET"]
        base(("Trigno base<br/>USB"))
        api <--> base
    end

    subgraph library["Library thread"]
        direction TB
        frames["Frames<br/>messages to radio frames"]
        client["Client<br/>time · losses"]
        sensor["Sensor, one for each Trigno<br/>units · rate"]
        filter["OrientationFilter<br/>offset · orientation"]
        frames --> client --> sensor --> filter
    end

    subgraph callbacks["Callbacks"]
        direction TB
        error["onError<br/>onWarning"]
        data["onEmg<br/>onOther<br/>onAnalog"]
        inertial["onInertial"]
    end

    connection <-->|"questions, answers"| program
    setup <--> program
    calibration --> filter
    program -->|"socket"| frames
    client -->|"silent or lost"| error
    sensor --> data
    filter --> inertial
```

## The folder

| Folder | What goes in |
|---|---|
| `include/delsys_api_client/` | the headers for whoever uses the library |
| `src/` | the code, in groups: `client`, `connection`, `sensors`, `filters` and `timing` |
| `bridge/` | the .NET program that calls the library of Delsys |
| `tools/` | the script that builds the bridge |
| `examples/` | a small program that lists and pairs sensors, and prints their data |
| `tests/` | the tests, without and with a base |
| `docs/` | [the modes of the sensors](docs/modes.md), the pictures, and the settings for the pages of the code |
| `third_party/` | the filters VQF and imu_tools |
| `cmake/` | warnings, sanitizers |

## Requirements

Ubuntu 24.04, with the base on its USB. From [Delsys](https://delsys.com/product/delsys-api/) you need three things. None of them is in this repository, and none may come in:

- the Delsys API for Linux, `Delsys Linux.zip`
- your key
- your licence

| What | Version | For |
|---|---|---|
| Asio (`libasio-dev`) | 1.28 | the socket to the bridge |
| CMake | 3.16 | building |
| C++ compiler | C++17 | building |
| .NET SDK (`dotnet-sdk-8.0`) | 8.0 | the bridge |
| `libusb-1.0-0-dev`, `libudev-dev`, `pkg-config`, `unzip` | any | the USB drivers of Delsys |
| GTest | any | the tests |
| Doxygen, Graphviz | any | the documentation, optional |

## Build

The library:

```bash
make build
```

The bridge, once, into a folder outside of every repository:

```bash
tools/build_bridge.sh "$HOME/Downloads/Delsys Linux.zip" ~/delsys/bridge
```

The first command also builds the example and the tests. `make` alone shows all commands. `colcon build` works too, for the library, and leaves the tests out. All options are explained at the top of [CMakeLists.txt](CMakeLists.txt). Another CMake project uses the library with `find_package(delsys_api_client REQUIRED)` and the target `delsys_api_client::delsys_api_client`.

## Usage

1. Write your key into `~/delsys/key.txt`, and your licence into `~/delsys/license.txt`. Then nobody else may read them:

```bash
chmod 600 ~/delsys/key.txt ~/delsys/license.txt
```

2. Only root may open the base at first. The script that built the bridge ends with the rule that lets your user do it.
3. Switch the sensors on, and see what the base has:

```bash
./build/delsys_api_monitor
```

4. Print the data of the sensors 1 and 2, until Ctrl-C:

```bash
./build/delsys_api_monitor 1 2
```

For your own program, start from [examples/delsys_api_monitor.cpp](examples/delsys_api_monitor.cpp). Every call is explained in [client.hpp](include/delsys_api_client/client.hpp), every setting and every value in [types.hpp](include/delsys_api_client/types.hpp).

### Modes

The mode of a sensor says what it measures, and how fast. It is a text, and the monitor lists all that a sensor can have, as:

```text
EMG raw (1259 Hz), skin check (74 Hz), ACC 16g (148 Hz), GYRO 2000 dps (148 Hz), +/-11mv, 20-450Hz
```

Write it into the settings letter by letter. Without one the sensor keeps the mode that it has. The orientation needs both the accelerometer and the gyroscope. [docs/modes.md](docs/modes.md) explains the text, and has all modes of a Trigno Avanti in groups. Other sensors may have other modes: the monitor shows them.

### Pairing

A sensor is paired once, and keeps its number in the base. This pairs one with the number 3:

```bash
./build/delsys_api_monitor pair 3
```

Then hold the button of the sensor for 3 s. An Avanti has no button: touch a magnet with it, as the lock of the charging case. The base finds only sensors that are on, so the number of a sensor that is off looks free.

### Bases

| Base | What it can do |
|---|---|
| Trigno Centro | all of this library |
| Base station | the sensors, and the start and the stop trigger |
| Trigno Lite | the sensors |

The base needs no setting: the library of Delsys takes the one that is connected. What a base does not have is refused with an error.

> [!NOTE]
> Nobody has seen a Trigno Lite work on Linux yet: the USB driver of Delsys for Linux opens only a Centro. If it is not found, install `libusb-0.1-4`, which another driver of Delsys needs, and try once more. If it is still not found, ask Delsys.

### Axes and units

| Value | Unit | Axes |
|---|---|---|
| EMG, EKG, analog inputs | V | |
| Acceleration, with gravity | m/s² | sensor |
| Angular velocity | rad/s | sensor |
| Magnetic field | T | sensor |
| Orientation of the sensor | quaternion w, x, y, z | fixed frame, z up |

What the radio has lost is `NaN`. The axes of the sensors are drawn in the Trigno Wireless EMG System User Guide of Delsys.

> [!IMPORTANT]
> - **The key and the licence never go into git.** `.gitignore` leaves files with such names out, and [.dev/check_no_key.sh](.dev/check_no_key.sh) looks for them in all files.
> - **The time is that of the reception,** made regular with the rate of the radio. The base gives only the time since the start. The delay of the radio and of the library of Delsys is not known, and is not in it. With `time_source` set to `ARRIVAL` it is the plain arrival.
> - **The heading is not known** without a magnetometer: it begins at 0, and drifts slowly.
> - **Nothing calibrates by itself.** Keep all sensors still for `calibrate`: it measures the offset of each gyroscope in 3 s, and the orientation begins again with heading 0. VQF also corrects up to 2 °/s by itself, but only for the orientation; the complementary filter corrects nothing.
> - **After some time without data the calibration of a sensor is lost,** as with a new connection: nobody knows how it has turned. The data goes on, `report()` says "not calibrated", and `calibrate` starts it again.
> - **You say what must work,** with `critical`: `all`, `none`, or the names of some sensors. Without them `connect` fails, and losing one later is an error. The rest is only a warning in `report()`.
> - **For the EMG alone** set `inertial` to `false`: then nothing asks for a calibration.
> - **Nothing connects again by itself.** The library says when the connection has ended, and [the example](examples/delsys_api_monitor.cpp) shows how to connect again. Then calibrate again.
> - **One program at a time** can use the base.

### When something goes wrong

| What you see | What to do |
|---|---|
| the bridge is not found | build it, and compare `api_folder` |
| the key or the licence is refused | one text in each file, as Delsys has sent it |
| no base is found | plug it in, switch it on, and add the USB rule; close other programs that use it |
| a sensor is not found | take it out of the charging case, switch it on, or pair it |
| a sensor does not have the mode | copy the text from the list of the monitor |
| too little data arrives | bring the base nearer |
| the bridge does not answer in time | connect again |
| another device at a serial port (`/dev/ttyACM0`) cannot be opened | the library of Delsys opens such a port and keeps it: connect the other device before the base |

## Tests

The unit tests need no device: a small fake bridge simulates the behavior of a real base.

| Tests | Needs | What they check |
|---|---|---|
| Unit | nothing | messages of the bridge, places of the values, units, times and errors |
| Feature | a base | each feature, one by one |
| Performance | a base | rate, jitter, and the latency of each layer |

The unit tests:

```bash
make test
```

For the other two, lay the sensors flat and still on a table. You can name the numbers of the sensors, as `1 2`; without them all sensors that are on take part. A sensor whose mode has no raw EMG, accelerometer or gyroscope gets one that has them. The last three feature tests ask you to put a sensor into its charging case, to pull the cable of the base, and to give a pulse to the start trigger. Without them: `--gtest_filter=-Interactive*`.

```bash
./build/feature_test
```

```bash
./build/performance_test --seconds 60
```

The performance test prints its results, and saves them with all values in `performance_results/`. A failed limit is not always a fault of the software: the distance to the base or a busy computer can cause it too. The licence of Delsys does not let you publish them.

## Documentation

- **The Delsys API:** [page of Delsys](https://delsys.com/product/delsys-api/), and the documents in its zip
- **The code:** this writes `build/docs/html/index.html`

```bash
make docs
```

## Contributing

- Install the tools once, and the checks at each commit once in your clone:

```bash
sudo apt install make clang-format clang-tidy cppcheck pre-commit doxygen graphviz
```

```bash
pre-commit install
```

- `make format` corrects the format. `make check` runs everything quick, and looks for a key or a licence: do it before a push.
- Only the unit tests run on GitHub. Before a pull request, build the bridge, and run the feature and performance tests with a base.
- A new feature needs a test.

## Acknowledgements

- Daniel Laidig, for [VQF](https://github.com/dlaidig/vqf), the orientation filter used in this library ([license](third_party/vqf/LICENSE)). The method is described in D. Laidig and T. Seel, [VQF: Highly accurate IMU orientation estimation with bias estimation and magnetic disturbance rejection](https://doi.org/10.1016/j.inffus.2022.10.014), Information Fusion, 2023.
- Roberto G. Valenti, for the complementary filter of [imu_tools](https://github.com/CCNYRoboticsLab/imu_tools), also used in this library ([license](third_party/imu_tools/LICENSE)). The method is described in R. G. Valenti, I. Dryanovski and J. Xiao, [Keeping a Good Attitude: A Quaternion-Based Orientation Filter for IMUs and MARGs](https://doi.org/10.3390/s150819302), Sensors, 2015.

## License

MIT, see [LICENSE](LICENSE). The library of Delsys has its own licence, and is not in this repository.
