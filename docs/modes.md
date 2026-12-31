# The modes of the sensors

The mode of a sensor says what it measures, and how fast. The library of Delsys knows it only by its text, there are no numbers as in the older Trigno SDK.

> [!NOTE]
> The groups on this page are those of the **Trigno Avanti**. Other sensors, as the Duo or the Quattro, may have other modes. `./build/delsys_api_monitor` shows the modes of each sensor that is on.

```text
EMG raw (1259 Hz), skin check (74 Hz), ACC 16g (148 Hz), GYRO 2000 dps (148 Hz), +/-11mv, 20-450Hz
```

| Part | What it means |
|---|---|
| `EMG raw (1259 Hz)` | the raw EMG, and how many values it has per second |
| `EMG RMS (148Hz, 100ms win)` | the EMG smoothed by the sensor, over 100 ms |
| `skin check (74 Hz)` | how well the electrodes touch the skin |
| `ACC 16g (148 Hz)` | the accelerometer, its largest value and its rate |
| `GYRO 2000 dps (148 Hz)` | the gyroscope, its largest value in degrees per second and its rate |
| `OR 16 bits (74 Hz)` | the orientation that the sensor calculates itself |
| `+/-11mv` | the largest EMG |
| `20-450Hz` | the frequencies of the EMG that stay |

A smaller range is finer, but what is larger is cut off.

## Which one to take

| What you want | EMG | Accelerometer | Gyroscope | Group |
|---|---|---|---|---|
| only the EMG | 2148 Hz | | | 1 |
| only the EMG, faster | 4370 Hz | | | 2 |
| the EMG and the accelerometer | 1926 Hz | 74 Hz | | 3 |
| the EMG and the gyroscope | 1926 Hz | | 74 Hz | 4 |
| **all three** | 1259 Hz | 148 Hz | 148 Hz | 5 |
| all three, with faster motion | 1259 Hz | 519 Hz | 519 Hz | 6 |
| all three, with the fastest acceleration | 1259 Hz | 963 Hz | 74 Hz | 7 |
| all three, with the fastest rotation | 1259 Hz | 296 Hz | 741 Hz | 8 |
| all three, with a fast EMG | 4000 Hz | 74 Hz | 74 Hz | 9 |
| a smoothed EMG, with motion | 148 Hz | 296 Hz | 296 Hz | 10 |
| the EMG and the orientation of the sensor itself | 1482 to 4000 Hz | | | 11 to 15 |
| only motion | | 370 Hz | 370 Hz | 16 |

- The orientation of this library, with the filter VQF, needs both the accelerometer and the gyroscope: groups 5 to 10, and 16.
- The smoothed EMG, the skin check and the orientation of the sensor itself come with `onOther`.

## The modes of an Avanti

An Avanti has 298 modes, because each combination of the values is a mode of its own. These are their texts. Take one value for each letter, and keep the rest letter by letter, also the spaces and `mV` or `mv`:

| Letter | Values |
|---|---|
| `A` | `2`, `4`, `8` or `16` |
| `G` | `250`, `500`, `1000` or `2000` |
| `R` | `5.5mV` or `11mv` |
| `F` | `20-450` or `10-850` |

| Group | Text |
|---|---|
| 1 | `EMG raw (2148 Hz), skin check (74 Hz), +/-R, FHz` |
| 2 | `EMG raw (4370 Hz), skin check (74 Hz), +/-R, FHz` |
| 3 | `EMG raw (1926 Hz), skin check (74 Hz), ACC Ag (74 Hz), +/-R, FHz` |
| 4 | `EMG raw (1926 Hz), skin check (74 Hz), GYRO G dps (74 Hz), +/-R, FHz` |
| 5 | `EMG raw (1259 Hz), skin check (74 Hz), ACC Ag (148 Hz), GYRO G dps (148 Hz), +/-R, 20-450Hz` |
| 6 | `EMG raw (1259 Hz), skin check (74 Hz), ACC Ag (519 Hz), GYRO G dps (519 Hz), +/-R, 20-450Hz` |
| 7 | `EMG raw (1259 Hz), skin check (74 Hz), ACC Ag (963 Hz), GYRO G dps (74 Hz), +/-R, 20-450Hz` |
| 8 | `EMG raw (1259 Hz), skin check (74 Hz), ACC Ag (296 Hz), GYRO G dps (741 Hz), +/-R, 20-450Hz` |
| 9 | `EMG raw (4000 Hz), skin check (74 Hz), ACC Ag (74 Hz), GYRO G dps (74 Hz), +/-R, FHz` |
| 10 | `EMG RMS (148Hz, 100ms win), skin (74Hz), ACC Ag (296Hz), GYRO Gdps (296Hz), +/-R, 20-450Hz` |
| 11 | `EMG raw (1778 Hz), skin check (74 Hz), OR 16 bits (74 Hz), +/-R, 20-450Hz` |
| 12 | `EMG raw (1482 Hz), skin check (74 Hz), OR 32 bits (74 Hz), +/-R, 20-450Hz` |
| 13 | `EMG raw (2370 Hz), skin check (74 Hz), OR 32 bits (222 Hz), +/-R, FHz` |
| 14 | `EMG raw (4000Hz), skin check (74Hz), OR 16bits (74Hz), +/-R, FHz` |
| 15 | `EMG raw (3704Hz), skin check (74Hz), OR 32bits (74Hz), +/-R, FHz` |
| 16 | ` +/-Ag(370Hz), +/-Gdps(370Hz), ODR=2, SBW, 16bits` |

The texts of group 16 begin with a space.

Two more have no rates in their text: `EMG plus accelerometer (+/- 16g), +/-5.5mV, 20-450Hz` and `EMG plus gyro (+/- 2000 dps), +/-5.5mV, 20-450Hz`.

Another version of the library or of the sensor can have other modes. When a text is not in the list of the sensor, `connect` refuses it, and its error has all that are possible.
