// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "keyboard.h"
#include "window.h"

class QCheckBox;
class QComboBox;
class QFile;

class KeyboardPanel : public SettingsPanel
{
public:
  explicit KeyboardPanel (const QString &sysfs_root = "/sys");
  void refresh ();

private:
  void observe ();
  void watch (QFile *&file, const KeyboardLed &led);
  void render ();
  void change (KeyboardControl control, int value);
  void verify (KeyboardControl control, const KeyboardLed &before, int value,
               const QString &error, bool retry);

  const QString root;
  KeyboardLed light;
  KeyboardLed lock;
  QFile *light_event = nullptr;
  QFile *lock_event = nullptr;
  QLabel *label;
  QComboBox *levels;
  QCheckBox *fn_lock;
  bool active = false;
  bool checking = false;
  bool writing = false;
};
