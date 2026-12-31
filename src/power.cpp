// SPDX-License-Identifier: GPL-3.0-or-later
#include "power.h"
#include "bus.h"

#include <QDBusConnection>
#include <QDBusServiceWatcher>
#include <utility>

bool
Snapshot::readable () const
{
  return !owner.isEmpty () && (!incomplete || !settings.isEmpty ());
}

const Setting *
Snapshot::find (const QString &id) const
{
  if (id.isEmpty ())
    return settings.size () == 1 ? &settings.first () : nullptr;
  for (const auto &item : settings)
    if (item.id == id)
      return &item;
  return nullptr;
}

PowerSource::PowerSource (Source source, QObject *parent)
  : QObject (parent), source (source)
{
  auto bus = QDBusConnection::systemBus ();
  const QStringList names = source == Source::Charging
    ? QStringList { upower } : QStringList { profiles, legacy_profiles };
  auto *watcher = new QDBusServiceWatcher (this);
  watcher->setConnection (bus);
  watcher->setWatchedServices (names);
  connect (watcher, &QDBusServiceWatcher::serviceOwnerChanged, this,
           [this] (const QString &, const QString &before, const QString &) {
             // An initial call may itself have activated the provider.
             if (!before.isEmpty ())
               topology_changed ();
             else
               refresh ();
           });
  for (const auto &name : names)
    bus.connect (name, {}, properties_interface, "PropertiesChanged", this,
                 SLOT (properties_changed (QString, QVariantMap, QStringList)));
  if (source == Source::Charging)
    for (const auto *signal : { "DeviceAdded", "DeviceRemoved" })
      bus.connect (upower, "/org/freedesktop/UPower", upower, signal, this,
                   SLOT (topology_changed ()));
}

void
PowerSource::properties_changed (const QString &interface,
                                 const QVariantMap &values,
                                 const QStringList &invalidated)
{
  // Percentage and discharge time change frequently but do not affect controls.
  if (source == Source::Charging && interface == device_interface)
    {
      for (const auto *key : { "Type", "IsPresent", "PowerSupply", "IsRechargeable",
                               "NativePath", "ChargeStrategy",
                               "ChargeStrategiesSupported" })
        if (values.contains (key) || invalidated.contains (key))
          return refresh ();
    }
  else if (source == Source::Profile
           && (interface == profiles || interface == legacy_profiles))
    refresh ();
}

void
PowerSource::topology_changed ()
{
  if (scanning)
    stale = true;
  refresh ();
}

void
PowerSource::refresh ()
{
  if (scanning)
    queued = true;
  else
    scan ();
}

void
PowerSource::scan ()
{
  scanning = true;
  stale = false;
  queued = false;
  const auto discover = source == Source::Charging ? read_batteries : read_profiles;
  discover (this, [this] (Snapshot result) { accept (std::move (result)); });
}

void
PowerSource::accept (Snapshot result)
{
  if (stale)
    return scan ();
  observed = std::move (result);
  emit updated ();
  emit refreshed ();
  idle ();
}

void
PowerSource::idle ()
{
  scanning = false;
  if (queued)
    scan ();
}
