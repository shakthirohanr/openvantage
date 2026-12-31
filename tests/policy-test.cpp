// SPDX-License-Identifier: GPL-3.0-or-later
// Run the actual PolkitQt authorization adapter against a private test bus.
// Neither process in this test can open a firmware attribute for writing.
#include "authorization.h"
#include "fake.h"

#include <QCoreApplication>
#include <QDBusArgument>
#include <QDBusMessage>
#include <QProcess>
#include <QTest>

static constexpr auto action = "io.github.shakthirohanr.openvantage.set-temperature";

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
    for (bool allowed : { false, true })
      {
        policy.allow = allowed;
        policy.checks = 0;
        QProcess checker;
        checker.start (QCoreApplication::applicationFilePath (), { "--probe", bus.baseService () });
        QVERIFY (checker.waitForStarted ());
        QTRY_COMPARE_WITH_TIMEOUT (checker.state (), QProcess::NotRunning, 5000);
        const auto diagnostics = checker.readAllStandardError ();
        QVERIFY2 (checker.exitCode () == (allowed ? 0 : 1), diagnostics.constData ());
        QCOMPARE (policy.checks, 1);
        QCOMPARE (policy.kind, "system-bus-name");
        QCOMPARE (policy.subject, bus.baseService ());
        QCOMPARE (policy.requested, action);
        QCOMPARE (policy.flags, 1u);
      }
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
      QTimer::singleShot (0, &app, [&] {
        authorize (app.arguments ().at (2), action, [&] (bool ok) { app.exit (ok ? 0 : 1); });
      });
      return app.exec ();
    }
  PolicyTest test;
  return QTest::qExec (&test, argc, argv);
}

#include "policy-test.moc"
