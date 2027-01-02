// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "power.h"

struct Report
{
  QStringList lines;
  bool readable = false;
};

void append_status (Report &report, Source source, const Snapshot &state);
void read_firmware (Report &report, const QString &sysfs_root);
void read_keyboard (Report &report, const QString &sysfs_root);
