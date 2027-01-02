// SPDX-License-Identifier: GPL-3.0-or-later
#include "power.h"
#include "bus.h"
#include "i18n.h"

#include <QDBusConnection>
#include <QDBusServiceWatcher>
#include <QDBusVariant>
#include <QTimer>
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
                               "ChargeStrategiesSupported", "Capacity", "ChargeCycles",
                               "EnergyFull", "EnergyFullDesign" })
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
PowerSource::change (const QString &choice, const QString &battery)
{
  if (pending () || choice.isEmpty ())
    return;
  requested = choice;
  target = battery;
  // Remember the identity displayed by the window while validating afresh.
  original_owner = observed.owner;
  if (const auto *setting = observed.find (target))
    original_path = setting->path;
  emit updated ();
  if (scanning)
    validate_again = true; // Do not validate against a read started before the click.
  else
    scan ();
}

void
PowerSource::scan ()
{
  scanning = true;
  stale = false;
  validate_again = false;
  queued = false;
  const auto discover = source == Source::Charging ? read_batteries : read_profiles;
  discover (this, [this] (Snapshot result) { accept (std::move (result)); });
}

void
PowerSource::accept (Snapshot result)
{
  if (stale && pending ())
    return complete (false, translate ("The service or device changed. Check the current setting."));
  if (stale || validate_again)
    return scan ();
  observed = std::move (result);
  if (!pending ())
    {
      emit updated ();
      emit refreshed ();
      return idle ();
    }

  const bool charging = source == Source::Charging;
  const Setting *setting = observed.find (target);
  if (!original_owner.isEmpty () && observed.owner != original_owner)
    return complete (false, translate ("The power service changed or stopped. Refresh and try again."));
  if (!observed.readable () || observed.incomplete)
    return complete (false, charging
      ? translate ("Battery information is unavailable. Check UPower and try again.")
      : translate ("Power profiles are unavailable. Check your power profile service."));
  if (charging && target.isEmpty () && observed.settings.size () > 1)
    return complete (false, translate ("Several batteries are present. Select one with --battery=ID."));
  if (!setting || (!original_path.isEmpty () && setting->path != original_path))
    return complete (false, charging
      ? translate ("The selected battery is not present. Refresh the battery list.")
      : translate ("The power profile provider changed. Refresh and try again."));

  if (sent)
    {
      if (!write_error.isEmpty ())
        return complete (false, write_error);
      if (setting->current == requested)
        return complete (true, translate ("Applied and verified."));
      if (!settled)
        {
          // Some providers acknowledge a request before updating their state.
          // Only read again. A write must never be replayed.
          settled = true;
          QTimer::singleShot (300, this, [this] {
            if (stale)
              return complete (false, translate ("The service or device changed. Check the current setting."));
            scan ();
          });
          return;
        }
      return complete (false, translate ("Requested %1 but observed %2. Check for a conflicting change.")
                                .arg (requested, setting->current.isEmpty ()
                                                   ? "unavailable" : setting->current));
    }

  if (setting->availability == Availability::Unavailable)
    return complete (false, translate ("The current setting is unavailable. Refresh and try again."));
  if (!setting->choices.contains (requested))
    return complete (false, translate ("This device does not support %1. Check the available choices.")
                              .arg (requested));
  target = setting->id;
  if (setting->current == requested)
    return complete (true, translate ("Already selected."));
  if (!setting->writable)
    return complete (false, translate ("The service provides read-only access to this setting."));

  original_path = setting->path;
  original_owner = observed.owner;
  apply (*setting);
}

void
PowerSource::apply (const Setting &setting)
{
  // Address the exact owner we read from. A replacement cannot inherit a write.
  QDBusMessage request;
  if (source == Source::Charging)
    {
      request = QDBusMessage::createMethodCall (
        original_owner, setting.path, device_interface, "SetChargeStrategy");
      request << charge_name (requested);
    }
  else
    {
      request = QDBusMessage::createMethodCall (
        original_owner, setting.path, properties_interface, "Set");
      request << observed.service << "ActiveProfile"
              << QVariant::fromValue (QDBusVariant (requested));
    }
  request.setInteractiveAuthorizationAllowed (true);
  sent = true;
  send_call (this, request, [this] (const QDBusMessage &reply) {
    if (stale)
      return complete (false, translate ("The service or device changed. Check the current setting."));
    if (reply.type () != QDBusMessage::ReplyMessage)
      write_error = request_error (reply);
    scan ();
  });
}

void
PowerSource::complete (bool success, QString feedback)
{
  requested.clear ();
  const auto device = std::exchange (target, {});
  original_owner.clear ();
  original_path.clear ();
  write_error.clear ();
  sent = settled = false;
  emit updated ();
  emit finished (success, feedback, device);
  idle ();
}

void
PowerSource::idle ()
{
  scanning = false;
  if (queued)
    scan ();
}
