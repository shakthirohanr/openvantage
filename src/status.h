// SPDX-License-Identifier: GPL-3.0-or-later
// Read-only discovery of charging modes, power profiles and Lenovo limits.
#ifndef OPENVANTAGE_STATUS_H
#define OPENVANTAGE_STATUS_H

#include <QString>
#include <QStringList>

struct Report
{
  QStringList lines;            // One key=value per line.
  bool readable = false;        // At least one source answered.
};

// Battery and power profile state from the system bus.
void read_services (Report &report);

// Lenovo firmware state below SYSFS_ROOT, normally "/sys".
void read_firmware (Report &report, const QString &sysfs_root);

#endif
