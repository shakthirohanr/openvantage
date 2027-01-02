// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "power.h"

#include <QDBusConnection>
#include <QDBusVirtualObject>

struct Fixture
{
  enum Behavior { Accept, Deny, Cancel, Ignore, Delay, Timeout, Remove, Restart };
  Behavior behavior = Accept;
  bool two = false;
  bool removed = false;
  bool unreadable = false;
  bool old = false;
  bool setter = true;
  bool duplicate = false;
  bool bad_profile = false;
  bool performance = false;
  uint mask = 152;
  uint charge = 128;
  QVariantMap health;
  QString active = "balanced";
  QString degraded;
  QStringList writes;
  int reads = 0;
};

class Fake : public QDBusVirtualObject
{
public:
  bool start ();
  void reset ();
  QString introspect (const QString &) const override;
  bool handleMessage (const QDBusMessage &, const QDBusConnection &) override;
  void notify (const QString &service, const QString &key, const QVariant &value);
  void device_event (const QString &event);

  QDBusConnection bus = QDBusConnection ("unused");
  Fixture data;

private:
  bool change (const QDBusMessage &, const QDBusConnection &);
};

bool private_bus ();
void write_file (const QString &path, const QByteArray &text);

struct FirmwareFiles
{
  QString profile;
  QString limit;
};

FirmwareFiles write_firmware (const QString &root, const QByteArray &mode, const QByteArray &value);
