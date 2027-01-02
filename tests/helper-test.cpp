// SPDX-License-Identifier: GPL-3.0-or-later
// The production service implementation runs here as an ordinary user, with
// a temporary hardware tree and a controllable stand-in for Polkit.
#include "advanced.h"
#include "fake.h"
#include "service.h"

#include <QDBusConnectionInterface>
#include <QDBusPendingCallWatcher>
#include <QFile>
#include <QProcess>
#include <QTemporaryDir>
#include <QTest>

class OtherHelper : public QObject
{
  Q_OBJECT
  Q_CLASSINFO ("D-Bus Interface", "io.github.shakthirohanr.openvantage.Firmware1")
public:
  int version = 2;
  int writes = 0;
public slots:
  QVariantMap GetCapabilities ()
  {
    return { { "Version", version }, { "Profile", "balanced" },
             { "Choices", QStringList { "balanced", "custom" } } };
  }
  QVariantMap SetFirmwareProfile (const QString &)
  {
    ++writes;
    auto reply = GetCapabilities ();
    reply["Profile"] = "custom";
    return reply; // Claims success, but GetCapabilities will still say balanced.
  }
};

class HelperTest : public QObject
{
  Q_OBJECT
  std::unique_ptr<QTemporaryDir> sys;
  std::unique_ptr<FirmwareService> service;
  QDBusConnection server { "unused" };
  QString profile;
  QString limit;
  QString sender;
  QString action;
  int prompts;
  bool allow;
  bool hold;
  AuthorizationReply decide;
  FirmwareResult result;
  bool finished;

  void request (const QString &mode, int degrees = -1)
  {
    finished = false;
    change_firmware (this, mode, degrees, [this] (FirmwareResult response) {
      result = response;
      finished = true;
    });
  }

  void cli (const QString &argument, int expected, const QByteArray &output)
  {
    QProcess process;
    process.start ("./openvantage", { argument });
    QVERIFY (process.waitForStarted ());
    QTRY_COMPARE (process.state (), QProcess::NotRunning);
    const auto diagnostic = process.readAllStandardError ();
    QVERIFY2 (process.exitCode () == expected, diagnostic.constData ());
    QCOMPARE (process.readAllStandardOutput ().trimmed (), output);
  }

  QDBusMessage call (int value, const QString &method = "SetCpuTemperatureLimit")
  {
    auto message = QDBusMessage::createMethodCall (
      helper_service, helper_path, helper_service, method);
    message << value;
    message.setInteractiveAuthorizationAllowed (true);
    return message;
  }

private slots:
  void initTestCase ()
  {
    QVERIFY (private_bus ());
    server = QDBusConnection::connectToBus (
      qEnvironmentVariable ("DBUS_SESSION_BUS_ADDRESS"), "firmware-test");
    QVERIFY (server.registerService (helper_service));
  }

  void init ()
  {
    sys = std::make_unique<QTemporaryDir> ();
    QVERIFY (sys->isValid ());
    profile = sys->path () + "/class/platform-profile/p7/";
    limit = sys->path () + "/class/firmware-attributes/lenovo-wmi-other-0/attributes/cpu_temp/";
    write_file (profile + "name", "lenovo-wmi-gamezone\n");
    write_file (profile + "profile", "custom\n");
    write_file (profile + "choices", "balanced max-power custom\n");
    write_file (limit + "type", "integer\n");
    write_file (limit + "min_value", "85\n");
    write_file (limit + "max_value", "100\n");
    write_file (limit + "scalar_increment", "1\n");
    write_file (limit + "current_value", "100\n");
    write_file (limit + "default_value", "95\n");

    prompts = 0;
    allow = true;
    hold = false;
    decide = {};
    service = std::make_unique<FirmwareService> (
      sys->path (), [this] (const QString &who, const QString &id, AuthorizationReply done) {
        ++prompts;
        sender = who;
        action = id;
        if (hold)
          decide = std::move (done);
        else
          done (allow);
      });
    QVERIFY (server.registerObject (helper_path, service.get (), QDBusConnection::ExportScriptableSlots));
  }

  void cleanup ()
  {
    server.unregisterObject (helper_path);
    service.reset ();
  }

  void commandLine ()
  {
    cli ("--cpu-temperature-limit=90", 0, "cpu.temperature-limit=90");
    QCOMPARE (discover_firmware (sys->path ()).limit, 90);
    QCOMPARE (action, "io.github.shakthirohanr.openvantage.set-temperature");
    cli ("--cpu-temperature-limit=90", 0, "cpu.temperature-limit=90");
    QCOMPARE (prompts, 1);
    cli ("--firmware=max-power", 0, "firmware.profile=max-power");
    QCOMPARE (action, "io.github.shakthirohanr.openvantage.set-firmware");
    cli ("--cpu-temperature-limit=92", 1, {});
    cli ("--firmware=balanced", 2, {});
    cli ("--cpu-temperature-limit=88.5", 2, {});
    cli ("--firmware=custom", 0, "firmware.profile=custom");
    QCOMPARE (prompts, 3);
    QCOMPARE (discover_firmware (sys->path ()).limit, 90);
  }

  void staleReapply ()
  {
    QDBusPendingCallWatcher watcher (QDBusConnection::systemBus ().asyncCall (
      call (86, "ReapplyCpuTemperatureLimit")));
    QTRY_VERIFY (watcher.isFinished ());
    QVERIFY (watcher.error ().name ().endsWith (".Changed"));
    QCOMPARE (prompts, 0);
    QCOMPARE (discover_firmware (sys->path ()).limit, 100);
  }

  void denied ()
  {
    allow = false;
    request ({}, 90);
    QTRY_VERIFY (finished);
    QCOMPARE (sender, QDBusConnection::systemBus ().baseService ());
    QVERIFY (result.error.contains ("denied"));
    QCOMPARE (discover_firmware (sys->path ()).limit, 100);
    QCOMPARE (prompts, 1);
  }

  void delayedLimit ()
  {
    hold = true;
    request ({}, 85);
    QTRY_VERIFY (decide);
    decide (true);
    QCOMPARE (discover_firmware (sys->path ()).limit, 85);
    // Simulate a driver which exposes its previous value until the update settles.
    write_file (limit + "current_value", "100\n");
    QTimer::singleShot (60, this, [this] { write_file (limit + "current_value", "85\n"); });
    QDBusPendingCallWatcher second (QDBusConnection::systemBus ().asyncCall (call (90)));
    QTRY_VERIFY (second.isFinished ());
    QVERIFY (second.error ().name ().endsWith (".Busy"));
    QTRY_VERIFY (finished);
    QVERIFY2 (result.error.isEmpty (), qPrintable (result.error));
    QCOMPARE (result.state.limit, 85);
    QCOMPARE (prompts, 1);
  }

  void validateDirectCalls ()
  {
    const auto bus = QDBusConnection::systemBus ();
    auto reject = [&] (int value) {
      QDBusPendingCallWatcher watcher (bus.asyncCall (call (value)));
      QTRY_VERIFY (watcher.isFinished ());
      QVERIFY (watcher.error ().name ().endsWith (".Unsupported"));
    };
    reject (84);
    reject (101);
    write_file (limit + "scalar_increment", "3\n");
    reject (90);
    write_file (limit + "scalar_increment", "0\n");
    reject (90);
    write_file (limit + "scalar_increment", "1\n");
    write_file (profile + "profile", "balanced\n");
    reject (90);
    write_file (profile + "profile", "custom\n");
    write_file (limit + "min_value", "invalid");
    reject (90);
    QCOMPARE (prompts, 0);
    QCOMPARE (discover_firmware (sys->path ()).limit, 100);
  }

  void customAuthorizationScope ()
  {
    write_file (profile + "profile", "max-power\n");
    write_file (limit + "current_value", "86");
    const auto bus = QDBusConnection::systemBus ();
    auto custom = QDBusMessage::createMethodCall (
      helper_service, helper_path, helper_service, "EnterCustomMode");
    QDBusPendingCallWatcher silent (bus.asyncCall (custom));
    QTRY_VERIFY (silent.isFinished ());
    QCOMPARE (silent.error ().type (), QDBusError::AccessDenied);

    // Even an interactive caller cannot supply a temperature to this method.
    custom.setInteractiveAuthorizationAllowed (true);
    custom << 90;
    QDBusPendingCallWatcher arbitrary (bus.asyncCall (custom));
    QTRY_VERIFY (arbitrary.isFinished ());
    QVERIFY (arbitrary.isError ());
    QCOMPARE (prompts, 0);
    QCOMPARE (discover_firmware (sys->path ()).profile, "max-power");

    // Existing permission to switch modes alone must not authorize a limit write.
    auto legacy = QDBusMessage::createMethodCall (
      helper_service, helper_path, helper_service, "SetFirmwareProfile");
    legacy.setInteractiveAuthorizationAllowed (true);
    legacy << QString ("custom");
    QDBusPendingCallWatcher switch_only (bus.asyncCall (legacy));
    QTRY_VERIFY (switch_only.isFinished ());
    QVERIFY (!switch_only.isError ());
    QCOMPARE (prompts, 1);
    QCOMPARE (action, "io.github.shakthirohanr.openvantage.set-firmware");
    QCOMPARE (discover_firmware (sys->path ()).profile, "custom");
    QFile value (limit + "current_value");
    QVERIFY (value.open (QIODevice::ReadOnly));
    QCOMPARE (value.readAll (), "86");
  }

  void ambiguousHardware ()
  {
    write_file (sys->path () + "/class/platform-profile/p2/name", "lenovo-wmi-gamezone\n");
    request ("max-power");
    QTRY_VERIFY (finished);
    QVERIFY (!result.error.isEmpty ());
    request ({}, 90);
    QTRY_VERIFY (finished);
    QVERIFY (!result.error.isEmpty ());
    QCOMPARE (prompts, 0);
  }

  void staleOrBusy ()
  {
    hold = true;
    request ({}, 95);
    QTRY_VERIFY (decide);
    QDBusPendingCallWatcher second (QDBusConnection::systemBus ().asyncCall (call (94)));
    QTRY_VERIFY (second.isFinished ());
    QVERIFY (second.error ().name ().endsWith (".Busy"));
    write_file (profile + "profile", "balanced\n");
    decide (true);
    QTRY_VERIFY (finished);
    QVERIFY (result.error.contains ("changed"));
    QCOMPARE (discover_firmware (sys->path ()).limit, 100);
    QCOMPARE (prompts, 1);
  }

  void replacedAttribute ()
  {
    hold = true;
    request ({}, 95);
    QTRY_VERIFY (decide);
    // Preserve the original inode, then replace it with identical content.
    QVERIFY (QFile::rename (limit + "current_value", limit + "saved"));
    write_file (limit + "current_value", "100\n");
    decide (true);
    QTRY_VERIFY (finished);
    QVERIFY (!result.error.isEmpty ());
    QCOMPARE (discover_firmware (sys->path ()).limit, 100);
  }

  void replacedDuringVerification ()
  {
    hold = true;
    request ({}, 85);
    QTRY_VERIFY (decide);
    decide (true);
    // An identical reading on a different attribute cannot verify our write.
    QVERIFY (QFile::rename (limit + "current_value", limit + "saved"));
    write_file (limit + "current_value", "85\n");
    QTRY_VERIFY (finished);
    QVERIFY (result.error.contains ("changed"));
    QCOMPARE (prompts, 1);
  }

  void changedRange ()
  {
    hold = true;
    request ({}, 90);
    QTRY_VERIFY (decide);
    write_file (limit + "min_value", "95\n");
    decide (true);
    QTRY_VERIFY (finished);
    QVERIFY (result.error.contains ("changed"));
    QCOMPARE (discover_firmware (sys->path ()).limit, 100);
  }

  void callerGone ()
  {
    hold = true;
    QProcess client;
    client.start ("./openvantage", { "--cpu-temperature-limit=90" });
    QTRY_VERIFY (decide);
    client.kill ();
    QVERIFY (client.waitForFinished ());
    QTRY_VERIFY (!server.interface ()->isServiceRegistered (sender).value ());
    decide (true);
    QCOMPARE (discover_firmware (sys->path ()).limit, 100);
  }

  void incompatibleOrMismatched ()
  {
    server.unregisterObject (helper_path);
    OtherHelper other;
    QVERIFY (server.registerObject (helper_path, &other, QDBusConnection::ExportAllSlots));
    request ("custom");
    QTRY_VERIFY (finished);
    QVERIFY (result.error.contains ("incompatible"));
    QCOMPARE (other.writes, 0);
    other.version = 1;
    request ("custom");
    QTRY_VERIFY (finished);
    QVERIFY (result.error.contains ("verified"));
    QCOMPARE (other.writes, 1);
    QCOMPARE (result.state.profile, "balanced");
  }
};

QTEST_GUILESS_MAIN (HelperTest)
#include "helper-test.moc"
