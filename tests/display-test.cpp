// SPDX-License-Identifier: GPL-3.0-or-later
#include "display-panel.h"
#include "fake.h"

#include <QComboBox>
#include <QLabel>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QTest>
#ifdef HAVE_KSCREEN
#include "kscreen.h"
#include <KScreen/Config>
#include <KScreen/Mode>
#include <KScreen/Output>
#include <KScreen/Screen>
#endif

namespace
{
constexpr int high = 165003;
constexpr int low = 60000;

struct ScreenDouble
{
  PanelModes state { "eDP-2/panel", { 2560, 1440 },
                     { { low, "slow" }, { high, "fast" } }, high };
  QList<int> writes;
  bool ignore = false;
  bool delay = false;
  DisplayResult pending;
  ReadDisplay read = [this] (QObject *, DisplayRead done) {
    done (state, [this] (int rate, DisplayResult result) {
      writes << rate;
      if (!ignore)
        state.current = rate;
      if (delay)
        pending = result;
      else
        result (!ignore);
    });
  };
};

void
preview (QWidget &widget)
{
  auto *rates = widget.findChild<QComboBox *> ("refreshRate");
  auto *apply = widget.findChild<QPushButton *> ("tryRate");
  QVERIFY (rates && apply);
  QVERIFY (rates->isVisible ());
  QCOMPARE (rates->currentText (), "165 Hz");
  QVERIFY (!apply->isEnabled ());
  rates->setCurrentIndex (rates->findData (low));
  QVERIFY (apply->isEnabled ());
  apply->click ();
}

#ifdef HAVE_KSCREEN
KScreen::ModePtr
mode (const QString &id, float rate, QSize size = { 2560, 1440 })
{
  const auto result = KScreen::ModePtr::create ();
  result->setSize (size);
  result->setId (id);
  result->setRefreshRate (rate);
  return result;
}

KScreen::OutputPtr
output (int id, KScreen::Output::Type type)
{
  const auto result = KScreen::OutputPtr::create ();
  result->setId (id);
  result->setName (type == KScreen::Output::Panel ? "eDP-2" : "HDMI-A-1");
  result->setType (type);
  result->setConnected (true);
  // Newer KScreen ignores setEnabled unless the output is switchable.
  []<class Output> (Output &device) {
    if constexpr (requires { Output::Capability::Disable; })
      device.setCapabilities (Output::Capability::Disable);
  } (*result);
  result->setEnabled (true);
  result->setScale (1.3);
  result->setPos ({ (id - 1) * 2560, 0 });
  result->setModes ({ { "1", mode ("1", 165.003f) }, { "2", mode ("2", 60) },
                      { "3", mode ("3", 144, { 1920, 1080 }) },
                      { "4", mode ("4", qQNaN ()) }, { "5", mode ("5", 0) },
                      { "6", mode ("6", 165.003f) } });
  result->setCurrentModeId ("1");
  return result;
}

template<typename Output>
void
exclude_custom_modes (Output &panel, const KScreen::ConfigPtr &config)
{
  if constexpr (requires { panel.customModes (); })
    {
      auto modes = panel.customModes ();
      auto &custom = modes.emplaceBack ();
      custom.size = { 2560, 1440 };
      custom.refreshRate = 60;
      panel.setCustomModes (modes);
      QVERIFY (!with_rate (config, low));
      QCOMPARE (laptop_display (config).modes.size (), 1);
      panel.setCustomModes ({});
    }
}
#endif
} // namespace

class DisplayTest : public QObject
{
  Q_OBJECT

private slots:
  void initTestCase () { QVERIFY (private_bus ()); }

  void keep ()
  {
    ScreenDouble screen;
    DisplayPanel panel (screen.read, 100);
    panel.refresh ();
    auto *rates = panel.findChild<QComboBox *> ("refreshRate");
    QCOMPARE (rates->count (), 2);
    rates->setCurrentIndex (0);
    panel.refresh ();
    QCOMPARE (rates->currentText (), "60 Hz");
    QVERIFY (screen.writes.isEmpty ());
    panel.findChild<QPushButton *> ("tryRate")->click ();
    QCOMPARE (screen.writes, QList<int> { low });
    QVERIFY (panel.active ());
    panel.findChild<QPushButton *> ("keepRate")->click ();
    QVERIFY (!panel.active ());
    QTest::qWait (150);
    QCOMPARE (screen.writes, QList<int> { low });
    QCOMPARE (rates->currentData ().toInt (), low);
  }

  void timeout ()
  {
    ScreenDouble screen;
    DisplayPanel panel (screen.read, 100);
    panel.refresh ();
    preview (panel);
    QVERIFY (panel.findChild<QPushButton *> ("keepRate")->isVisible ());
    QTRY_VERIFY (!panel.active ());
    QCOMPARE (screen.writes, QList<int> ({ low, high }));
    QCOMPARE (screen.state.current, high);
  }

  void lostReply ()
  {
    ScreenDouble screen;
    screen.delay = true;
    DisplayPanel panel (screen.read, 100);
    panel.refresh ();
    preview (panel);
    QVERIFY (screen.pending);
    screen.delay = false;
    QTRY_VERIFY (!panel.active ());
    QCOMPARE (screen.writes, QList<int> ({ low, high }));
    screen.pending (true);
    QVERIFY (!panel.active ());
    QCOMPARE (screen.writes.size (), 2);
  }

  void delayedReadback ()
  {
    ScreenDouble screen;
    screen.delay = true;
    DisplayPanel panel (screen.read);
    panel.refresh ();
    preview (panel);
    screen.state.current = high;
    screen.pending (true);
    QVERIFY (panel.active ());
    screen.delay = false;
    screen.state.current = low;
    QTRY_VERIFY (panel.findChild<QPushButton *> ("keepRate")->isVisible ());
    screen.state.modes.insert (120000, "new-mode");
    panel.revert ();
    QCOMPARE (screen.writes, QList<int> ({ low, high }));
  }

  void revertAndHide ()
  {
    ScreenDouble screen;
    DisplayPanel panel (screen.read);
    panel.refresh ();
    preview (panel);
    panel.findChild<QPushButton *> ("revertRate")->click ();
    QCOMPARE (screen.writes, QList<int> ({ low, high }));
    preview (panel);
    panel.hide ();
    QCOMPARE (screen.writes, QList<int> ({ low, high, low, high }));
    QVERIFY (!panel.active ());
  }

  void staleAndExternalChanges ()
  {
    ScreenDouble screen;
    DisplayPanel panel (screen.read);
    panel.refresh ();
    screen.state.panel = "different-panel";
    preview (panel);
    QVERIFY (!panel.active ());
    QVERIFY (screen.writes.isEmpty ());
    screen.state.modes[low] = "reassigned";
    preview (panel);
    QVERIFY (screen.writes.isEmpty ());
    preview (panel);
    screen.state.current = 120000;
    screen.state.modes.insert (120000, "other");
    panel.revert ();
    QCOMPARE (screen.writes, QList<int> { low });
    QCOMPARE (screen.state.current, 120000);
    QVERIFY (!panel.active ());
  }

  void unavailable ()
  {
    ScreenDouble screen;
    screen.state.modes.remove (low);
    DisplayPanel panel (screen.read);
    panel.refresh ();
    QVERIFY (!panel.findChild<QPushButton *> ("tryRate")->isVisible ());
    screen.state = {};
    panel.refresh ();
    QVERIFY (panel.isHidden ());
    QVERIFY (screen.writes.isEmpty ());
  }

  void failedWrite ()
  {
    ScreenDouble screen;
    DisplayPanel panel (screen.read);
    panel.refresh ();
    screen.ignore = true;
    preview (panel);
    QVERIFY (!panel.active ());
    QCOMPARE (screen.writes, QList<int> { low });
    auto *message = panel.findChild<QLabel *> ("displayInfo");
    QVERIFY (message->isVisible ());
    screen.ignore = false;
    preview (panel);
    screen.ignore = true;
    panel.revert ();
    QVERIFY (message->text ().contains ("Could not confirm"));
    QCOMPARE (screen.state.current, low);
  }

  void closeDuringApply ()
  {
    ScreenDouble screen;
    PowerWindow window (false, screen.read);
    window.start ();
    window.resize (400, 340);
    screen.delay = true;
    preview (window);
    auto *panel = window.findChild<DisplayPanel *> ();
    QVERIFY (panel->active ());
    QVERIFY (!window.close ());
    screen.delay = false;
    QVERIFY (screen.pending);
    screen.pending (true);
    QCOMPARE (screen.writes, QList<int> ({ low, high }));
    QVERIFY (!panel->active ());
  }

  void suspend ()
  {
    ScreenDouble screen;
    PowerWindow window (false, screen.read);
    window.start ();
    window.resize (400, 340);
    preview (window);
    auto *scroll = window.findChild<QScrollArea *> ();
    QTRY_COMPARE (scroll->horizontalScrollBar ()->maximum (), 0);
    QVERIFY (QMetaObject::invokeMethod (&window, "resume", Q_ARG (bool, true)));
    QCOMPARE (screen.writes, QList<int> ({ low, high }));
  }

#ifdef HAVE_KSCREEN
  void kscreenModes ()
  {
    auto config = KScreen::ConfigPtr::create ();
    config->setScreen (KScreen::ScreenPtr::create ());
    auto panel = output (1, KScreen::Output::Panel);
    auto hdmi = output (2, KScreen::Output::HDMI);
    config->addOutput (hdmi);
    QVERIFY (!laptop_display (config).current);
    config->addOutput (panel);
    const auto state = laptop_display (config);
    QCOMPARE (state.modes.size (), 2);
    QCOMPARE (state.modes.value (high), "1");
    QCOMPARE (state.modes.value (low), "2");
    QCOMPARE (state.current, high);
    QVERIFY (!with_rate (config, high));
    QVERIFY (!with_rate (config, 144000));
    QVERIFY (!with_rate (config, 99999));
    const auto candidate = with_rate (config, low);
    QVERIFY (candidate);
    QCOMPARE (candidate->output (1)->currentModeId (), "2");
    QCOMPARE (candidate->output (1)->scale (), panel->scale ());
    QCOMPARE (candidate->output (2)->currentModeId (), "1");
    QCOMPARE (candidate->output (2)->pos (), hdmi->pos ());
    QCOMPARE (panel->currentModeId (), "1");
    panel->setCurrentModeId ("6");
    QVERIFY (!with_rate (config, low));
    panel->setCurrentModeId ("1");
    exclude_custom_modes (*panel, config);
    hdmi->setReplicationSource (1);
    QVERIFY (!with_rate (config, low));
    hdmi->setReplicationSource (0);
    panel->setEnabled (false);
    QVERIFY (!with_rate (config, low));
    panel->setEnabled (true);
    panel->setConnected (false);
    QVERIFY (!with_rate (config, low));
    panel->setConnected (true);
    config->addOutput (output (3, KScreen::Output::Panel));
    QVERIFY (!with_rate (config, low));
  }
#endif
};

QTEST_MAIN (DisplayTest)
#include "display-test.moc"
