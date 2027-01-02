// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QString>

enum class KeyboardControl { Backlight, FnLock };

struct KeyboardLed
{
  QString directory;
  int level = -1;
  int maximum = 0;
  bool available () const { return level >= 0; }
};

QString led_name (KeyboardControl control);
KeyboardLed read_led (const QString &sysfs_root, KeyboardControl control);
