// SPDX-License-Identifier: GPL-3.0-or-later
#include "keyboard.h"

#include <QFile>
#include <QFileInfo>

namespace
{
int
read_level (const QString &path)
{
  QFile file (path);
  if (!file.open (QIODevice::ReadOnly))
    return -1;
  const auto value = file.read (16).trimmed ();
  if (value.size () != 1 || value[0] < '0' || value[0] > '2')
    return -1;
  return value[0] - '0';
}
} // namespace

QString
led_name (KeyboardControl control)
{
  return control == KeyboardControl::Backlight ? "platform::kbd_backlight" : "platform::fnlock";
}

KeyboardLed
read_led (const QString &root, KeyboardControl control)
{
  const auto path = root + "/class/leds/" + led_name (control);
  const auto driver = QFileInfo (path + "/device/driver").canonicalFilePath ();
  if (driver.isEmpty () || driver != root + "/bus/platform/drivers/ideapad_acpi")
    return {};

  // Writing zero can detach a kernel LED trigger. Leave automatic lighting alone.
  QFile trigger (path + "/trigger");
  if (trigger.exists () && (!trigger.open (QIODevice::ReadOnly)
                            || !trigger.read (4096).trimmed ().split (' ').contains ("[none]")))
    return {};

  const int maximum = read_level (path + "/max_brightness");
  if (maximum != 1 && !(control == KeyboardControl::Backlight && maximum == 2))
    return {};
  const int level = read_level (path + "/brightness");
  const auto directory = QFileInfo (path).canonicalFilePath ();
  if (level < 0 || level > maximum || directory.isEmpty ())
    return {};
  return { directory, level, maximum };
}
