// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "firmware.h"
#include <QObject>
#include <functional>

struct FirmwareResult
{
  Firmware state;
  QString error;
  bool connected = false;
  bool reapplied = false;
};

using FirmwareReply = std::function<void (FirmwareResult)>;
void read_advanced (QObject *context, FirmwareReply done);
void change_firmware (QObject *context, const QString &mode, int degrees,
                      FirmwareReply done, const QVariantMap &reviewed = {});
