// SPDX-License-Identifier: GPL-3.0-or-later
#include "window.h"
#include "display-panel.h"
#include "firmware-panel.h"
#include "keyboard-panel.h"
#include "i18n.h"

#include <QApplication>
#include <QCloseEvent>
#include <QComboBox>
#include <QDBusConnection>
#include <QLabel>
#include <QPushButton>
#include <QRadioButton>
#include <QScreen>
#include <QScrollArea>
#include <QStyle>
#include <QSystemTrayIcon>
#include <QVBoxLayout>

QString
choice_label (const QString &value)
{
  if (value == "long-life") return translate ("Long Life");
  if (value == "standard") return translate ("Standard");
  if (value == "fast") return translate ("Fast");
  if (value == "power-saver") return translate ("Power Saver");
  if (value == "balanced") return translate ("Balanced");
  if (value == "performance") return translate ("Performance");
  if (value == "custom") return translate ("Custom");
  if (value == "max-power") return translate ("Max Power");
  if (value == "low-power") return translate ("Low Power");
  if (value == "unknown") return translate ("Unknown");
  return value;
}

namespace
{
QString
health_text (const BatteryHealth &health)
{
  QStringList condition, energy;
  if (health.capacity > 0)
    condition << translate ("Health %L1%").arg (health.capacity, 0, 'f', 1);
  if (health.cycles >= 0)
    condition << translate ("Cycles %L1").arg (health.cycles);
  if (health.full_wh > 0)
    energy << translate ("%L1 Wh full").arg (health.full_wh, 0, 'g', 4);
  if (health.design_wh > 0)
    energy << translate ("%L1 Wh design").arg (health.design_wh, 0, 'g', 4);
  return (condition.join (" · ") + '\n' + energy.join (" · ")).trimmed ();
}

QString
description (const QString &value)
{
  if (value == "long-life") return translate ("Prioritizes battery longevity.");
  if (value == "standard") return translate ("Charges at the standard rate.");
  if (value == "fast") return translate ("Prioritizes charging speed.");
  if (value == "power-saver") return translate ("Reduces energy use.");
  if (value == "balanced") return translate ("Balances performance and energy use.");
  if (value == "performance") return translate ("Prioritizes system performance.");
  return translate ("Current setting: %1").arg (choice_label (value));
}
} // namespace

QLabel *
heading (const QString &text, double scale)
{
  auto *label = new QLabel (text);
  label->setWordWrap (true);
  auto font = label->font ();
  font.setBold (true);
  if (font.pointSizeF () > 0)
    font.setPointSizeF (font.pointSizeF () * scale);
  label->setFont (font);
  return label;
}

QLabel *
detail_label (const QString &text)
{
  auto *label = new QLabel;
  label->setTextFormat (Qt::PlainText);
  label->setWordWrap (true);
  label->setText (text);
  return label;
}

SettingsPanel::SettingsPanel (const QString &title, const QString &status_name)
{
  setAutoFillBackground (true);
  setBackgroundRole (QPalette::Base);
  setForegroundRole (QPalette::Text);
  auto *layout = new QVBoxLayout (this);
  layout->setContentsMargins (18, 14, 18, 14);
  layout->setSpacing (10);
  header = new QHBoxLayout;
  header->addWidget (heading (title), 1);
  layout->addLayout (header);
  body = new QVBoxLayout;
  layout->addLayout (body);

  auto *message = new QHBoxLayout;
  warning_icon = new QLabel;
  warning_icon->setAccessibleName (translate ("Warning"));
  warning_icon->setPixmap (style ()->standardIcon (QStyle::SP_MessageBoxWarning)
                             .pixmap (fontMetrics ().height ()));
  warning_icon->hide ();
  message->addWidget (warning_icon, 0, Qt::AlignTop);
  status = detail_label ();
  status->setObjectName (status_name);
  status->hide ();
  message->addWidget (status, 1);
  layout->addLayout (message);
}

void
SettingsPanel::show_status (const QString &text, bool warning)
{
  warning_icon->setVisible (warning && !text.isEmpty ());
  status->setText (text);
  status->setVisible (!text.isEmpty ());
}

namespace
{
class Panel : public SettingsPanel
{
public:
  Panel (PowerSource &control, bool battery)
    : SettingsPanel (battery ? translate ("Battery") : translate ("Power profile"),
                     battery ? "chargeInfo" : "profileInfo"),
      source (control), charging (battery)
  {
    // Arrange the choices for the available width, even with large system fonts.
    setSizePolicy (QSizePolicy::Ignored, QSizePolicy::Preferred);
    header->addWidget (identifier);
    header->addWidget (selector);
    selector->setObjectName ("battery");
    selector->setAccessibleName (translate ("Battery"));
    selector->setPlaceholderText (translate ("Select a battery"));
    selector->hide ();
    body->addLayout (buttons);
    if (charging)
      {
        health = detail_label ();
        health->setObjectName ("batteryHealth");
        health->hide ();
        body->addWidget (health);
      }
    show_status (translate ("Reading settings…"));

    connect (selector, &QComboBox::activated, this, [this] {
      clear_feedback ();
      render ();
    });
    connect (&source, &PowerSource::updated, this, [this] {
      // A tray failure must survive the automatic refresh when the window opens.
      if (source.pending ())
        clear_feedback ();
      render ();
    });
    connect (&source, &PowerSource::finished, this, [this] (bool ok, const QString &text) {
      feedback = ok ? QString () : text;
      render ();
    });
  }

  void clear_feedback ()
  {
    feedback.clear ();
  }

private:
  void resizeEvent (QResizeEvent *event) override
  {
    SettingsPanel::resizeEvent (event);
    arrange_choices ();
  }

  void arrange_choices ()
  {
    const auto margins = layout ()->contentsMargins ();
    int needed = margins.left () + margins.right ();
    for (int i = 0; i < buttons->count (); ++i)
      needed += buttons->itemAt (i)->widget ()->sizeHint ().width () + (i ? buttons->spacing () : 0);
    buttons->setDirection (needed > width () || buttons->count () > 3
                             ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight);
  }

  void render ()
  {
    const auto &state = source.state ();
    QStringList ids;
    if (charging)
      for (const auto &setting : state.settings)
        ids << setting.id;

    if (ids != known_ids)
      {
        const QString previous = known_ids.size () > 1 ? selector->currentText () : QString ();
        known_ids = ids;
        selector->clear ();
        selector->addItems (ids);
        selector->setCurrentIndex (ids.size () == 1 ? 0 : ids.indexOf (previous));
      }
    selector->setVisible (ids.size () > 1);
    selector->setEnabled (!source.pending ());
    identifier->setVisible (ids.size () == 1);
    identifier->setText (ids.size () == 1 ? ids.first () : QString ());
    const auto *setting = state.find (selector->currentText ());
    if (health)
      {
        health->setText (setting && !state.incomplete ? health_text (setting->health) : QString ());
        health->setVisible (!health->text ().isEmpty ());
      }
    const auto choices = setting ? setting->choices : QStringList {};
    if (choices != tokens)
      {
        tokens = choices;
        while (auto *item = buttons->takeAt (0))
          {
            item->widget ()->hide ();
            item->widget ()->deleteLater ();
            delete item;
          }
        // The services can reply in either order. Keep each group immediately
        // after its selector in the focus chain, even when the selector is hidden.
        QWidget *previous = selector;
        for (const auto &token : choices)
          {
            auto *button = new QRadioButton (choice_label (token));
            button->setObjectName ((charging ? "charge-" : "profile-") + token);
            buttons->addWidget (button, 1);
            setTabOrder (previous, button);
            previous = button;
            connect (button, &QRadioButton::clicked, this, [this, token] {
              source.change (token, selector->currentText ());
            });
          }
        arrange_choices ();
      }
    for (int i = 0; setting && i < buttons->count (); ++i)
      {
        auto *button = static_cast<QRadioButton *> (buttons->itemAt (i)->widget ());
        button->setAutoExclusive (false);
        button->setChecked (tokens.at (i) == setting->current);
        button->setAutoExclusive (true);
        const bool tab_stop = button->isChecked () || (i == 0 && !tokens.contains (setting->current));
        button->setFocusPolicy (tab_stop ? Qt::StrongFocus : Qt::ClickFocus);
        button->setEnabled (!source.pending () && !state.incomplete && setting->writable);
      }

    QString text;
    if (source.pending ())
      text = translate ("Applying and checking the new setting…");
    else if (state.incomplete || !state.readable ())
      text = charging ? translate ("Battery information is unavailable. Check UPower.")
                      : translate ("No power profile service is available.");
    else if (!feedback.isEmpty ())
      text = feedback;
    else if (ids.size () > 1 && !setting)
      text = translate ("Select a battery before changing how it charges.");
    else if (!setting || setting->availability == Availability::Unsupported)
      text = translate ("This device does not offer charging modes.");
    else if (setting->availability == Availability::Unavailable)
      text = translate ("Charging information is unavailable.");
    else if (!setting->writable)
      text = translate ("%1 (read-only)").arg (choice_label (setting->current));
    else
      text = description (setting->current);
    if (!state.degraded.isEmpty ())
      text += "\n" + translate ("Performance limited: %1").arg (state.degraded);
    show_status (text, !feedback.isEmpty () || !state.degraded.isEmpty ());
  }

  PowerSource &source;
  const bool charging;
  QComboBox *selector = new QComboBox;
  QLabel *identifier = new QLabel;
  QLabel *health = nullptr;
  QBoxLayout *buttons = new QBoxLayout (QBoxLayout::LeftToRight);
  QStringList tokens;
  QStringList known_ids;
  QString feedback;
};
} // namespace

PowerWindow::PowerWindow (bool use_tray, ReadDisplay read_screen)
{
  setWindowTitle ("OpenVantage");
  setWindowIcon (QApplication::windowIcon ());
  auto *layout = new QVBoxLayout (this);
  layout->setContentsMargins (18, 16, 18, 16);
  layout->setSpacing (12);
  auto *header = new QHBoxLayout;
  header->addWidget (heading (translate ("Laptop settings"), 1.4));
  header->addStretch ();
  auto *reload = new QPushButton (translate ("&Refresh"));
  reload->setObjectName ("refresh");
  reload->setShortcut (QKeySequence::Refresh);
  header->addWidget (reload);
  layout->addLayout (header);

  settings = new QScrollArea;
  settings->setFrameShape (QFrame::NoFrame);
  settings->setWidgetResizable (true);
  settings->setFocusPolicy (Qt::NoFocus);
  settings->setBackgroundRole (QPalette::Window);
  auto *contents = new QWidget;
  auto *panels = new QVBoxLayout (contents);
  panels->setContentsMargins (0, 0, 0, 0);
  panels->setSpacing (12);
  auto *battery = new Panel (charging, true);
  auto *profiles = new Panel (profile, false);
  firmware = new FirmwarePanel;
  display = new DisplayPanel (std::move (read_screen));
  keyboard = new KeyboardPanel;
  panels->addWidget (battery);
  panels->addWidget (profiles);
  panels->addWidget (firmware);
  panels->addWidget (display);
  panels->addWidget (keyboard);
  panels->addStretch ();
  settings->setWidget (contents);
  contents->installEventFilter (this);
  layout->addWidget (settings);

  const auto reveal = [this] (QWidget *target) {
    if (target->isVisible ())
      settings->ensureWidgetVisible (target, 0, 12);
  };
  connect (firmware, &FirmwarePanel::reveal, this, reveal, Qt::QueuedConnection);
  connect (display, &DisplayPanel::reveal, this, reveal, Qt::QueuedConnection);
  connect (display, &DisplayPanel::settled, this, [this] {
    if (quitting)
      QApplication::quit ();
  });
  connect (reload, &QPushButton::clicked, this, [this, battery, profiles] {
    battery->clear_feedback ();
    profiles->clear_feedback ();
    firmware->clear_feedback ();
    refresh ();
  });
  connect (&profile, &PowerSource::updated, this, [this, previous = QString ()] () mutable {
    const auto *setting = profile.state ().find ({});
    const auto current = setting ? setting->current : QString ();
    firmware->setEnabled (!profile.pending ());
    if (profile.pending () || current != previous)
      firmware->cancel_review ();
    previous = current;
    if (!profile.pending () && isVisible ())
      firmware->refresh ();
  });
  setMinimumWidth (400);
  resize (qMax (480, fontMetrics ().averageCharWidth () * 54), 400);

  QDBusConnection::systemBus ().connect (
    "org.freedesktop.login1", "/org/freedesktop/login1",
    "org.freedesktop.login1.Manager", "PrepareForSleep", this, SLOT (resume (bool)));
  if (use_tray && QSystemTrayIcon::isSystemTrayAvailable ())
    create_tray ();
}

bool
PowerWindow::eventFilter (QObject *object, QEvent *event)
{
  // Fit the panels until the user chooses a height. Small screens scroll instead.
  if (event->type () == QEvent::LayoutRequest && object == settings->widget ()
      && isVisible () && !isMaximized () && !isFullScreen ()
      && (!fitted_height || height () == fitted_height))
    {
      const int content = settings->widget ()->heightForWidth (settings->width ());
      const int surroundings = height () - settings->viewport ()->height ();
      const int space_below = screen ()->availableGeometry ().bottom () - frameGeometry ().bottom ();
      const int available = height () + qMax (0, space_below);
      fitted_height = qBound (minimumSizeHint ().height (), content + surroundings, available);
      resize (width (), fitted_height);
    }
  return QWidget::eventFilter (object, event);
}

void
PowerWindow::start ()
{
  if (!tray)
    show ();
  refresh ();
}

void
PowerWindow::resume (bool sleeping)
{
  if (sleeping)
    {
      firmware->cancel_review ();
      display->revert ();
    }
  else
    refresh ();
}

void
PowerWindow::refresh ()
{
  firmware->cancel_review ();
  charging.refresh ();
  profile.refresh ();
  if (isVisible ())
    {
      display->refresh ();
      keyboard->refresh ();
    }
}

void
PowerWindow::show_window ()
{
  if (tray)
    tray->setToolTip ("OpenVantage");
  showNormal ();
  raise ();
  activateWindow ();
  refresh ();
}

void
PowerWindow::hideEvent (QHideEvent *event)
{
  firmware->cancel_review ();
  QWidget::hideEvent (event);
}

void
PowerWindow::quit ()
{
  if (!display->active ())
    return QApplication::quit ();
  quitting = true;
  display->revert ();
}

void
PowerWindow::closeEvent (QCloseEvent *event)
{
  if (tray && tray->isVisible () && QSystemTrayIcon::isSystemTrayAvailable ())
    {
      event->ignore ();
      hide ();
    }
  else if (display->active ())
    {
      event->ignore ();
      quit ();
    }
  else
    QWidget::closeEvent (event);
}
