// SPDX-License-Identifier: GPL-3.0-or-later
#include "fake.h"
#include "bus.h"

#include <QDBusMetaType>
#include <QDBusObjectPath>
#include <QDir>
#include <QFile>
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
          if (!data.old)
            {
              p.insert ("ChargeStrategy", data.charge);
              p.insert ("ChargeStrategiesSupported", data.mask);
            }
        }
      else
        {
          const QList<QVariantMap> list = { { { "Profile", "power-saver" } },
                                            { { "Profile", "balanced" } } };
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
  data.writes << m.member ();
  return false;
}

void
write_file (const QString &path, const QByteArray &text)
{
  QVERIFY (QDir ().mkpath (QFileInfo (path).path ()));
  QFile file (path);
  QVERIFY (file.open (QIODevice::WriteOnly));
  QCOMPARE (file.write (text), text.size ());
}
