# Hardware support

OpenVantage checks what the running drivers and desktop expose. A model name
alone cannot establish which controls work with a particular BIOS or panel.

## Built-in display

The Linux [DRM probe helper](https://github.com/torvalds/linux/blob/master/drivers/gpu/drm/drm_probe_helper.c#L472-L658)
collects and validates display modes. [Legion owners on the Manjaro forum](https://forum.manjaro.org/t/how-to-set-165hz-refresh-rate-in-hybrid-mode-in-lenovo-legion-5i-pro/127946)
reported different refresh rate choices on similar laptops. The app asks
[KScreen](https://github.com/KDE/libkscreen) for the modes in the running
Plasma Wayland session. A read-only check on a LOQ 15AHP9 found 60 Hz and
165 Hz at 2560 × 1440. Other panels can offer different choices.

OpenVantage requires one active built-in panel without mirroring. It skips
modes that KScreen identifies as custom. It never creates a timing. Before
each change it reads the configuration again and checks the panel identity,
resolution and mode IDs. It changes just the mode ID in a fresh copy and
asks KScreen to validate the result.

**Try** starts a 15-second preview. **Keep** accepts it. **Revert**, hiding
the window, closing the app normally or letting the timer expire requests
the previous rate. Recovery checks that the panel is still on the trial
mode and the old mode is still available. Unrelated changes to other
displays are preserved. Recovery needs a running app and a responsive
compositor. After a crash or failed rollback, check **System Settings →
Display Configuration**.

## Keyboard

The Linux [IdeaPad driver](https://github.com/torvalds/linux/blob/master/drivers/platform/x86/lenovo/ideapad-laptop.c#L1915-L2035)
registers keyboard lighting and Fn Lock through the LED subsystem. The app
recognizes only `platform::kbd_backlight` with a maximum of 1 or 2 and
`platform::fnlock` with a maximum of 1, both owned by `ideapad_acpi`.
It skips LEDs with an active trigger because
[turning off an LED can remove its trigger](https://github.com/torvalds/linux/blob/master/drivers/leds/led-class.c).

The app requests a specific level through
[logind's SetBrightness method](https://github.com/systemd/systemd/blob/main/src/login/logind-session-dbus.c#L640-L686).
Logind checks the user, active session and device seat. OpenVantage reads
the level back and listens for [hardware change notifications](https://docs.kernel.org/leds/leds-class.html)
when available. Use **Refresh** if a shortcut changes the setting without
sending a notification.

## Battery

[UPower](https://upower.freedesktop.org/docs/Device.html) provides each
battery's health, cycle count, full capacity and design capacity. Health is
the battery's remaining capacity relative to its original capacity. The
current charge percentage measures how full it is now. Missing readings are
omitted. These readings do not require support for charging strategies.

## Firmware boundaries

A [LOQ 15AHP9 owner](https://github.com/johnfanv2/LenovoLegionLinux/issues/243)
reported three keyboard light levels and difficulty controlling the fans.
The Linux [Gamezone driver](https://github.com/torvalds/linux/blob/master/drivers/platform/x86/lenovo/wmi-gamezone.c)
handles thermal modes. The [Other Mode driver](https://github.com/torvalds/linux/blob/master/drivers/platform/x86/lenovo/wmi-other.c#L1142-L1183)
checks the current mode and firmware limits before accepting tunable values.
Those controls remain separate in the [optional helper](README.md).

The new features require no firmware update, custom kernel module, fan
curve, GPU switch or raw embedded-controller access. Tests simulate
display changes and keyboard writes on a private bus and temporary files.
