// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "power.h"

#include <QDBusConnection>
#include <QDBusVirtualObject>

struct Fixture
{
  bool two = false;
  bool removed = false;
  bool unreadable = false;
  bool old = false;
  bool setter = true;
  bool duplicate = false;
  bool bad_profile = false;
  uint mask = 152;
  uint charge = 128;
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

  QDBusConnection bus = QDBusConnection ("unused");
  Fixture data;
};

bool private_bus ();
void write_file (const QString &path, const QByteArray &text);
