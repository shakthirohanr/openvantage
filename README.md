# OpenVantage

OpenVantage lets you change charging modes and power profiles on Linux.
It checks each change and shows the setting your laptop reports.

## Build and run

Install a C++17 compiler, CMake 3.20 or newer, Make or Ninja, and the Qt 6
Core and D-Bus development packages. Tests also need Qt Test and
`dbus-run-session`.

Run these commands to build the app, run the tests and show the current settings.

```sh
cmake -S . -B build
cmake --build build
ctest --test-dir build --output-on-failure
./build/openvantage --status
```

Run `--help` to see all commands.

Charging requires a version of UPower that supports charging strategies.
Run the app as a regular user.

Only read access has been tested on a Lenovo LOQ 15AHP9 running CachyOS.
The automated tests use simulated services and hardware for changes.

## License

OpenVantage is licensed under the [GNU GPL version 3 or later](LICENSE).
