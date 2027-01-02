// SPDX-License-Identifier: GPL-3.0-or-later
#include "fake.h"
#include "keyboard-panel.h"
#include "status.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDBusContext>
#include <QFile>
#include <QLabel>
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

  void supportedControls ()
  {
    KeyboardPanel panel (session.root);
    panel.refresh ();
    auto *levels = panel.findChild<QComboBox *> ("keyboardBacklight");
    auto *fn = panel.findChild<QCheckBox *> ("fnLock");
    QTRY_VERIFY (levels->isEnabled () && fn->isEnabled ());
    QCOMPARE (levels->count (), 3);
    QCOMPARE (levels->currentText (), "Off");
    QVERIFY (fn->isChecked ());
    levels->setCurrentIndex (2);
    QVERIFY (session.writes.isEmpty ());
    emit levels->activated (2);
    QVERIFY (!fn->isEnabled ());
    QTRY_VERIFY (levels->isEnabled ());
    QCOMPARE (levels->currentText (), "High");
    fn->click ();
    QTRY_VERIFY (fn->isEnabled ());
    QVERIFY (!fn->isChecked ());
    QCOMPARE (session.writes, QStringList ({ "leds/platform::kbd_backlight=2", "leds/platform::fnlock=0" }));
    write_file (backlight + "brightness", "1\n");
    panel.refresh ();
    QCOMPARE (levels->currentText (), "Low");
    QCOMPARE (session.writes.size (), 2);
  }

  void unavailableOrUnexpected ()
  {
    KeyboardPanel panel (session.root);
    write_file (lock + "max_brightness", "2\n");
    write_file (backlight + "trigger", "none [ideapad-auto]\n");
    panel.refresh ();
    QVERIFY (panel.isHidden ());
    write_file (backlight + "trigger", "[none]\n");
    write_file (backlight + "max_brightness", "1\n");
    panel.refresh ();
    auto *levels = panel.findChild<QComboBox *> ("keyboardBacklight");
    QTRY_VERIFY (levels->isEnabled ());
    QCOMPARE (levels->count (), 2);
    QCOMPARE (levels->itemText (1), "On");
    QVERIFY (!panel.findChild<QCheckBox *> ("fnLock")->isVisible ());
    emit levels->activated (2);
    emit levels->activated (-1);
    emit levels->activated (0);
    QVERIFY (session.writes.isEmpty ());
    write_file (backlight + "brightness", "2\n");
    panel.refresh ();
    QVERIFY (panel.isHidden ());
    write_file (backlight + "brightness", "x\n");
    QVERIFY (!read_led (session.root, KeyboardControl::Backlight).available ());
    write_file (backlight + "brightness", "0\n");
    QVERIFY (QFile::remove (backlight + "device/driver"));
    QVERIFY (QFile::link (session.root, backlight + "device/driver"));
    QVERIFY (!read_led (session.root, KeyboardControl::Backlight).available ());
    QVERIFY (session.writes.isEmpty ());
  }

  void stale ()
  {
    KeyboardPanel panel (session.root);
    panel.refresh ();
    auto *levels = panel.findChild<QComboBox *> ("keyboardBacklight");
    QTRY_VERIFY (levels->isEnabled ());
    write_file (backlight + "brightness", "1\n");
    emit levels->activated (2);
    QCOMPARE (levels->currentIndex (), 1);
    QVERIFY (panel.findChild<QLabel *> ("keyboardInfo")->text ().contains ("changed"));
    QVERIFY (QFile::remove (backlight + "max_brightness"));
    emit levels->activated (0);
    QVERIFY (!levels->isVisible ());
    QVERIFY (session.writes.isEmpty ());
  }

  void deniedAndIgnored ()
  {
    KeyboardPanel panel (session.root);
    session.deny = true;
    panel.refresh ();
    auto *fn = panel.findChild<QCheckBox *> ("fnLock");
    auto *info = panel.findChild<QLabel *> ("keyboardInfo");
    QTRY_VERIFY (fn->isEnabled ());
    fn->click ();
    QTRY_VERIFY (fn->isEnabled ());
    QVERIFY (info->text ().contains ("denied"));
    QVERIFY (fn->isChecked ());
    session.deny = false;
    session.ignore = true;
    fn->click ();
    QTRY_VERIFY (fn->isEnabled ());
    QVERIFY (info->text ().contains ("did not confirm"));
    QVERIFY (fn->isChecked ());
    QCOMPARE (session.writes.size (), 2);
  }

  void inactive ()
  {
    session.active = false;
    KeyboardPanel panel (session.root);
    panel.refresh ();
    QTRY_VERIFY (panel.findChild<QLabel *> ("keyboardInfo")->isVisible ());
    auto *levels = panel.findChild<QComboBox *> ("keyboardBacklight");
    QVERIFY (!levels->isEnabled ());
    emit levels->activated (2);
    QVERIFY (session.writes.isEmpty ());
  }
};

QTEST_MAIN (KeyboardTest)
#include "keyboard-test.moc"
