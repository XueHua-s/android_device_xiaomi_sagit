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
