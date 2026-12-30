# OpenVantage

OpenVantage shows battery charging settings, power profiles and the CPU
temperature limit on Lenovo laptops running Linux. It only reads settings.

It has been tested on a Lenovo LOQ 15AHP9 running CachyOS.
The project is independent of Lenovo.

## Build and run

Install a C++17 compiler, CMake 3.20 or newer, Make or Ninja, and the Qt 6
Core and D-Bus development packages. The default build also requires
`dbus-run-session` for tests.

Run these commands from the project directory to build OpenVantage and
show your current settings.

```sh
cmake -S . -B build
cmake --build build
./build/openvantage --status
```

Run the tests with this command.

```sh
ctest --test-dir build --output-on-failure
```

## License

OpenVantage is licensed under the [GNU GPL version 3 or later](LICENSE).
