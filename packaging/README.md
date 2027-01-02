# Building packages

The normal build installs the client, launcher, icon, AppStream metadata
and manual page. Pass `-DBUILD_TESTING=OFF` to omit the test dependencies.
Build the source archive with `cmake --build build --target dist`.

The build detects libkscreen 6 (`KF6Screen`) for Plasma Wayland display controls.
This desktop target uses C++20 when libkscreen is present. Pass
`-DCMAKE_DISABLE_FIND_PACKAGE_KF6Screen=ON` to build without it.
The [display, keyboard and battery features](hardware.md) work independently
of the optional firmware helper.

## Optional native helper

The helper requires the PolkitQt6-1 development package. It provides
Custom and Max Power when the driver advertises them. It can change the
CPU temperature limit in Custom mode. A system administrator must authorize
each firmware change.

Use a separate build directory and stage the files for packaging.

```sh
cmake -S . -B build-helper -DBUILD_HELPER=ON -DCMAKE_INSTALL_PREFIX=/usr
cmake --build build-helper
ctest --test-dir build-helper --output-on-failure
DESTDIR="$PWD/build-helper/stage" cmake --install build-helper
```

Staging does not activate the service. The helper belongs in a native system
package. Keep its executable, D-Bus activation and policy files, Polkit actions
and parent directories under root ownership. Configure the final prefix at
build time because the activation file contains an absolute path. Never run
the desktop app as root.

The helper uses the kernel's [Gamezone](https://docs.kernel.org/wmi/devices/lenovo-wmi-gamezone.html)
and [Other Mode](https://docs.kernel.org/wmi/devices/lenovo-wmi-other.html)
interfaces. A missing or ambiguous driver disables the affected operation.
No mode or temperature is applied at startup.

Update the client, helper and Polkit policy together. The `EnterCustomMode`
method takes no arguments. The `io.github.shakthirohanr.openvantage.enter-custom`
action authorizes the switch and one reapplication of the valid non-default
CPU limit that the helper reads in Custom mode. Manual temperature changes
still require the separate `set-temperature` action.
