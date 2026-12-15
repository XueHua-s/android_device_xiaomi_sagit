# Supplemental sagit thermal limits

The factory `vendor.thermal-engine` still runs in Android and charger mode.
The device-specific `vendor.sagit-thermal` service runs only in Android.
It reads the two supplemental files in `/vendor/etc/sagit/` at startup.
Their format is private to this service. Keep the Qualcomm files in
`/vendor/etc/` and the original thermal daemon command unchanged.

| Profile | First limit | Second limit |
| --- | --- | --- |
| daily | 75 °C | 80 °C |
| game | 80 °C | 85 °C |

The hottest CPU or GPU TSENS sample determines the limit on CPU4–7.
The service requests 1,804,800 or 1,497,600 kHz through the kernel's
`sagit_thermal_vote` parameter. The kernel rounds down to an available
frequency and retains any tighter ceiling. Each limit clears below its
threshold minus 5 °C. A request of zero releases this vote only.

The two configuration values are in tenths of a degree Celsius, matching
the MSM8998 TYPE3 driver. A missing sensor or a reading outside 15–150 °C
selects the second limit until valid readings return. A missing or invalid
configuration disables game mode and retains a valid daily profile or
the built-in 75/80 °C defaults. Failed votes are retried. This can occur
while every big CPU is offline.

Game mode requires a short lease in `vendor.sagit.thermal.game_until_ms`.
Use an absolute `CLOCK_BOOTTIME` deadline up to 30,000 ms ahead. Renew
before expiry and send zero on exit. The service checks the deadline on
each sample. It never acquires a wake lock.

## Checks

Run `./test-thermal.sh` on a host with a C++17 compiler and UBSan. It reads
the shipped profiles and exercises invalid files, simulated TSENS zones,
lease expiry, profile changes, hysteresis, and writes to a temporary file.

On a debug build, inspect `init.svc.vendor.thermal-engine`,
`init.svc.vendor.sagit-thermal`, the `SagitThermal` log tag, and
`/sys/module/sagit_thermal_vote/parameters/big_max_khz`. Compare the vote
with the actual policy ceiling. Check for SELinux denials, confirm the
installed Thermal HAL and review `dumpsys thermalservice`. This service
does not publish Android Thermal HAL callbacks. Its logs cannot establish
HAL reporting or an emergency shutdown threshold. Keep factory TSENS,
charger and battery protections intact during testing.

## Game mode on the tuned build

The AIDL QTI Power HAL links `libpower_sagit` through its existing
`qtipower.mode_ext_lib` extension. The matching platform patch adds the
GAME and GAME_LOADING bits to `getSupportInfo` and initializes the
extension before Binder registration. Qualcomm's `powerhint.xml` stays
in use for the existing hints.

The extension requires both GAME and an unexpired `sys.sagit.game.lease`
from system_server. This contains the profile ID and a CLOCK_BOOTTIME
deadline in milliseconds separated by a colon. The extension checks
renewals while GAME is enabled and publishes `vendor.sagit.game.active`
with the loading start time appended. It clears this property to `0:0:0`
on exit or HAL restart. A positive GAME_LOADING edge lasts at most five
seconds. The extension accepts at most one new edge every 15 seconds.

The `vendor.sagit-game` service reads `/vendor/etc/powerhint.json` once at
startup. Only the following bounded controls can be configured.

| Profile | Top-app boost | Background boost | Background CPUs | Loading boost | Duration | UFS read-ahead |
| --- | ---: | ---: | --- | ---: | ---: | ---: |
| 1 balanced | 12 | -35 | 0–1 | 30 | 2500 ms | 256 KiB |
| 2 performance | 22 | -55 | 0 | 45 | 4000 ms | 512 KiB |
| 3 battery | 6 | -40 | 0–1 | 15 | 1000 ms | 256 KiB |

Boost values are schedtune percentages. Top-app keeps access to CPUs 0–7.
The service intersects the existing background, system-background and
restricted masks with the selected little-core masks. Negative schedtune
reduces background utilization requests. The cluster shares a clock and
uses the highest active group's boost, so this cannot enforce a separate
low frequency for each background task. The service never relocates PIDs.

Balanced and performance modes disable Adreno Idler and forward the
framework deadline to the game thermal profile. Battery mode retains
the original Idler setting and the daily thermal profile. Loading also
requests idle CPU placement and a bounded kernel floor for both online
clusters. The kernel respects stricter frequency ceilings and expires
the vote independently. It never forces offline CPUs online. The UFS
queue read-ahead returns to the board's 128 KiB setting on completion,
early exit or service restart.

A volatile `vendor.sagit.game.snapshot` records the original settings
and both sides of each transition. The service restores its changes on
lease expiry, explicit exit or invalid configuration, including after
a process restart. It leaves nodes changed by other owners alone.

Run `./test-game.sh` with a C++17 compiler, UBSan, pkg-config and json-c.
On the device, compare `SagitGame` logs with the kernel loading vote,
the two UFS queues, schedtune, cpusets and the Idler before, during and
after each mode. Verify early exit and service restart on a debug build.
