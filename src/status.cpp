// SPDX-License-Identifier: GPL-3.0-or-later
// Only Get, GetAll, Enumerate and file reads belong here.
#include "status.h"

#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDBusReply>
#include <QDir>
#include <QFile>

namespace
{
const int timeout_ms = 3000;

QDBusMessage
call (const QString &service, const QString &path, const QString &interface,
      const QString &method, const QVariantList &arguments = {})
{
  QDBusMessage message
    = QDBusMessage::createMethodCall (service, path, interface, method);
  message.setArguments (arguments);
  return QDBusConnection::systemBus ().call (message, QDBus::Block,
                                             timeout_ms);
}

// All properties of an object, or an empty map on failure.
QVariantMap
properties (const QString &service, const QString &path,
            const QString &interface)
{
  QDBusReply<QVariantMap> reply
    = call (service, path, "org.freedesktop.DBus.Properties", "GetAll",
            { interface });
  return reply.isValid () ? reply.value () : QVariantMap ();
}

// Map a UPower strategy name to a stable token.  Unknown names are dropped.
QString
charge_token (const QString &name)
{
  if (name == "Fast")
    return "fast";
  if (name == "Standard")
    return "standard";
  if (name == "Long Life")
    return "long-life";
  return {};
}

QString
charge_token (uint flag)
{
  switch (flag)
    {
    case 8: return "fast";
    case 16: return "standard";
    case 128: return "long-life";
    default: return "unknown";
    }
}

void
read_batteries (Report &report)
{
  const QString service = "org.freedesktop.UPower";
  const QString device = "org.freedesktop.UPower.Device";
  QDBusReply<QList<QDBusObjectPath>> devices
    = call (service, "/org/freedesktop/UPower", service, "EnumerateDevices");
  if (!devices.isValid ())
    {
      report.lines << "battery=unavailable";
      return;
    }
  report.readable = true;

  bool found = false;
  for (const QDBusObjectPath &path : devices.value ())
    {
      const QVariantMap p = properties (service, path.path (), device);
      // Type 2 is a battery.  PowerSupply excludes mice and keyboards.
      if (p.value ("Type").toUInt () != 2
          || !p.value ("PowerSupply").toBool ()
          || !p.value ("IsPresent").toBool ()
          || !p.value ("IsRechargeable").toBool ())
        continue;
      found = true;

      const QString key
        = "battery." + p.value ("NativePath").toString () + ".";
      QDBusReply<QStringList> supported
        = call (service, path.path (), device,
                "GetSupportedChargeStrategies");
      QStringList choices;
      if (supported.isValid ())
        for (const QString &name : supported.value ())
          if (!charge_token (name).isEmpty ())
            choices << charge_token (name);

      if (choices.isEmpty ())
        report.lines << key + "charge=unsupported";
      else
        report.lines
          << key + "charge="
               + charge_token (p.value ("ChargeStrategy").toUInt ())
          << key + "choices=" + choices.join (',');
    }
  if (!found)
    report.lines << "battery=unsupported";
}

void
read_profiles (Report &report)
{
  // Both names may be the same daemon; use only the first that answers.
  QVariantMap p
    = properties ("org.freedesktop.UPower.PowerProfiles",
                  "/org/freedesktop/UPower/PowerProfiles",
                  "org.freedesktop.UPower.PowerProfiles");
  if (p.isEmpty ())
    p = properties ("net.hadess.PowerProfiles", "/net/hadess/PowerProfiles",
                    "net.hadess.PowerProfiles");
  if (p.isEmpty ())
    {
      report.lines << "profile=unavailable";
      return;
    }
  report.readable = true;

  QStringList choices;
  const QDBusArgument list = p.value ("Profiles").value<QDBusArgument> ();
  list.beginArray ();
  while (!list.atEnd ())
    {
      QVariantMap entry;
      list >> entry;
      choices << entry.value ("Profile").toString ();
    }
  list.endArray ();
  report.lines << "profile.active=" + p.value ("ActiveProfile").toString ()
               << "profile.choices=" + choices.join (',');
}

// First line of a file, or an empty string if it cannot be read.
QString
read_line (const QString &path)
{
  QFile file (path);
  if (!file.open (QIODevice::ReadOnly))
    return {};
  return QString::fromUtf8 (file.readLine ()).trimmed ();
}
} // namespace

void
read_services (Report &report)
{
  if (!QDBusConnection::systemBus ().isConnected ())
    {
      report.lines << "battery=unavailable" << "profile=unavailable";
      return;
    }
  read_batteries (report);
  read_profiles (report);
}

void
read_firmware (Report &report, const QString &sysfs_root)
{
  // Device numbers can change, so find the profile device by driver name.
  QString profile = "firmware.profile=unsupported";
  const QDir profiles (sysfs_root + "/class/platform-profile");
  for (const QString &entry :
       profiles.entryList (QDir::Dirs | QDir::NoDotAndDotDot))
    {
      const QString dir = profiles.filePath (entry) + "/";
      if (read_line (dir + "name") != "lenovo-wmi-gamezone")
        continue;
      const QString active = read_line (dir + "profile");
      if (active.isEmpty ())
        profile = "firmware.profile=unavailable";
      else
        {
          report.readable = true;
          profile = "firmware.profile=" + active + "\nfirmware.choices="
            + read_line (dir + "choices").split (' ').join (',');
        }
      break;
    }
  report.lines << profile.split ('\n');

  QString limit = "cpu.temperature-limit=unsupported";
  const QDir drivers (sysfs_root + "/class/firmware-attributes");
  for (const QString &entry : drivers.entryList (
         { "lenovo-wmi-other-*" }, QDir::Dirs | QDir::NoDotAndDotDot))
    {
      const QString dir = drivers.filePath (entry) + "/attributes/cpu_temp/";
      if (!QFile::exists (dir + "current_value"))
        continue;
      const QString value = read_line (dir + "current_value");
      if (value.isEmpty ())
        limit = "cpu.temperature-limit=unavailable";
      else
        {
          report.readable = true;
          limit = "cpu.temperature-limit=" + value
            + "\ncpu.temperature-limit.range=" + read_line (dir + "min_value")
            + "-" + read_line (dir + "max_value");
        }
      break;
    }
  report.lines << limit.split ('\n');
}
