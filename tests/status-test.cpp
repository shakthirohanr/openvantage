// SPDX-License-Identifier: GPL-3.0-or-later
#include "fake.h"
#include "status.h"

#include <QProcess>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <QTest>

class StatusTest : public QObject
{
  Q_OBJECT

  Fake fake;
  QString output;
  QString error;

  // Keep processing events while the child contacts our simulated services.
  void run (const QStringList &arguments, int expected, bool disconnected = false)
  {
    QProcess program;
    auto env = QProcessEnvironment::systemEnvironment ();
    env.remove ("DISPLAY");
    env.remove ("WAYLAND_DISPLAY");
    env.insert ("QT_QPA_PLATFORM", "invalid");
    if (disconnected)
      env.insert ("DBUS_SYSTEM_BUS_ADDRESS", "unix:path=/nonexistent/openvantage");
    program.setProcessEnvironment (env);
    program.start ("./openvantage", arguments);
    QVERIFY (program.waitForStarted ());
    QTRY_COMPARE_WITH_TIMEOUT (program.state (), QProcess::NotRunning, 8000);
    output = QString::fromUtf8 (program.readAllStandardOutput ()).trimmed ();
    error = QString::fromUtf8 (program.readAllStandardError ()).trimmed ();
    QCOMPARE (program.exitStatus (), QProcess::NormalExit);
    if (program.exitCode () != expected)
      qDebug () << arguments << output << error;
    QCOMPARE (program.exitCode (), expected);
    if (expected)
      QVERIFY (error.startsWith ("openvantage:"));
  }

private slots:
  void initTestCase () { QVERIFY (fake.start ()); }
  void init () { fake.reset (); }

  void headless ()
  {
    run ({ "--help" }, 0, true);
    QVERIFY (output.contains ("--status"));
    run ({ "--version" }, 0, true);
    QVERIFY (output.startsWith ("openvantage "));
    QCOMPARE (fake.data.reads, 0);
    QVERIFY (fake.data.writes.isEmpty ());
  }

  void disconnected ()
  {
    Report sys;
    read_firmware (sys, "/sys");
    run ({ "--status" }, sys.readable ? 0 : 1, true);
    QVERIFY (output.contains ("battery=unavailable"));
    QVERIFY (output.contains ("profile=unavailable"));
    QVERIFY (fake.data.writes.isEmpty ());
  }

  void status ()
  {
    fake.data.charge = 16;
    run ({ "--status" }, 0);
    const QStringList lines = output.split ('\n').filter (
      QRegularExpression ("^(battery|profile)"));
    QCOMPARE (lines, QStringList ({
      "battery.BAT1.charge=standard",
      "battery.BAT1.choices=fast,standard,long-life",
      "profile.active=balanced",
      "profile.choices=power-saver,balanced" }));
    QVERIFY (fake.data.writes.isEmpty ());
  }

  void unavailable ()
  {
    fake.data.unreadable = true;
    run ({ "--status" }, 0);
    QVERIFY (output.contains ("battery=unavailable"));
    QVERIFY (fake.bus.unregisterService (upower));
    run ({ "--status" }, 0);
    QVERIFY (output.contains ("battery=unavailable"));
    QVERIFY (output.contains ("profile.active=balanced"));
    QVERIFY (fake.data.writes.isEmpty ());
  }

  void incompleteInterface ()
  {
    fake.data.old = true;
    run ({ "--status" }, 0);
    QVERIFY (output.contains ("battery.BAT1.charge=unsupported"));
    fake.data.old = false;
    fake.data.charge = 64;
    fake.data.setter = false;
    run ({ "--status" }, 0);
    QVERIFY (output.contains ("battery.BAT1.charge=unknown"));
    QVERIFY (fake.data.writes.isEmpty ());
  }

  void malformedProfile ()
  {
    fake.data.bad_profile = true;
    run ({ "--status" }, 0);
    QVERIFY (output.contains ("profile=unavailable"));
    QVERIFY (fake.data.writes.isEmpty ());
  }

  void firmware ()
  {
    QTemporaryDir sys;
    QVERIFY (sys.isValid ());
    Report none;
    read_firmware (none, sys.path ());
    QCOMPARE (none.lines, QStringList ({ "firmware.profile=unsupported",
                                        "cpu.temperature-limit=unsupported" }));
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
    QCOMPARE (lenovo.lines, QStringList ({
      "firmware.profile=balanced", "firmware.choices=balanced,custom",
      "cpu.temperature-limit=100", "cpu.temperature-limit.range=85-100" }));
  }
};

QTEST_GUILESS_MAIN (StatusTest)
#include "status-test.moc"
