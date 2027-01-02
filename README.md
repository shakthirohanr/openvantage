# OpenVantage

OpenVantage manages settings on Lenovo laptops running Linux.
You can check battery health, choose a charging mode and switch power profiles.
On supported keyboards you can change the backlight and toggle Fn Lock.

## Build and run

Install a C++17 compiler, CMake 3.20 or newer, and Make or Ninja.
The app needs the Qt 6 Core, D-Bus and Widgets development packages and
KDE Frameworks 6 KWidgetsAddons. Tests also need Qt Test and `dbus-run-session`.
For refresh rate controls on KDE Plasma Wayland, install the libkscreen 6
development package and use a compiler that supports C++20.

Run these commands to build the app, run the tests and open the window.

```sh
cmake -S . -B build
cmake --build build
ctest --test-dir build --output-on-failure
./build/openvantage
```

Use `--tray` to start in the system tray. Use `--status` to read the current
settings from a terminal. Run `--help` to see all commands.

## Laptop settings

Under **Built-in display**, choose a refresh rate and click **Try**.
Click **Keep** within 15 seconds or the app will try to restore the previous rate.
The list only includes modes at the current resolution.

Keyboard changes require an active local session with systemd-logind.
Charging requires a version of UPower that supports charging strategies.
The [hardware notes](packaging/hardware.md) explain which controls are available.

Select **Show controls** under **Lenovo firmware** to see the firmware
settings in the same window. Changes require the [optional helper](packaging/README.md).
Switching to Custom in OpenVantage reapplies the saved CPU limit if it
differs from the firmware default. One authorization covers both steps.
In Custom mode, click **Apply limit** to set a new value or **Reapply limit**
to send the displayed value again. Each manual change needs its own approval.
Run the app as a regular user.

On a Lenovo LOQ 15AHP9 running CachyOS, the CPU held near 86 °C under load
after OpenVantage switched from Max Power to Custom and reapplied the
saved 86 °C limit. The automated tests use simulated services and hardware.

## License

OpenVantage is licensed under the [GNU GPL version 3 or later](LICENSE).
