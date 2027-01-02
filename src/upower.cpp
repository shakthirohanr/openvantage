// SPDX-License-Identifier: GPL-3.0-or-later
#include "power.h"
#include "bus.h"

#include <QDBusObjectPath>
#include <QDBusReply>
#include <algorithm>
#include <QRegularExpression>
#include <QXmlStreamReader>

namespace
{
struct Strategy
{
  uint flag;
  const char *name;
  const char *token;
};

constexpr Strategy strategies[] = {
  { 8, "Fast", "fast" }, { 16, "Standard", "standard" },
  { 128, "Long Life", "long-life" }
};

BatteryHealth
battery_health (const QVariantMap &properties)
{
  const auto measurement = [&properties] (const char *key) {
    const auto value = properties.value (key);
    if (value.typeId () != QMetaType::Double)
      return 0.0;
    const double number = value.toDouble ();
    return qIsFinite (number) && number > 0 ? number : 0.0;
  };
  BatteryHealth health;
  const double capacity = measurement ("Capacity");
  if (capacity <= 100)
    health.capacity = capacity;
  health.full_wh = measurement ("EnergyFull");
  health.design_wh = measurement ("EnergyFullDesign");
  const auto cycles = properties.value ("ChargeCycles");
  if (cycles.typeId () == QMetaType::Int && cycles.toInt () >= 0)
    health.cycles = cycles.toInt ();
  return health;
}

// Some UPower versions expose charge information without a usable setter.
bool
has_setter (const QString &xml)
{
  QXmlStreamReader reader (xml);
  bool device = false;
  bool setter = false;
  QString inputs;
  while (!reader.atEnd ())
    {
      reader.readNext ();
      const auto name = reader.name ();
      if (reader.isStartElement ())
        {
          const auto attributes = reader.attributes ();
          if (name == u"interface")
            device = attributes.value ("name") == QLatin1String (device_interface);
          if (name == u"method")
            {
              setter = device && attributes.value ("name") == u"SetChargeStrategy";
              inputs.clear ();
            }
          if (setter && name == u"arg" && attributes.value ("direction") != u"out")
            inputs += attributes.value ("type");
        }
      else if (reader.isEndElement () && name == u"method" && setter)
        return inputs == "s";
    }
  return false;
}

// Process devices in parallel. The parent owns every unfinished D-Bus call.
class BatteryScan : public QObject
{
public:
  BatteryScan (QObject *parent, Discovered callback)
    : QObject (parent), done (std::move (callback))
  {
    const auto message = QDBusMessage::createMethodCall (
      upower, "/org/freedesktop/UPower", upower, "EnumerateDevices");
    send_call (this, message, [this] (const QDBusMessage &reply) {
      QDBusReply<QList<QDBusObjectPath>> devices = reply;
      if (!devices.isValid ())
        return finish ();
      read_owner (this, upower, [this, paths = devices.value ()] (const QString &owner) {
        result.service = upower;
        result.owner = owner;
        remaining = paths.size ();
        if (!remaining || owner.isEmpty ())
          return finish ();
        for (const auto &path : paths)
          inspect (path.path ());
      });
    });
  }

private:
  void inspect (const QString &path)
  {
    if (path == "/org/freedesktop/UPower/devices/DisplayDevice")
      return next ();
    send_call (this, get_properties (result.owner, path, device_interface),
               [this, path] (const QDBusMessage &reply) {
      const auto p = QDBusReply<QVariantMap> (reply).value ();
      if (p.value ("Type").typeId () != QMetaType::UInt)
        {
          result.incomplete = true;
          return next ();
        }
      if (p.value ("Type").toUInt () != 2)
        return next ();
      for (const auto *key : { "PowerSupply", "IsPresent", "IsRechargeable" })
        {
          if (p.value (key).typeId () != QMetaType::Bool)
            {
              result.incomplete = true;
              return next ();
            }
          if (!p.value (key).toBool ())
            return next ();
        }

      Setting battery;
      battery.path = path;
      battery.id = p.value ("NativePath").toString ();
      if (!valid_battery_id (battery.id))
        {
          result.incomplete = true;
          return next ();
        }
      battery.health = battery_health (p);
      if (!p.contains ("ChargeStrategy"))
        {
          battery.availability = Availability::Unsupported;
          return add (battery);
        }
      if (p.value ("ChargeStrategy").typeId () != QMetaType::UInt)
        return add (battery);
      battery.current = "unknown";
      for (const auto &mode : strategies)
        if (mode.flag == p.value ("ChargeStrategy").toUInt ())
          battery.current = mode.token;
      const QVariant mask = p.value ("ChargeStrategiesSupported");
      choices (battery, mask);
    });
  }

  void choices (Setting battery, const QVariant &mask)
  {
    const auto message = QDBusMessage::createMethodCall (
      result.owner, battery.path, device_interface, "GetSupportedChargeStrategies");
    send_call (this, message, [this, battery, mask] (const QDBusMessage &reply) mutable {
      QDBusReply<QStringList> supported = reply;
      if (!supported.isValid ())
        {
          if (supported.error ().type () == QDBusError::UnknownMethod)
            battery.availability = Availability::Unsupported;
          return add (battery);
        }
      for (const auto &mode : strategies)
        if (supported.value ().contains (mode.name)
            && (!mask.isValid () || (mask.toUInt () & mode.flag)))
          battery.choices << mode.token;

      battery.availability = battery.choices.isEmpty ()
        ? Availability::Unsupported : Availability::Available;
      if (battery.choices.isEmpty () || mask.typeId () != QMetaType::UInt)
        return add (battery);
      const auto introspect = QDBusMessage::createMethodCall (
        result.owner, battery.path, "org.freedesktop.DBus.Introspectable",
        "Introspect");
      send_call (this, introspect, [this, battery] (const QDBusMessage &xml) mutable {
        battery.writable = has_setter (QDBusReply<QString> (xml).value ());
        add (battery);
      });
    });
  }

  void add (const Setting &battery)
  {
    result.settings.append (battery);
    next ();
  }

  void next ()
  {
    if (--remaining == 0)
      finish ();
  }

  void finish ()
  {
    auto &list = result.settings;
    std::sort (list.begin (), list.end (), [] (const Setting &a, const Setting &b) {
      return a.id < b.id;
    });
    for (qsizetype i = 1; i < list.size (); ++i)
      if (list.at (i - 1).id == list.at (i).id)
        result.incomplete = true;
    deleteLater ();
    done (result);
  }

  Snapshot result;
  qsizetype remaining = 0;
  Discovered done;
};
} // namespace

bool
valid_battery_id (const QString &id)
{
  static const QRegularExpression pattern ("\\A[A-Za-z0-9][A-Za-z0-9_-]{0,127}\\z");
  return pattern.match (id).hasMatch ();
}

QString
charge_name (const QString &token)
{
  for (const auto &mode : strategies)
    if (token == mode.token)
      return mode.name;
  return {};
}

void
read_batteries (QObject *context, Discovered done)
{
  new BatteryScan (context, std::move (done));
}
