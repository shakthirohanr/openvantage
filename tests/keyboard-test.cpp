// SPDX-License-Identifier: GPL-3.0-or-later
#include "fake.h"
#include "keyboard.h"
#include "status.h"

#include <QDBusContext>
#include <QFile>
#include <QTemporaryDir>
#include <QTest>

namespace
{
QString
directory (const QString &root, const QString &name)
{
  return root + "/class/leds/" + name + "/";
}

void
add_led (const QString &root, const QString &name, int level, int maximum)
{
  const auto path = directory (root, name);
  const auto driver = root + "/bus/platform/drivers/ideapad_acpi";
  QVERIFY (QDir ().mkpath (driver));
  QVERIFY (QDir ().mkpath (path + "device"));
  QVERIFY (QFile::link (driver, path + "device/driver"));
  write_file (path + "max_brightness", QByteArray::number (maximum) + '\n');
  write_file (path + "brightness", QByteArray::number (level) + '\n');
  write_file (path + "trigger", "[none] timer\n");
}
} // namespace

class SessionDouble : public QObject, protected QDBusContext
{
  Q_OBJECT
  Q_CLASSINFO ("D-Bus Interface", "org.freedesktop.login1.Session")
  Q_PROPERTY (bool Active MEMBER active)

public:
  QString root;
  bool active = true;
  bool ignore = false;
  bool deny = false;
  QStringList writes;

public slots:
  void SetBrightness (const QString &subsystem, const QString &name, uint value)
  {
    writes << QString ("%1/%2=%3").arg (subsystem, name).arg (value);
    QVERIFY (subsystem == "leds");
    QVERIFY ((name == "platform::kbd_backlight" && value <= 2)
             || (name == "platform::fnlock" && value <= 1));
    if (deny)
      return sendErrorReply (QDBusError::AccessDenied, "Denied");
    if (!ignore)
      write_file (directory (root, name) + "brightness", QByteArray::number (value) + '\n');
  }
};

class KeyboardTest : public QObject
{
  Q_OBJECT
  QDBusConnection bus { "unused" };
  SessionDouble session;
  QTemporaryDir files;
  QString backlight;
  QString lock;

private slots:
  void initTestCase ()
  {
    QVERIFY (private_bus ());
    QVERIFY (files.isValid ());
    bus = QDBusConnection::connectToBus (qEnvironmentVariable ("DBUS_SESSION_BUS_ADDRESS"),
                                        "test-login1");
    QVERIFY (bus.registerObject ("/org/freedesktop/login1/session/auto", &session,
                                 QDBusConnection::ExportAllSlots | QDBusConnection::ExportAllProperties));
    QVERIFY (bus.registerService ("org.freedesktop.login1"));
  }

  void init ()
  {
    session.root = files.filePath (QTest::currentTestFunction ());
    session.writes.clear ();
    session.active = true;
    session.ignore = session.deny = false;
    backlight = directory (session.root, "platform::kbd_backlight");
    lock = directory (session.root, "platform::fnlock");
    add_led (session.root, "platform::kbd_backlight", 0, 2);
    add_led (session.root, "platform::fnlock", 1, 1);
  }

  void status ()
  {
    Report report;
    read_keyboard (report, session.root);
    QCOMPARE (report.lines, QStringList ({ "keyboard.backlight=0", "keyboard.backlight.max=2",
                                           "keyboard.fn-lock=on" }));
    QVERIFY (session.writes.isEmpty ());
  }
};

QTEST_MAIN (KeyboardTest)
#include "keyboard-test.moc"
