// SPDX-License-Identifier: GPL-3.0-or-later
#include "fake.h"
#include "window.h"

#include <QApplication>
#include <QComboBox>
#include <QLabel>
#include <QMenu>
#include <QPushButton>
#include <QRadioButton>
#include <QSystemTrayIcon>
#include <QTest>

class WindowTest : public QObject
{
  Q_OBJECT
  Fake fake;

private slots:
  void initTestCase ()
  {
    QVERIFY (fake.start ());
    QApplication::setWindowIcon (QIcon (":/openvantage.svg"));
  }
  void init () { fake.reset (); }

  void readOnlyEvents ()
  {
    PowerWindow window (false);
    window.start ();
    QTRY_VERIFY (window.findChild<QRadioButton *> ("charge-long-life"));
    QTRY_VERIFY (window.findChild<QRadioButton *> ("profile-balanced"));
    auto *charging = window.findChild<QRadioButton *> ("charge-long-life");
    auto *balanced = window.findChild<QRadioButton *> ("profile-balanced");
    QVERIFY (charging->isChecked ());
    QVERIFY (balanced->isChecked ());
    const int reads = fake.data.reads;
    window.findChild<QPushButton *> ("refresh")->click ();
    QTRY_VERIFY (fake.data.reads > reads);
    fake.data.active = "power-saver";
    fake.notify (profiles, "ActiveProfile", fake.data.active);
    fake.data.charge = 8;
    fake.notify (upower, "ChargeStrategy", fake.data.charge);
    QTRY_VERIFY (!balanced->isChecked ());
    QTRY_VERIFY (!charging->isChecked ());
    fake.data.active = "balanced";
    QVERIFY (QMetaObject::invokeMethod (&window, "resume", Q_ARG (bool, false)));
    QTRY_VERIFY (balanced->isChecked ());
    fake.data.removed = true;
    fake.device_event ("DeviceRemoved");
    QTRY_VERIFY (!window.findChild<QRadioButton *> ("charge-long-life"));
    fake.data.removed = false;
    fake.device_event ("DeviceAdded");
    QTRY_VERIFY (window.findChild<QRadioButton *> ("charge-long-life"));
    QVERIFY (fake.data.writes.isEmpty ());
  }

  void apply ()
  {
    PowerWindow window (false);
    window.start ();
    QTRY_VERIFY (window.findChild<QRadioButton *> ("charge-fast"));
    QTRY_VERIFY (window.findChild<QRadioButton *> ("profile-power-saver"));
    auto *fast = window.findChild<QRadioButton *> ("charge-fast");
    auto *saver = window.findChild<QRadioButton *> ("profile-power-saver");
    fake.data.behavior = Fixture::Delay;
    fast->click ();
    QVERIFY (!fast->isEnabled ());
    QVERIFY (saver->isEnabled ());
    fast->click ();
    QTRY_VERIFY (fast->isEnabled ());
    QVERIFY (fast->isChecked ());
    QCOMPARE (fake.data.writes, QStringList { "/dev/bat=Fast" });
    fake.data.behavior = Fixture::Deny;
    saver->click ();
    QTRY_VERIFY (saver->isEnabled ());
    QVERIFY (!saver->isChecked ());
    QVERIFY (window.findChild<QLabel *> ("profileInfo")->text ().contains ("denied"));
    QCOMPARE (fake.data.writes.size (), 2);
  }

  void chooseBattery ()
  {
    fake.data.two = true;
    PowerWindow window (false);
    window.start ();
    auto *selector = window.findChild<QComboBox *> ("battery");
    QTRY_VERIFY (selector->isVisible ());
    QCOMPARE (selector->currentIndex (), -1);
    QVERIFY (!window.findChild<QRadioButton *> ("charge-standard"));
    selector->setCurrentIndex (1);
    emit selector->activated (1);
    QVERIFY (fake.data.writes.isEmpty ());
    auto *standard = window.findChild<QRadioButton *> ("charge-standard");
    QVERIFY (standard);
    standard->click ();
    QTRY_VERIFY (standard->isEnabled ());
    QCOMPARE (fake.data.writes, QStringList { "/dev/second=Standard" });
  }

  void serviceRestart ()
  {
    PowerWindow window (false);
    window.start ();
    QTRY_VERIFY (window.findChild<QRadioButton *> ("profile-balanced"));
    QVERIFY (fake.bus.unregisterService (profiles));
    QTRY_VERIFY (!window.findChild<QRadioButton *> ("profile-balanced"));
    fake.data.active = "power-saver";
    QVERIFY (fake.bus.registerService (profiles));
    QTRY_VERIFY (window.findChild<QRadioButton *> ("profile-power-saver"));
    QVERIFY (window.findChild<QRadioButton *> ("profile-power-saver")->isChecked ());
    QVERIFY (fake.data.writes.isEmpty ());
  }

  void trayActions ()
  {
    PowerSource charge (Source::Charging);
    charge.refresh ();
    QTRY_VERIFY (charge.state ().find ("BAT1"));
    QMenu menu;
    add_tray_choices (&menu, charge, "Charging");
    const auto choices = menu.actions ().first ()->menu ()->actions ();
    QCOMPARE (choices.size (), 3);
    QVERIFY (choices.last ()->isChecked ());
    QVERIFY (fake.data.writes.isEmpty ());
    choices.first ()->trigger ();
    QTRY_VERIFY (!charge.pending ());
    QCOMPARE (fake.data.writes, QStringList { "/dev/bat=Fast" });
    QCOMPARE (charge.state ().find ("BAT1")->current, "fast");
  }

  void trayFallback ()
  {
    QVERIFY (!QSystemTrayIcon::isSystemTrayAvailable ());
    PowerWindow window (true);
    window.start ();
    QVERIFY (window.isVisible ());
    QTRY_VERIFY (window.findChild<QRadioButton *> ("charge-fast"));
    QVERIFY (window.close ());
    QVERIFY (!window.isVisible ());
    QVERIFY (fake.data.writes.isEmpty ());
  }
};

QTEST_MAIN (WindowTest)
#include "window-test.moc"
