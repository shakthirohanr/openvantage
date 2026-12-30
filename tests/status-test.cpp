// SPDX-License-Identifier: GPL-3.0-or-later
// Fake UPower and power profile services on a private bus, plus fake sysfs.
// Run through tests/run.sh, never against the real system bus.
#include "status.h"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusObjectPath>
#include <QDBusVirtualObject>
#include <QDir>
#include <QFile>
#include <QProcess>
#include <QTemporaryDir>
#include <cstdio>

static int writes;              // Requests other than reads.
static int failures;

class Fake : public QDBusVirtualObject
{
public:
  QString introspect (const QString &) const override { return {}; }

  bool handleMessage (const QDBusMessage &m,
                      const QDBusConnection &bus) override
  {
    const bool mouse = m.path ().endsWith ("mouse");
    if (m.member () == "EnumerateDevices")
      {
        const QList<QDBusObjectPath> devices
          = { QDBusObjectPath ("/dev/mouse"), QDBusObjectPath ("/dev/bat") };
        return bus.send (m.createReply (QVariant::fromValue (devices)));
      }
    if (m.member () == "GetSupportedChargeStrategies")
      return bus.send (m.createReply (
        QVariant (QStringList { "Fast", "Standard", "Long Life", "Odd" })));
    if (m.member () == "GetAll")
      {
        QVariantMap p;
        if (m.path ().startsWith ("/dev/"))
          p = { { "Type", mouse ? 5u : 2u }, { "PowerSupply", !mouse },
                { "IsPresent", true }, { "IsRechargeable", true },
                { "NativePath", mouse ? "mouse" : "BAT1" },
                { "ChargeStrategy", 128u } };
        else
          {
            const QList<QVariantMap> list
              = { { { "Profile", "power-saver" } },
                  { { "Profile", "balanced" } } };
            p = { { "ActiveProfile", "balanced" },
                  { "Profiles", QVariant::fromValue (list) } };
          }
        return bus.send (m.createReply (QVariant (p)));
      }
    ++writes;
    return false;
  }
};

static void
check (const char *name, const QStringList &got, const QStringList &want)
{
  if (got == want)
    return;
  ++failures;
  std::fprintf (stderr, "FAIL %s\n  got:  %s\n  want: %s\n", name,
                qPrintable (got.join (' ')), qPrintable (want.join (' ')));
}

static void
write_file (const QString &path, const QByteArray &text)
{
  QDir ().mkpath (QFileInfo (path).path ());
  QFile file (path);
  if (file.open (QIODevice::WriteOnly))
    file.write (text);
}

int
main (int argc, char **argv)
{
  QCoreApplication application (argc, argv);
  if (qEnvironmentVariableIsEmpty ("OPENVANTAGE_PRIVATE_BUS"))
    {
      std::fputs ("refusing to run without a private bus\n", stderr);
      return 99;
    }
  qDBusRegisterMetaType<QList<QVariantMap>> ();

  Fake fake;
  QDBusConnection bus = QDBusConnection::systemBus ();
  if (!bus.registerVirtualObject ("/", &fake, QDBusConnection::SubPath)
      || !bus.registerService ("org.freedesktop.UPower")
      || !bus.registerService ("org.freedesktop.UPower.PowerProfiles"))
    return 99;

  // Run the real program and keep the lines that come from the bus.
  QProcess program;
  QObject::connect (&program, &QProcess::finished, &application,
                    &QCoreApplication::quit);
  program.start ("./openvantage", { "--status" });
  application.exec ();
  QStringList got;
  for (const QByteArray &line : program.readAllStandardOutput ().split ('\n'))
    if (line.startsWith ("battery") || line.startsWith ("profile"))
      got << QString::fromUtf8 (line);
  check ("services", got,
         { "battery.BAT1.charge=long-life",
           "battery.BAT1.choices=fast,standard,long-life",
           "profile.active=balanced",
           "profile.choices=power-saver,balanced" });
  check ("no writes", { QString::number (writes) }, { "0" });

  QTemporaryDir sys;
  Report none;
  read_firmware (none, sys.path ());
  check ("no Lenovo drivers", none.lines,
         { "firmware.profile=unsupported",
           "cpu.temperature-limit=unsupported" });

  const QString profile = sys.path () + "/class/platform-profile/p7/";
  const QString limit = sys.path () + "/class/firmware-attributes/"
    "lenovo-wmi-other-0/attributes/cpu_temp/";
  write_file (profile + "name", "lenovo-wmi-gamezone\n");
  write_file (profile + "profile", "balanced\n");
  write_file (profile + "choices", "balanced custom\n");
  write_file (limit + "current_value", "100\n");
  write_file (limit + "min_value", "85\n");
  write_file (limit + "max_value", "100\n");
  Report lenovo;
  read_firmware (lenovo, sys.path ());
  check ("Lenovo drivers", lenovo.lines,
         { "firmware.profile=balanced", "firmware.choices=balanced,custom",
           "cpu.temperature-limit=100",
           "cpu.temperature-limit.range=85-100" });

  return failures ? 1 : 0;
}
