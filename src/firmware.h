// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QStringList>
#include <QVariantMap>

struct Firmware
{
  // Paths are only used inside the process doing discovery, never sent over D-Bus.
  QString profile_dir;
  QString limit_dir;
  bool profile_present = false;
  bool limit_present = false;
  QString profile;
  QStringList choices;
  int limit = -1;
  int minimum = -1;
  int maximum = -1;
  int step = -1;
  int default_limit = -1;
};

Firmware discover_firmware (const QString &root);
