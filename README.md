# OpenVantage

OpenVantage lets you change charging modes and power profiles on Linux.
It checks each change and shows the setting your laptop reports.

## Build and run

Install a C++17 compiler, CMake 3.20 or newer, and Make or Ninja.
The app needs the Qt 6 Core, D-Bus and Widgets development packages and
KDE Frameworks 6 KWidgetsAddons. Tests also need Qt Test and `dbus-run-session`.

Run these commands to build the app, run the tests and open the window.

```sh
cmake -S . -B build
cmake --build build
ctest --test-dir build --output-on-failure
./build/openvantage
```

Use `--tray` to start in the system tray. Use `--status` to read the current
settings from a terminal. Run `--help` to see all commands.

Charging requires a version of UPower that supports charging strategies.
The [optional helper](packaging/README.md) enables advanced Lenovo settings.
Run the app as a regular user.

Only read access has been tested on a Lenovo LOQ 15AHP9 running CachyOS.
The automated tests use simulated services and hardware for changes.

## License

OpenVantage is licensed under the [GNU GPL version 3 or later](LICENSE).
