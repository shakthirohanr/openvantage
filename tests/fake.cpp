// SPDX-License-Identifier: GPL-3.0-or-later
#include "fake.h"
#include "bus.h"

#include <QDBusMetaType>
#include <QDBusObjectPath>
#include <QDBusVariant>
#include <QDir>
#include <QFile>
#include <QTimer>
#include <QTest>

bool
private_bus ()
{
  const auto address = qgetenv ("DBUS_SESSION_BUS_ADDRESS");
  return qgetenv ("OPENVANTAGE_PRIVATE_BUS") == "1" && !address.isEmpty ()
         && address == qgetenv ("DBUS_SYSTEM_BUS_ADDRESS");
}

bool
Fake::start ()
{
  if (!private_bus ())
    return false;
  qDBusRegisterMetaType<QList<QVariantMap>> ();
  // The window tests use the regular client connection in this same process.
  bus = QDBusConnection::connectToBus (qEnvironmentVariable ("DBUS_SESSION_BUS_ADDRESS"),
                                       "simulated-power");
  return bus.registerVirtualObject ("/", this, QDBusConnection::SubPath);
}

void
Fake::reset ()
{
  for (const auto *service : { upower, profiles, legacy_profiles })
    bus.unregisterService (service);
  data = {};
  QVERIFY (bus.registerService (upower));
  QVERIFY (bus.registerService (profiles));
}

QString
Fake::introspect (const QString &) const
{
  if (!data.setter)
    return {};
  return R"(<interface name="org.freedesktop.UPower.Device">
    <method name="SetChargeStrategy"><arg direction="in" type="s"/></method>
  </interface>)";
}

void
Fake::notify (const QString &service, const QString &key, const QVariant &value)
{
  const bool battery = service == upower;
  auto signal = QDBusMessage::createSignal (
    battery ? "/dev/bat" : "/org/freedesktop/UPower/PowerProfiles",
    properties_interface, "PropertiesChanged");
  signal << (battery ? QString (device_interface) : service)
         << QVariantMap { { key, value } } << QStringList {};
  QVERIFY (bus.send (signal));
}

void
Fake::device_event (const QString &event)
{
  auto signal = QDBusMessage::createSignal ("/org/freedesktop/UPower", upower, event);
  signal << QVariant::fromValue (QDBusObjectPath ("/dev/bat"));
  QVERIFY (bus.send (signal));
}

bool
Fake::handleMessage (const QDBusMessage &m, const QDBusConnection &connection)
{
  ++data.reads;
  if (m.member () == "EnumerateDevices")
    {
      QList<QDBusObjectPath> devices { QDBusObjectPath ("/dev/mouse"),
        QDBusObjectPath ("/dev/ac"),
        QDBusObjectPath ("/org/freedesktop/UPower/devices/DisplayDevice") };
      if (!data.removed)
        devices << QDBusObjectPath ("/dev/bat");
      if (data.two)
        devices << QDBusObjectPath ("/dev/second");
      return connection.send (m.createReply (QVariant::fromValue (devices)));
    }
  if (m.member () == "GetSupportedChargeStrategies")
    return connection.send (m.createReply (
      QVariant (QStringList { "Fast", "Standard", "Long Life", "Odd" })));
  if (m.member () == "GetAll")
    {
      QVariantMap p;
      if (m.arguments ().value (0) == device_interface)
        {
          if (data.unreadable && m.path () == "/dev/bat")
            return connection.send (m.createErrorReply (QDBusError::AccessDenied, "denied"));
          const bool mouse = m.path () == "/dev/mouse";
          const bool ac = m.path () == "/dev/ac";
          const bool second = m.path () == "/dev/second" && !data.duplicate;
          p = { { "Type", ac ? 1u : mouse ? 5u : 2u }, { "PowerSupply", !mouse },
                { "IsPresent", true }, { "IsRechargeable", true },
                { "NativePath", second ? "BAT2" : "BAT1" } };
          if (m.path () == "/dev/bat")
            p.insert (data.health);
          if (!data.old)
            {
              p.insert ("ChargeStrategy", data.charge);
              p.insert ("ChargeStrategiesSupported", data.mask);
            }
        }
      else
        {
          QList<QVariantMap> list = { { { "Profile", "power-saver" } },
                                      { { "Profile", "balanced" } } };
          if (data.performance)
            list.append (QVariantMap { { "Profile", "performance" } });
          p = { { "ActiveProfile", data.active },
                { "PerformanceDegraded", data.degraded },
                { "Profiles", QVariant::fromValue (list) } };
          if (data.bad_profile)
            p["Profiles"] = "bad data";
        }
      return connection.send (m.createReply (QVariant (p)));
    }
  if (m.member () == "Introspect")
    return connection.send (m.createReply (QVariant ("<node>" + introspect (m.path ()) + "</node>")));
  return change (m, connection);
}

bool
Fake::change (const QDBusMessage &m, const QDBusConnection &connection)
{
  const auto args = m.arguments ();
  const bool battery = m.member () == "SetChargeStrategy"
                       && m.interface () == device_interface && m.signature () == "s";
  const QString provider = args.value (0).toString ();
  const bool profile = m.member () == "Set" && m.interface () == properties_interface
                       && m.signature () == "ssv" && args.value (1) == "ActiveProfile"
                       && ((provider == profiles && m.path () == "/org/freedesktop/UPower/PowerProfiles")
                           || (provider == legacy_profiles && m.path () == "/net/hadess/PowerProfiles"));
  const QString value = battery ? provider
    : args.value (2).value<QDBusVariant> ().variant ().toString ();
  data.writes << (battery ? m.path () : profile ? provider : "unexpected") + "=" + value;
  if (!battery && !profile)
    return false;
  const auto update = [this, battery, value] {
    if (battery)
      data.charge = value == "Fast" ? 8 : value == "Standard" ? 16 : 128;
    else
      data.active = value;
  };
  switch (data.behavior)
    {
    case Fixture::Accept: update (); break;
    case Fixture::Ignore: break;
    case Fixture::Timeout:
      m.setDelayedReply (true);
      return true;
    case Fixture::Delay:
      QTimer::singleShot (100, this, update);
      break;
    case Fixture::Remove:
      data.removed = true;
      device_event ("DeviceRemoved");
      break;
    case Fixture::Restart:
      bus.unregisterService (provider);
      bus.registerService (provider);
      break;
    case Fixture::Deny:
      return connection.send (m.createErrorReply (QDBusError::AccessDenied, "denied"));
    case Fixture::Cancel:
      return connection.send (m.createErrorReply ("org.example.Cancelled", "canceled"));
    }
  return connection.send (m.createReply ());
}

void
write_file (const QString &path, const QByteArray &text)
{
  QVERIFY (QDir ().mkpath (QFileInfo (path).path ()));
  QFile file (path);
  QVERIFY (file.open (QIODevice::WriteOnly));
  QCOMPARE (file.write (text), text.size ());
}

FirmwareFiles
write_firmware (const QString &root, const QByteArray &mode, const QByteArray &value)
{
  const QString profile = root + "/class/platform-profile/p7/";
  const QString limit = root + "/class/firmware-attributes/lenovo-wmi-other-0/attributes/cpu_temp/";
  write_file (profile + "name", "lenovo-wmi-gamezone\n");
  write_file (profile + "profile", mode + '\n');
  write_file (profile + "choices", "balanced max-power custom\n");
  write_file (limit + "type", "integer\n");
  write_file (limit + "min_value", "85\n");
  write_file (limit + "max_value", "100\n");
  write_file (limit + "scalar_increment", "1\n");
  write_file (limit + "current_value", value);
  write_file (limit + "default_value", "95\n");
  return { profile, limit };
}
