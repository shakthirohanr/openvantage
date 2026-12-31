// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QObject>
#include <QVariantMap>
#include <QStringList>
#include <functional>

enum class Source { Charging, Profile };
enum class Availability { Available, Unsupported, Unavailable };

struct Setting
{
  QString id;                         // Battery name, empty for profiles.
  QString path;
  QString current;
  QStringList choices;
  Availability availability = Availability::Unavailable;
  bool writable = false;
};

struct Snapshot
{
  QString service;
  QString owner;                      // Unique bus name that supplied the data.
  QList<Setting> settings;
  QString degraded;
  bool incomplete = false;            // At least one device could not be identified.

  bool readable () const;
  const Setting *find (const QString &id) const;
};

using Discovered = std::function<void (Snapshot)>;
void read_batteries (QObject *context, Discovered done);
void read_profiles (QObject *context, Discovered done);
bool valid_battery_id (const QString &id);
bool valid_profile (const QString &name);

inline constexpr auto upower = "org.freedesktop.UPower";
inline constexpr auto device_interface = "org.freedesktop.UPower.Device";
inline constexpr auto profiles = "org.freedesktop.UPower.PowerProfiles";
inline constexpr auto legacy_profiles = "net.hadess.PowerProfiles";

class PowerSource : public QObject
{
  Q_OBJECT

public:
  explicit PowerSource (Source source, QObject *parent = nullptr);
  const Snapshot &state () const { return observed; }

public slots:
  void refresh ();

signals:
  void updated ();
  void refreshed ();

private slots:
  void topology_changed ();
  void properties_changed (const QString &interface, const QVariantMap &values,
                           const QStringList &invalidated);

private:
  void scan ();
  void accept (Snapshot result);
  void idle ();

  const Source source;
  Snapshot observed;
  bool scanning = false;
  bool queued = false;
  bool stale = false;
};
