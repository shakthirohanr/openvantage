// SPDX-License-Identifier: GPL-3.0-or-later
// Run the client, helper and PolkitQt adapter on a private bus. Only the
// authorization authority and the hardware files are simulated.
#include "advanced.h"
#include "authorization.h"
#include "fake.h"
#include "service.h"

#include <QCoreApplication>
#include <QDBusArgument>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QFile>
#include <QProcess>
#include <QTemporaryDir>
#include <QTest>

class Policy : public QDBusVirtualObject
{
public:
  bool allow = false;
  int checks = 0;
  QString subject;
  QString kind;
  QString requested;
  uint flags = 0;

  QString introspect (const QString &) const override { return {}; }

  bool handleMessage (const QDBusMessage &call, const QDBusConnection &bus) override
  {
    if (call.member () == "GetAll")
      return bus.send (call.createReply (QVariant (QVariantMap {})));
    if (call.member () != "CheckAuthorization")
      return false;
    ++checks;
    const auto args = call.arguments ();
    const auto caller = args.value (0).value<QDBusArgument> ();
    QVariantMap details;
    caller.beginStructure ();
    caller >> kind >> details;
    caller.endStructure ();
    subject = details.value ("name").toString ();
    requested = args.value (1).toString ();
    flags = args.value (3).toUInt ();
    QDBusArgument result;
    result.beginStructure ();
    result << allow << false << QMap<QString, QString> {};
    result.endStructure ();
    return bus.send (call.createReply (QVariant::fromValue (result)));
  }
};

class PolicyTest : public QObject
{
  Q_OBJECT
private slots:
  void check ()
  {
    auto bus = QDBusConnection::systemBus ();
    Policy policy;
    QVERIFY (bus.registerService ("org.freedesktop.PolicyKit1"));
    QVERIFY (bus.registerVirtualObject ("/org/freedesktop/PolicyKit1/Authority", &policy));
    QTemporaryDir dir;
    QVERIFY (dir.isValid ());
    const auto files = write_firmware (dir.path () + "/mock-sys", "max-power", "86");
    QProcess helper;
    helper.start (QCoreApplication::applicationFilePath (), { "--probe", dir.path () });
    QVERIFY (helper.waitForStarted ());
    QTRY_VERIFY (bus.interface ()->isServiceRegistered (helper_service).value ());

    FirmwareResult result;
    auto check_action = [&] (const QString &mode, int degrees, const QString &action, bool allowed) {
      policy.allow = allowed;
      policy.checks = 0;
      bool finished = false;
      QObject context;
      change_firmware (&context, mode, degrees, [&] (FirmwareResult response) {
        result = response;
        finished = true;
      });
      QTRY_VERIFY (finished);
      QCOMPARE (policy.checks, 1);
      QCOMPARE (policy.kind, "system-bus-name");
      QCOMPARE (policy.subject, bus.baseService ());
      QCOMPARE (policy.requested, "io.github.shakthirohanr.openvantage." + action);
      QCOMPARE (policy.flags, 1u);
      QCOMPARE (result.error.isEmpty (), allowed);
    };
    check_action ("custom", -1, "enter-custom", false);
    QCOMPARE (result.state.profile, "max-power");
    QFile value (files.limit + "current_value");
    QVERIFY (value.open (QIODevice::ReadOnly));
    QCOMPARE (value.readAll (), "86");
    check_action ("custom", -1, "enter-custom", true);
    QCOMPARE (result.state.profile, "custom");
    QVERIFY (result.reapplied);
    QVERIFY (value.seek (0));
    QCOMPARE (value.readAll (), "86\n");
    check_action ({}, 90, "set-temperature", false);
    QCOMPARE (result.state.limit, 86);
    check_action ({}, 90, "set-temperature", true);
    QCOMPARE (result.state.limit, 90);
    check_action ("max-power", -1, "set-firmware", true);
    QCOMPARE (result.state.profile, "max-power");
    helper.terminate ();
    QVERIFY (helper.waitForFinished ());
  }
};

int
main (int argc, char **argv)
{
  QCoreApplication app (argc, argv);
  if (!private_bus ())
    return 99;
  if (argc == 3 && app.arguments ().at (1) == "--probe")
    {
      FirmwareService service (app.arguments ().at (2) + "/mock-sys", authorize);
      auto bus = QDBusConnection::systemBus ();
      if (!bus.registerObject (helper_path, &service, QDBusConnection::ExportScriptableSlots)
          || !bus.registerService (helper_service))
        return 1;
      return app.exec ();
    }
  PolicyTest test;
  return QTest::qExec (&test, argc, argv);
}

#include "policy-test.moc"
