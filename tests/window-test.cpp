// SPDX-License-Identifier: GPL-3.0-or-later
#include "fake.h"
#include "firmware-panel.h"
#include "firmware.h"
#include "window.h"

#include <KLed>
#include <QApplication>
#include <QColor>
#include <QComboBox>
#include <QDBusContext>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QFontDatabase>
#include <QLabel>
#include <QMenu>
#include <QScrollArea>
#include <QScrollBar>
#include <QSpinBox>
#include <QPushButton>
#include <QRadioButton>
#include <QSystemTrayIcon>
#include <QTest>

class FirmwareDouble : public QObject, protected QDBusContext
{
  Q_OBJECT
  Q_CLASSINFO ("D-Bus Interface", "io.github.shakthirohanr.openvantage.Firmware1")

public:
  Firmware state;
  int reads = 0;
  int writes = 0;
  int effective_limit = -1;
  QString limit_error;
  bool delay_read = false;
  QDBusMessage delayed;

public slots:
  QVariantMap GetCapabilities ()
  {
    ++reads;
    if (delay_read)
      {
        delay_read = false;
        setDelayedReply (true);
        delayed = message ().createReply (QVariant (state.capabilities ()));
        return {};
      }
    return state.capabilities ();
  }
  QVariantMap SetFirmwareProfile (const QString &mode)
  {
    ++writes;
    state.profile = mode;
    effective_limit = -1; // The stored number survives, enforcement does not.
    return state.capabilities ();
  }
  QVariantMap EnterCustomMode ()
  {
    ++writes;
    state.profile = "custom";
    effective_limit = -1;
    if (!state.has_saved_limit ())
      return state.capabilities ();
    auto result = write_limit (state.limit);
    if (!result.isEmpty ())
      result.insert ("LimitReapplied", true);
    return result;
  }
  QVariantMap ReapplyCpuTemperatureLimit (int expected)
  {
    if (state.profile != "custom" || state.limit != expected)
      {
        sendErrorReply (QString (helper_service) + ".Error.Changed", "The saved limit changed.");
        return {};
      }
    return SetCpuTemperatureLimit (expected);
  }
  QVariantMap SetCpuTemperatureLimit (int value)
  {
    ++writes;
    return write_limit (value);
  }

private:
  QVariantMap write_limit (int value)
  {
    if (!limit_error.isEmpty ())
      {
        sendErrorReply (QString (helper_service) + ".Error." + limit_error,
                        limit_error == "WriteFailed" ? "Device or resource busy" : "Change not confirmed.");
        return {};
      }
    state.limit = effective_limit = value;
    return state.capabilities ();
  }
};

class WindowTest : public QObject
{
  Q_OBJECT
  Fake fake;
  FirmwareDouble helper;
  QDBusConnection bus { "unused" };

  void only_window (const PowerWindow &window)
  {
    QVERIFY (window.isVisible ());
    QVERIFY (!QApplication::activeModalWidget ());
    for (auto *widget : QApplication::topLevelWidgets ())
      if (widget->isVisible ())
        QCOMPARE (widget, static_cast<const QWidget *> (&window));
  }

private slots:
  void initTestCase ()
  {
    QVERIFY (fake.start ());
    bus = QDBusConnection::connectToBus (
      qEnvironmentVariable ("DBUS_SESSION_BUS_ADDRESS"), "advanced-test");
    QVERIFY (bus.registerObject (helper_path, &helper, QDBusConnection::ExportAllSlots));
    QApplication::setWindowIcon (QIcon (":/openvantage.svg"));
  }
  void init ()
  {
    fake.reset ();
    helper.reads = helper.writes = 0;
    helper.effective_limit = -1;
    helper.limit_error.clear ();
    helper.delay_read = false;
    helper.delayed = {};
    helper.state.profile = "custom";
    helper.state.choices = { "balanced", "custom", "max-power" };
    helper.state.minimum = 85;
    helper.state.maximum = 100;
    helper.state.step = 1;
    helper.state.limit = helper.state.default_limit = 100;
  }

  void cleanup () { bus.unregisterService (helper_service); }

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

  void batteryHealth ()
  {
    fake.data.health = { { "Capacity", 86.2 }, { "Percentage", 81.0 }, { "ChargeCycles", 92 },
                         { "EnergyFull", 51.72 }, { "EnergyFullDesign", 60.0 } };
    fake.data.two = true;
    PowerWindow window (false);
    window.start ();
    auto *selector = window.findChild<QComboBox *> ("battery");
    auto *health = window.findChild<QLabel *> ("batteryHealth");
    QTRY_VERIFY (selector->isVisible ());
    QVERIFY (!health->isVisible ());
    selector->setCurrentIndex (0);
    emit selector->activated (0);
    QVERIFY (health->isVisible ());
    for (const auto *value : { "86.2%", "92", "51.72 Wh", "60 Wh" })
      QVERIFY (health->text ().contains (value));
    fake.data.health["ChargeCycles"] = 93;
    fake.notify (upower, "ChargeCycles", 93);
    QTRY_VERIFY (health->text ().contains ("93"));
    selector->setCurrentIndex (1);
    emit selector->activated (1);
    QVERIFY (!health->isVisible ());
    QVERIFY (fake.data.writes.isEmpty ());
  }

  void tabOrder ()
  {
    PowerWindow window (false);
    window.start ();
    QTRY_VERIFY (window.findChild<QRadioButton *> ("charge-long-life"));
    QTRY_VERIFY (window.findChild<QRadioButton *> ("profile-balanced"));
    auto *reload = window.findChild<QPushButton *> ("refresh");
    reload->setFocus ();
    for (const auto *name : { "charge-long-life", "profile-balanced", "advanced" })
      {
        QTest::keyClick (window.focusWidget (), Qt::Key_Tab);
        QCOMPARE (window.focusWidget ()->objectName (), QString (name));
      }
    QVERIFY (fake.data.writes.isEmpty ());
  }

  void hiddenFailure ()
  {
    PowerWindow window (false);
    window.start ();
    QTRY_VERIFY (window.findChild<QRadioButton *> ("profile-power-saver"));
    window.hide ();
    // Tray actions use the same PowerSource while the main window is hidden.
    fake.data.behavior = Fixture::Deny;
    window.findChild<QRadioButton *> ("profile-power-saver")->click ();
    auto *info = window.findChild<QLabel *> ("profileInfo");
    QTRY_VERIFY (info->text ().contains ("denied"));
    QVERIFY (!window.isVisible ());
    fake.data.degraded = "test reason";
    QVERIFY (QMetaObject::invokeMethod (&window, "show_window"));
    QTRY_VERIFY (info->text ().contains ("test reason"));
    QVERIFY (info->text ().contains ("denied"));
    only_window (window);
    window.findChild<QPushButton *> ("refresh")->click ();
    QTRY_VERIFY (!info->text ().contains ("denied"));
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

  void absentHelper ()
  {
    PowerWindow window (false);
    window.start ();
    window.findChild<QPushButton *> ("advanced")->click ();
    auto *info = window.findChild<QLabel *> ("firmwareInfo");
    QVERIFY (info);
    QTRY_VERIFY (info->text ().contains ("unavailable"));
    QVERIFY (!window.findChild<QPushButton *> ("applyLimit")->isVisible ());
    QVERIFY (fake.data.writes.isEmpty ());
  }

  void quietFirmwareRefresh ()
  {
    QVERIFY (bus.registerService (helper_service));
    PowerWindow window (false);
    window.start ();
    QTRY_VERIFY (window.findChild<QRadioButton *> ("profile-balanced"));
    auto *panel = window.findChild<FirmwarePanel *> ();
    auto *info = panel->findChild<QLabel *> ("firmwareInfo");
    auto *summary = panel->findChild<QLabel *> ("firmwareSummary");
    const auto previous = summary->text ();
    auto *spin = panel->findChild<QSpinBox *> ();
    auto *apply = panel->findChild<QPushButton *> ("applyLimit");
    helper.delay_read = true;
    panel->findChild<QPushButton *> ("advanced")->click ();
    QTRY_VERIFY (!helper.delay_read);
    QVERIFY (!info->isVisible ());
    QCOMPARE (summary->text (), previous);
    QVERIFY (bus.send (helper.delayed));
    QTRY_VERIFY (spin->isVisible ());
    spin->setValue (89);
    spin->setFocus ();
    const auto size = window.size ();
    helper.delay_read = true;
    fake.notify (profiles, "ActiveProfile", fake.data.active);
    QTRY_VERIFY (!helper.delay_read);
    QVERIFY (!info->isVisible ());
    QVERIFY (spin->isEnabled () && apply->isEnabled ());
    QCOMPARE (window.focusWidget (), spin);
    QCOMPARE (window.size (), size);
    QVERIFY (bus.send (helper.delayed));
    QTRY_VERIFY (panel->findChildren<QDBusPendingCallWatcher *> ().isEmpty ());
    QCOMPARE (spin->value (), 89);
    QCOMPARE (window.focusWidget (), spin);
    QCOMPARE (window.size (), size);
    QVERIFY (!info->isVisible ());

    helper.delay_read = true;
    window.findChild<QPushButton *> ("refresh")->click ();
    QTRY_VERIFY (!helper.delay_read);
    QVERIFY (bus.send (helper.delayed));
    QTRY_VERIFY (panel->findChildren<QDBusPendingCallWatcher *> ().isEmpty ());
    QCOMPARE (spin->value (), 89);
    QVERIFY (!info->isVisible ());

    // A burst of notifications needs just one more read, with the latest value.
    const int reads = helper.reads;
    helper.delay_read = true;
    helper.state.limit = 94;
    panel->refresh ();
    QTRY_VERIFY (!helper.delay_read);
    helper.state.limit = 92;
    panel->refresh ();
    panel->refresh ();
    QVERIFY (bus.send (helper.delayed));
    QTRY_COMPARE (spin->value (), 92);
    QCOMPARE (helper.reads, reads + 2);
    QVERIFY (!info->isVisible ());
    QCOMPARE (helper.writes, 0);
  }

  void applyDuringRefresh ()
  {
    QVERIFY (bus.registerService (helper_service));
    PowerWindow window (false);
    window.start ();
    QTRY_VERIFY (window.findChild<QRadioButton *> ("profile-balanced"));
    auto *panel = window.findChild<FirmwarePanel *> ();
    auto *spin = panel->findChild<QSpinBox *> ();
    auto *current = panel->findChild<QLabel *> ("currentLimit");
    panel->findChild<QPushButton *> ("advanced")->click ();
    QTRY_VERIFY (spin->isVisible ());
    helper.delay_read = true;
    panel->refresh ();
    QTRY_VERIFY (!helper.delay_read);
    spin->setValue (89);
    auto *apply = panel->findChild<QPushButton *> ("applyLimit");
    QVERIFY (apply->isEnabled ());
    apply->click ();
    QVERIFY (!apply->isEnabled ());
    QTRY_COMPARE (current->text (), "89 °C");
    // The read that started before Apply still reports the old limit.
    QVERIFY (bus.send (helper.delayed));
    QTRY_VERIFY (panel->findChildren<QDBusPendingCallWatcher *> ().isEmpty ());
    QCOMPARE (current->text (), "89 °C");
    QCOMPARE (spin->value (), 89);
    QCOMPARE (helper.writes, 1);
  }

  void firmwareModeLight ()
  {
    helper.state.profile = "low-power";
    helper.state.limit = 86;
    helper.state.choices = { "low-power", "balanced", "performance", "max-power", "custom" };
    QVERIFY (bus.registerService (helper_service));
    PowerWindow window (false);
    window.start ();
    QTRY_VERIFY (window.findChild<QRadioButton *> ("profile-balanced"));
    auto *toggle = window.findChild<QPushButton *> ("advanced");
    auto *summary = window.findChild<QLabel *> ("firmwareSummary");
    auto *led = window.findChild<KLed *> ("firmwareLed");
    QVERIFY (led);
    toggle->click ();
    QTRY_VERIFY (window.findChild<QPushButton *> ("custom")->isVisible ());
    QVERIFY (led->isVisible ());
    QCOMPARE (led->state (), KLed::On);
    QCOMPARE (led->color (), QColorConstants::Svg::dodgerblue);

    // The desktop profile stays Balanced while the firmware mode changes.
    auto check_mode = [&] (const QString &profile, const QColor &color) {
      helper.state.profile = profile;
      window.findChild<QPushButton *> ("refresh")->click ();
      QTRY_COMPARE (summary->text (), "Mode: " + choice_label (profile));
      QCOMPARE (led->isVisible (), color.isValid ());
      if (color.isValid ())
        QCOMPARE (led->color (), color);
    };
    check_mode ("balanced", Qt::white);
    check_mode ("performance", Qt::red);
    check_mode ("unknown", {});
    check_mode ("custom", QColorConstants::Svg::mediumorchid);
    check_mode ("max-power", QColorConstants::Svg::mediumorchid);
    toggle->click ();
    QVERIFY (led->isVisible ());
    QCOMPARE (led->color (), QColorConstants::Svg::mediumorchid);
    QCOMPARE (summary->text (), "Mode: Max Power");
    QCOMPARE (helper.writes, 0);
    QVERIFY (fake.data.writes.isEmpty ());
  }

  void firmwareControls ()
  {
    helper.state.profile = "balanced";
    helper.state.choices = { "balanced", "custom" };
    helper.state.step = 3;
    helper.state.default_limit = 97;
    QVERIFY (bus.registerService (helper_service));
    PowerWindow window (false);
    window.start ();
    QTRY_VERIFY (window.findChild<QRadioButton *> ("profile-balanced"));
    auto *toggle = window.findChild<QPushButton *> ("advanced");
    auto *custom = window.findChild<QPushButton *> ("custom");
    auto *restore = window.findChild<QPushButton *> ("restore");
    auto *spin = window.findChild<QSpinBox *> ();
    auto *apply = window.findChild<QPushButton *> ("applyLimit");
    auto *confirm = window.findChild<QPushButton *> ("confirmLimit");
    auto *cancel = window.findChild<QPushButton *> ("cancelLimit");
    auto *question = window.findChild<QLabel *> ("limitQuestion");
    QCOMPARE (helper.reads, 0);
    QVERIFY (!custom->isVisible ());
    toggle->click ();
    QTRY_VERIFY (custom->isVisible () && custom->isEnabled ());
    only_window (window);
    QVERIFY (!window.findChild<QPushButton *> ("maxPower")->isVisible ());
    QVERIFY (!spin->isVisible ());
    QCOMPARE (helper.writes, 0);
    custom->click ();
    QTRY_VERIFY (spin->isVisible () && spin->isEnabled ());
    QCOMPARE (spin->value (), 100);
    QCOMPARE (spin->minimum (), 85);
    QCOMPARE (spin->singleStep (), 3);
    QCOMPARE (helper.writes, 1);
    QCOMPARE (helper.effective_limit, 100);
    QVERIFY (apply->isEnabled ());
    QCOMPARE (apply->text (), "Reapply limit");

    // Editing alone never writes. A single click applies a valid value.
    spin->setValue (90);
    QVERIFY (!apply->isEnabled ());
    QVERIFY (window.findChild<QLabel *> ("firmwareInfo")->text ().contains ("3 °C"));
    spin->setValue (94);
    QCOMPARE (helper.writes, 1);
    QCOMPARE (apply->text (), "Apply limit");
    apply->click ();
    only_window (window);
    QVERIFY (!question->isVisible ());
    QVERIFY (!confirm->isVisible ());
    QVERIFY (spin->isVisible ());
    QVERIFY (!apply->isEnabled ());
    QVERIFY (window.findChild<QRadioButton *> ("charge-fast")->isEnabled ());
    apply->click ();
    QTRY_VERIFY (spin->isEnabled ());
    QCOMPARE (helper.state.limit, 94);
    QCOMPARE (helper.writes, 2);
    QVERIFY (apply->isEnabled ());
    QCOMPARE (apply->text (), "Reapply limit");

    restore->click ();
    QVERIFY (question->isVisible ());
    QVERIFY (question->text ().contains ("94 °C"));
    QVERIFY (question->text ().contains ("97 °C"));
    QVERIFY (confirm->isVisible ());
    cancel->click ();
    QVERIFY (!confirm->isVisible ());
    QCOMPARE (spin->value (), 94);
    QCOMPARE (helper.writes, 2);
    restore->click ();
    confirm->click ();
    QTRY_VERIFY (spin->isEnabled ());
    QCOMPARE (helper.state.limit, 97);
    QCOMPARE (helper.writes, 3);
    helper.state.default_limit = 87;
    window.findChild<QPushButton *> ("refresh")->click ();
    QTRY_VERIFY (!restore->isVisible ());
    toggle->click ();
    QVERIFY (!spin->isVisible ());
    QVERIFY (window.findChild<QLabel *> ("firmwareSummary")->text ().contains ("97 °C"));
    only_window (window);
    QVERIFY (fake.data.writes.isEmpty ());
  }

  void maxPowerHidesLimit ()
  {
    helper.state.profile = "max-power";
    helper.state.limit = 85;
    QVERIFY (bus.registerService (helper_service));
    PowerWindow window (false);
    window.start ();
    QTRY_VERIFY (window.findChild<QRadioButton *> ("profile-balanced"));
    auto *toggle = window.findChild<QPushButton *> ("advanced");
    auto *summary = window.findChild<QLabel *> ("firmwareSummary");
    auto *custom = window.findChild<QPushButton *> ("custom");
    auto *current = window.findChild<QLabel *> ("currentLimit");
    auto *spin = window.findChild<QSpinBox *> ();
    toggle->click ();
    QTRY_VERIFY (custom->isVisible () && custom->isEnabled ());
    QCOMPARE (summary->text (), "Mode: Max Power");
    for (auto *label : window.findChildren<QLabel *> ())
      if (label->isVisible ())
        {
          QVERIFY (!label->text ().contains ("°C"));
          QVERIFY (!label->text ().contains ("limit", Qt::CaseInsensitive));
        }
    QVERIFY (!spin->isVisible ());
    toggle->click ();
    QCOMPARE (summary->text (), "Mode: Max Power");
    QCOMPARE (helper.writes, 0);

    toggle->click ();
    QTRY_VERIFY (custom->isVisible () && custom->isEnabled ());
    custom->click ();
    QTRY_VERIFY (current->isVisible () && spin->isVisible ());
    QCOMPARE (current->text (), "85 °C");
    QCOMPARE (spin->value (), 85);
    QCOMPARE (helper.effective_limit, 85);
    QCOMPARE (helper.writes, 1);
    QVERIFY (window.findChild<QLabel *> ("firmwareInfo")->text ().contains ("85 °C"));
    window.findChild<QPushButton *> ("maxPower")->click ();
    QTRY_COMPARE (summary->text (), "Mode: Max Power");
    QVERIFY (!current->isVisible ());
    QVERIFY (!spin->isVisible ());
    QCOMPARE (helper.writes, 2);
    QCOMPARE (helper.effective_limit, -1);
    QCOMPARE (helper.state.limit, 85);
  }

  void failedReapply ()
  {
    helper.state.profile = "max-power";
    helper.state.limit = 86;
    helper.limit_error = "WriteFailed";
    QVERIFY (bus.registerService (helper_service));
    PowerWindow window (false);
    window.start ();
    QTRY_VERIFY (window.findChild<QRadioButton *> ("profile-balanced"));
    window.findChild<QPushButton *> ("advanced")->click ();
    auto *custom = window.findChild<QPushButton *> ("custom");
    auto *apply = window.findChild<QPushButton *> ("applyLimit");
    auto *feedback = window.findChild<QLabel *> ("firmwareInfo");
    QTRY_VERIFY (custom->isVisible () && custom->isEnabled ());
    custom->click ();
    QTRY_VERIFY (apply->isVisible () && apply->isEnabled ());
    QCOMPARE (helper.state.profile, "custom");
    QCOMPARE (helper.state.limit, 86);
    QCOMPARE (helper.effective_limit, -1);
    QCOMPARE (helper.writes, 1);
    QVERIFY (feedback->text ().contains ("Custom mode is active"));
    QVERIFY (feedback->text ().contains ("Device or resource busy"));
    QCOMPARE (apply->text (), "Reapply limit");
    helper.limit_error.clear ();
    apply->click ();
    QTRY_VERIFY (apply->isEnabled ());
    QCOMPARE (helper.writes, 2);
    QCOMPARE (helper.effective_limit, 86);
    QVERIFY (feedback->isVisible ());
    QVERIFY (feedback->text ().contains ("Sent the saved limit of 86 °C"));
    only_window (window);
  }

  void cancelRestore ()
  {
    helper.state.default_limit = 95;
    QVERIFY (bus.registerService (helper_service));
    PowerWindow window (false);
    window.start ();
    QTRY_VERIFY (window.findChild<QRadioButton *> ("profile-balanced"));
    auto *toggle = window.findChild<QPushButton *> ("advanced");
    auto *spin = window.findChild<QSpinBox *> ();
    auto *confirm = window.findChild<QPushButton *> ("confirmLimit");
    auto *cancel = window.findChild<QPushButton *> ("cancelLimit");
    auto review = [&] {
      QTRY_VERIFY (spin->isVisible () && spin->isEnabled ());
      spin->setValue (85);
      window.findChild<QPushButton *> ("restore")->click ();
      QVERIFY (confirm->isVisible ());
    };
    toggle->click ();
    review ();
    QTest::keyClick (cancel, Qt::Key_Escape);
    QTRY_VERIFY (!confirm->isVisible ());
    QCOMPARE (window.focusWidget (), spin);
    review ();
    window.findChild<QPushButton *> ("refresh")->click ();
    QVERIFY (!confirm->isVisible ());
    QTRY_COMPARE (spin->value (), 100);
    review ();
    toggle->click ();
    QVERIFY (!confirm->isVisible ());
    toggle->click ();
    review ();
    fake.data.active = "power-saver";
    fake.notify (profiles, "ActiveProfile", fake.data.active);
    QTRY_VERIFY (!confirm->isVisible ());
    review ();
    window.hide ();
    window.show ();
    QVERIFY (!confirm->isVisible ());
    review ();
    QVERIFY (QMetaObject::invokeMethod (&window, "resume", Q_ARG (bool, true)));
    QVERIFY (!confirm->isVisible ());
    QCOMPARE (helper.writes, 0);
    QVERIFY (fake.data.writes.isEmpty ());
  }

  void changedBeforeApply ()
  {
    QVERIFY (bus.registerService (helper_service));
    PowerWindow window (false);
    window.start ();
    QTRY_VERIFY (window.findChild<QRadioButton *> ("profile-balanced"));
    window.findChild<QPushButton *> ("advanced")->click ();
    auto *spin = window.findChild<QSpinBox *> ();
    QTRY_VERIFY (spin->isVisible ());
    spin->setValue (85);
    helper.state.limit = 95;
    window.findChild<QPushButton *> ("applyLimit")->click ();
    QTRY_VERIFY (window.findChild<QLabel *> ("currentLimit")->text ().contains ("95 °C"));
    QVERIFY (window.findChild<QLabel *> ("firmwareInfo")->text ().contains ("changed"));
    QCOMPARE (helper.writes, 0);
    QCOMPARE (spin->value (), 85);
  }

  void narrowWindow ()
  {
    fake.data.performance = true;
    helper.state.default_limit = 95;
    QVERIFY (bus.registerService (helper_service));
    PowerWindow window (false);
    auto font = QFontDatabase::systemFont (QFontDatabase::FixedFont);
    font.setPointSize (12);
    window.setFont (font);
    window.start ();
    QTRY_VERIFY (window.findChild<QRadioButton *> ("profile-performance"));
    QTRY_VERIFY (window.findChild<QRadioButton *> ("charge-fast"));
    window.resize (400, 330);
    window.findChild<QPushButton *> ("advanced")->click ();
    auto *view = window.findChild<QScrollArea *> ();
    auto *spin = window.findChild<QSpinBox *> ();
    auto *apply = window.findChild<QPushButton *> ("applyLimit");
    QTRY_VERIFY (spin->isVisible ());
    QTRY_VERIFY (view->verticalScrollBar ()->maximum () > 0);
    QTRY_VERIFY (apply->height () >= apply->minimumSizeHint ().height ());
    QCOMPARE (view->horizontalScrollBar ()->maximum (), 0);
    window.findChild<QPushButton *> ("restore")->click ();
    auto *confirm = window.findChild<QPushButton *> ("confirmLimit");
    auto *question = window.findChild<QLabel *> ("limitQuestion");
    auto in_view = [view] (QWidget *widget) {
      const auto pos = widget->mapTo (view->viewport (), QPoint ());
      return view->viewport ()->rect ().contains (QRect (pos, widget->size ()));
    };
    QTRY_VERIFY (in_view (confirm) && in_view (question));
    QCOMPARE (view->horizontalScrollBar ()->maximum (), 0);
    only_window (window);
    QCOMPARE (helper.writes, 0);
  }

  void failedLimit ()
  {
    QVERIFY (bus.registerService (helper_service));
    PowerWindow window (false);
    window.start ();
    QTRY_VERIFY (window.findChild<QRadioButton *> ("profile-balanced"));
    window.findChild<QPushButton *> ("advanced")->click ();
    auto *spin = window.findChild<QSpinBox *> ();
    auto *apply = window.findChild<QPushButton *> ("applyLimit");
    auto *feedback = window.findChild<QLabel *> ("firmwareInfo");
    QTRY_VERIFY (spin->isVisible () && spin->isEnabled ());
    spin->setValue (85);
    helper.limit_error = "Mismatch";
    apply->click ();
    QTRY_VERIFY (apply->isEnabled ());
    QCOMPARE (helper.writes, 1);
    QCOMPARE (spin->value (), 85);
    QVERIFY (feedback->text ().contains ("85 °C"));
    QVERIFY (feedback->text ().contains ("100 °C"));
    const auto mismatch = feedback->text ();
    helper.limit_error = "WriteFailed";
    apply->click ();
    QTRY_VERIFY (apply->isEnabled ());
    QCOMPARE (helper.writes, 2);
    QVERIFY (feedback->text () != mismatch);
    QVERIFY (feedback->text ().contains ("write"));
    QVERIFY (feedback->text ().contains ("Device or resource busy"));
    QVERIFY (feedback->text ().contains ("85 °C"));
    QVERIFY (feedback->text ().contains ("100 °C"));
    QCOMPARE (spin->value (), 85);
    window.findChild<QPushButton *> ("refresh")->click ();
    QTRY_COMPARE (spin->value (), 100);
    QCOMPARE (helper.writes, 2);
    only_window (window);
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
