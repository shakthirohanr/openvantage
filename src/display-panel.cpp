// SPDX-License-Identifier: GPL-3.0-or-later
#include "display-panel.h"
#include "i18n.h"

#include <QApplication>
#include <QComboBox>
#include <QLabel>
#include <QPushButton>
#include <QScreen>
#include <QVBoxLayout>
#include <utility>

namespace
{
QString
rate_text (int millihertz)
{
  // Keep fractional video rates such as 59.94 Hz, without showing panel clock noise.
  return translate ("%L1 Hz").arg (qRound (millihertz / 10.0) / 100.0, 0, 'g', 6);
}

QString
restore_error ()
{
  return translate ("Could not confirm the previous refresh rate. Check Display Configuration in System Settings.");
}
} // namespace

DisplayPanel::DisplayPanel (ReadDisplay reader, int preview_ms)
  : SettingsPanel (translate ("Built-in display"), "displayInfo"), read (std::move (reader))
{
  setObjectName ("displayPanel");
  hide ();
  current = detail_label ();
  header->addWidget (current);
  auto *line = new QHBoxLayout;
  auto *label = detail_label (translate ("Refresh rate"));
  rates = new QComboBox;
  rates->setObjectName ("refreshRate");
  rates->setAccessibleName (label->text ());
  label->setBuddy (rates);
  apply = new QPushButton (translate ("Try"));
  apply->setAccessibleName (translate ("Try refresh rate"));
  apply->setObjectName ("tryRate");
  keep = new QPushButton (translate ("Keep"));
  keep->setObjectName ("keepRate");
  undo = new QPushButton (translate ("Revert"));
  undo->setObjectName ("revertRate");
  line->addWidget (label, 1);
  line->addWidget (rates);
  line->addWidget (apply);
  line->addWidget (keep);
  line->addWidget (undo);
  body->addLayout (line);

  deadline.setSingleShot (true);
  deadline.setInterval (preview_ms);
  deadline.setTimerType (Qt::PreciseTimer);
  connect (&deadline, &QTimer::timeout, this, [this] {
    // A missing reply does not imply that the compositor ignored the request.
    if (stage == Applying || stage == Preview)
      restore (true);
  });
  connect (&tick, &QTimer::timeout, this, &DisplayPanel::countdown);
  connect (rates, &QComboBox::currentIndexChanged, this, [this] {
    apply->setEnabled (!active () && rates->currentData ().toInt () != original.current);
  });
  connect (apply, &QPushButton::clicked, this, &DisplayPanel::try_rate);
  connect (undo, &QPushButton::clicked, this, &DisplayPanel::revert);
  connect (keep, &QPushButton::clicked, this, [this] {
    if (stage == Preview)
      {
        finish (trial);
        refresh ();
      }
  });

  const auto watch = [this] (QScreen *screen) {
    connect (screen, &QScreen::refreshRateChanged, this, &DisplayPanel::refresh);
    connect (screen, &QScreen::geometryChanged, this, &DisplayPanel::refresh);
  };
  for (auto *screen : QGuiApplication::screens ())
    watch (screen);
  connect (qApp, &QGuiApplication::screenAdded, this, [this, watch] (QScreen *screen) {
    watch (screen);
    refresh ();
  });
  connect (qApp, &QGuiApplication::screenRemoved, this, &DisplayPanel::refresh);
}

void
DisplayPanel::refresh ()
{
  if (active ())
    return;
  if (reading)
    {
      queued = true;
      return;
    }
  reading = true;
  read (this, [this, serial = generation] (const PanelModes &state, const SetRate &) {
    reading = false;
    if (serial != generation)
      return;
    if (!state.matches (original) || !status->isHidden ())
      render (state);
    if (std::exchange (queued, false))
      refresh ();
  });
}

void
DisplayPanel::render (const PanelModes &state, const QString &error)
{
  original = state;
  current->setText (state.current ? translate ("%1 × %2").arg (state.size.width ()).arg (state.size.height ())
                                  : QString ());
  rates->clear ();
  for (int rate : state.modes.keys ())
    rates->addItem (rate_text (rate), rate);
  rates->setCurrentIndex (rates->findData (state.current));
  rates->setVisible (state.current != 0);
  rates->setEnabled (state.modes.size () > 1);
  apply->setVisible (state.modes.size () > 1);
  apply->setEnabled (false);
  keep->hide ();
  undo->hide ();
  show_status (error, true);
  setVisible (state.current || !error.isEmpty ());
}

void
DisplayPanel::try_rate ()
{
  const int rate = rates->currentData ().toInt ();
  if (active () || !isVisible () || !original.modes.contains (rate) || rate == original.current)
    return;
  stage = Checking;
  ++generation;
  queued = false;
  cancelled = false;
  rates->setEnabled (false);
  apply->setEnabled (false);
  show_status ({});
  trial = original;
  trial.current = rate;
  read (this, [this] (const PanelModes &fresh, const SetRate &set) {
    if (cancelled)
      return finish (fresh);
    if (!set || !original.matches (fresh))
      return finish (fresh, translate ("The display changed. Choose a refresh rate again."));
    stage = Applying;
    deadline.start ();
    set (trial.current, [this, serial = generation] (bool ok) {
      if (serial == generation && stage == Applying)
        verify (ok, true);
    });
  });
}

void
DisplayPanel::verify (bool accepted, bool retry)
{
  read (this, [this, serial = generation, accepted, retry] (const PanelModes &state, const SetRate &) {
    if (serial != generation || stage != Applying)
      return;
    if (accepted && retry && (!state.current || state.same_mode (original)))
      return QTimer::singleShot (250, this, [this, serial] {
        if (serial == generation && stage == Applying)
          verify (true, false);
      });
    if (state.same_mode (original))
      return finish (state, translate ("The desktop did not apply this refresh rate."));
    if (!accepted || cancelled || !state.matches (trial))
      return restore (true);
    stage = Preview;
    current->setText (rate_text (trial.current));
    rates->hide ();
    apply->hide ();
    keep->show ();
    undo->show ();
    undo->setEnabled (true);
    keep->setEnabled (true);
    undo->setFocus ();
    countdown ();
    tick.start (1000);
    emit reveal (undo);
  });
}

void
DisplayPanel::countdown ()
{
  const int seconds = qMax (1, (deadline.remainingTime () + 999) / 1000);
  show_status (translate ("Returning to %1 in %2 s.").arg (rate_text (original.current)).arg (seconds));
}

void
DisplayPanel::revert ()
{
  cancelled = true;
  if (stage == Preview)
    restore (true);
}

void
DisplayPanel::restore (bool retry)
{
  stage = Restoring;
  deadline.stop ();
  tick.stop ();
  keep->setEnabled (false);
  undo->setEnabled (false);
  show_status (translate ("Restoring %1…").arg (rate_text (original.current)));
  // Never replay a saved desktop layout over a hotplug or an external change.
  read (this, [this, retry] (const PanelModes &fresh, const SetRate &set) {
    if (original.same_mode (fresh))
      return finish (fresh);
    if (!fresh.current && retry)
      return QTimer::singleShot (400, this, [this] { restore (false); });
    if (!set || !fresh.same_mode (trial)
        || fresh.modes.value (original.current) != original.modes.value (original.current))
      return finish (fresh, fresh.current ? translate ("The display changed. Its new settings were left alone.")
                                          : restore_error ());
    set (original.current, [this] (bool) {
      read (this, [this] (const PanelModes &state, const SetRate &) {
        finish (state, state.same_mode (original) ? QString () : restore_error ());
      });
    });
  });
}

void
DisplayPanel::finish (const PanelModes &state, const QString &error)
{
  deadline.stop ();
  tick.stop ();
  stage = Idle;
  render (state, error);
  emit settled ();
}

void
DisplayPanel::hideEvent (QHideEvent *event)
{
  revert ();
  SettingsPanel::hideEvent (event);
}
