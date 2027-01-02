// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QObject>
#include <QVariantMap>
#include <QStringList>
#include <functional>

enum class Source { Charging, Profile };
enum class Availability { Available, Unsupported, Unavailable };

struct BatteryHealth
{
  double capacity = 0;                 // Percentage of design capacity, not charge level.
  double full_wh = 0;
  double design_wh = 0;
  int cycles = -1;                     // UPower reports -1 when unknown.
};

struct Setting
{
  QString id;                         // Battery name, empty for profiles.
  QString path;
  QString current;
  QStringList choices;
  Availability availability = Availability::Unavailable;
  bool writable = false;
  BatteryHealth health;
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
QString charge_name (const QString &token);
bool valid_battery_id (const QString &id);
bool valid_profile (const QString &name);

inline constexpr auto upower = "org.freedesktop.UPower";
inline constexpr auto device_interface = "org.freedesktop.UPower.Device";
inline constexpr auto profiles = "org.freedesktop.UPower.PowerProfiles";
inline constexpr auto legacy_profiles = "net.hadess.PowerProfiles";

// Each group runs independently. Only change() may begin a write.
class PowerSource : public QObject
{
  Q_OBJECT

public:
  explicit PowerSource (Source source, QObject *parent = nullptr);
  const Snapshot &state () const { return observed; }
  bool pending () const { return !requested.isEmpty (); }
  void change (const QString &choice, const QString &battery = {});

public slots:
  void refresh ();

signals:
  void updated ();
  void refreshed ();
  void finished (bool success, const QString &message, const QString &device);

private slots:
  void topology_changed ();
  void properties_changed (const QString &interface, const QVariantMap &values,
                           const QStringList &invalidated);

private:
  void scan ();
  void accept (Snapshot result);
  void apply (const Setting &setting);
  void complete (bool success, QString feedback);
  void idle ();

  const Source source;
  Snapshot observed;
  bool scanning = false;
  bool queued = false;
  bool stale = false;
  bool validate_again = false;
  QString requested;
  QString target;
  QString original_owner;
  QString original_path;
  QString write_error;
  bool sent = false;
  bool settled = false;
};
