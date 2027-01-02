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
    QVERIFY (output.contains ("--charge"));
    run ({ "--version" }, 0, true);
    QVERIFY (output.startsWith ("openvantage "));
    QCOMPARE (fake.data.reads, 0);
    QVERIFY (fake.data.writes.isEmpty ());
  }

  void disconnected ()
  {
    Report sys;
    read_firmware (sys, "/sys");
    read_keyboard (sys, "/sys");
    run ({ "--status" }, sys.readable ? 0 : 1, true);
    QVERIFY (output.contains ("battery=unavailable"));
    QVERIFY (output.contains ("profile=unavailable"));
    run ({ "--charge=standard" }, 1, true);
    run ({ "--profile=balanced" }, 1, true);
    QVERIFY (fake.data.writes.isEmpty ());
  }

  void invalidArguments ()
  {
    for (const QStringList &args : QList<QStringList> {
           { "--unknown" }, { "--status", "extra" }, { "--battery=BAT1" },
           { "--charge" }, { "--charge=custom" }, { "--profile=" },
           { "--", "--status" }, { "--charge=standard", "--profile=balanced" },
           { "--battery=../BAT1", "--charge=fast" }, { "--charge=fast", "--charge=fast" },
           { "--charge=fast", "--battery=BAT1", "--battery=BAT1" },
           { "--battery=BAT1", "--profile=balanced" } })
      run (args, 2);
    QCOMPARE (fake.data.reads, 0);
    QVERIFY (fake.data.writes.isEmpty ());
  }

  void status ()
  {
    fake.data.charge = 16;
    run ({ "--status", "--" }, 0);
    const QStringList lines = output.split ('\n').filter (
      QRegularExpression ("^(battery|profile)"));
    QCOMPARE (lines, QStringList ({
      "battery.BAT1.charge=standard",
      "battery.BAT1.choices=fast,standard,long-life",
      "profile.active=balanced",
      "profile.choices=power-saver,balanced" }));
    QVERIFY (fake.data.writes.isEmpty ());
  }

  void batteryHealth ()
  {
    fake.data.old = true;
    fake.data.health = { { "Capacity", 86.2 }, { "Percentage", 81.0 },
                         { "EnergyFull", 51.72 }, { "EnergyFullDesign", 60.0 },
                         { "ChargeCycles", 0 } };
    run ({ "--status" }, 0);
    QVERIFY (output.contains ("battery.BAT1.charge=unsupported"));
    QVERIFY (output.contains ("battery.BAT1.health-percent=86.2"));
    QVERIFY (output.contains ("battery.BAT1.cycles=0"));
    QVERIFY (output.contains ("battery.BAT1.full-wh=51.72"));
    QVERIFY (output.contains ("battery.BAT1.design-wh=60"));
    fake.data.health = { { "Capacity", 101.0 }, { "EnergyFull", "51" },
                         { "EnergyFullDesign", qQNaN () }, { "ChargeCycles", -1 } };
    run ({ "--status" }, 0);
    for (const auto *key : { "health-percent=", "cycles=", "full-wh=", "design-wh=" })
      QVERIFY (!output.contains (key));
    QVERIFY (fake.data.writes.isEmpty ());
  }

  void unavailable ()
  {
    fake.data.unreadable = true;
    run ({ "--status" }, 0);
    QVERIFY (output.contains ("battery=unavailable"));
    run ({ "--charge=fast" }, 1);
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
    run ({ "--charge=fast" }, 1);
    fake.data.old = false;
    fake.data.charge = 64;
    fake.data.setter = false;
    run ({ "--status" }, 0);
    QVERIFY (output.contains ("battery.BAT1.charge=unknown"));
    run ({ "--charge=fast" }, 1);
    fake.data.setter = true;
    fake.data.mask = 144;
    run ({ "--charge=fast" }, 1);
    QVERIFY (fake.data.writes.isEmpty ());
  }

  void selectBattery ()
  {
    fake.data.two = true;
    run ({ "--charge=fast" }, 1);
    QVERIFY (error.contains ("--battery"));
    run ({ "--battery=BAT0", "--charge=fast" }, 1);
    fake.data.duplicate = true;
    run ({ "--battery=BAT1", "--charge=fast" }, 1);
    fake.data.duplicate = false;
    fake.data.unreadable = true;
    run ({ "--battery=BAT2", "--charge=fast" }, 1);
    fake.data.unreadable = false;
    QVERIFY (fake.data.writes.isEmpty ());
    run ({ "--battery", "BAT2", "--charge", "fast" }, 0);
    QCOMPARE (output, "battery.BAT2.charge=fast");
    QCOMPARE (fake.data.writes, QStringList { "/dev/second=Fast" });
  }

  void charging ()
  {
    run ({ "--charge=long-life" }, 0);
    QVERIFY (fake.data.writes.isEmpty ());
    run ({ "--charge=standard" }, 0);
    QCOMPARE (output, "battery.BAT1.charge=standard");
    run ({ "--charge=long-life" }, 0);
    QCOMPARE (output, "battery.BAT1.charge=long-life");
    QCOMPARE (fake.data.writes, QStringList ({ "/dev/bat=Standard", "/dev/bat=Long Life" }));
  }

  void profileProviders ()
  {
    fake.data.degraded = "high-operating-temperature";
    QVERIFY (fake.bus.registerService (legacy_profiles));
    run ({ "--status" }, 0);
    QVERIFY (output.contains ("profile.degraded=high-operating-temperature"));
    run ({ "--profile=balanced" }, 0);
    run ({ "--profile=performance" }, 1);
    QVERIFY (fake.data.writes.isEmpty ());
    run ({ "--profile=power-saver" }, 0);
    QCOMPARE (output, "profile.active=power-saver");
    QCOMPARE (fake.data.writes, QStringList { QString (profiles) + "=power-saver" });
    QVERIFY (fake.bus.unregisterService (profiles));
    run ({ "--profile=balanced" }, 0);
    QCOMPARE (fake.data.writes.last (), QString (legacy_profiles) + "=balanced");
    QVERIFY (fake.bus.unregisterService (legacy_profiles));
    run ({ "--status" }, 0);
    QVERIFY (output.contains ("profile=unavailable"));
    run ({ "--profile=balanced" }, 1);
    QCOMPARE (fake.data.writes.size (), 2);
  }

  void noHelper ()
  {
    run ({ "--firmware=custom" }, 1);
    QVERIFY (error.contains ("helper"));
    run ({ "--cpu-temperature-limit=90" }, 1);
    run ({ "--charge=standard" }, 0);
    QCOMPARE (fake.data.writes, QStringList { "/dev/bat=Standard" });
  }

  void malformedProfile ()
  {
    fake.data.bad_profile = true;
    run ({ "--status" }, 0);
    QVERIFY (output.contains ("profile=unavailable"));
    run ({ "--profile=power-saver" }, 1);
    QVERIFY (fake.data.writes.isEmpty ());
  }

  void changes_data ()
  {
    QTest::addColumn<bool> ("battery");
    QTest::addColumn<int> ("behavior");
    QTest::addColumn<QString> ("diagnostic");
    for (bool battery : { false, true })
      {
        const QByteArray prefix = battery ? "charge-" : "profile-";
        auto row = [&] (const char *name, Fixture::Behavior mode, const QString &diagnostic) {
          QTest::newRow ((prefix + name).constData ()) << battery << int (mode) << diagnostic;
        };
        row ("delay", Fixture::Delay, {});
        row ("mismatch", Fixture::Ignore, "observed");
        row ("denied", Fixture::Deny, "denied");
        row ("cancel", Fixture::Cancel, "canceled");
        row ("timeout", Fixture::Timeout, "timed out");
        if (battery)
          row ("removal", Fixture::Remove, "device");
        else
          row ("restart", Fixture::Restart, "changed");
      }
  }

  void changes ()
  {
    QFETCH (bool, battery);
    QFETCH (int, behavior);
    QFETCH (QString, diagnostic);
    QVERIFY (fake.bus.registerService (legacy_profiles));
    fake.data.behavior = Fixture::Behavior (behavior);
    run ({ battery ? "--charge=fast" : "--profile=power-saver" },
         diagnostic.isEmpty () ? 0 : 1);
    QVERIFY2 (error.contains (diagnostic), qPrintable (error));
    QCOMPARE (fake.data.writes.size (), 1);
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

    write_file (profile + "profile", "max-power\n");
    write_file (profile + "choices", "balanced custom max-power\n");
    Report max_power;
    read_firmware (max_power, sys.path ());
    QCOMPARE (max_power.lines, QStringList ({
      "firmware.profile=max-power", "firmware.choices=balanced,custom,max-power" }));
  }
};

QTEST_GUILESS_MAIN (StatusTest)
#include "status-test.moc"
