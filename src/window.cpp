// SPDX-License-Identifier: GPL-3.0-or-later
#include "window.h"
#include "advanced-dialog.h"
#include "i18n.h"

#include <QApplication>
#include <QCloseEvent>
#include <QComboBox>
#include <QDBusConnection>
#include <QFrame>
#include <QGridLayout>
#include <QLabel>
#include <QPushButton>
#include <QRadioButton>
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

QLabel *
heading (const QString &text, double scale)
{
  auto *label = new QLabel (text);
  auto font = label->font ();
  font.setBold (true);
  if (font.pointSizeF () > 0)
    font.setPointSizeF (font.pointSizeF () * scale);
  label->setFont (font);
  return label;
}

class Panel : public QFrame
{
public:
  Panel (PowerSource &control, bool battery)
    : source (control), charging (battery)
  {
    setAutoFillBackground (true);
    setBackgroundRole (QPalette::Base);
    auto *layout = new QVBoxLayout (this);
    layout->setContentsMargins (18, 16, 18, 16);
    layout->setSpacing (12);
    auto *row = new QHBoxLayout;
    row->addWidget (heading (battery ? translate ("Charging") : translate ("Power profile"), 1.1));
    row->addStretch ();
    row->addWidget (identifier);
    row->addWidget (selector);
    selector->setObjectName ("battery");
    selector->setAccessibleName (translate ("Battery"));
    selector->setPlaceholderText (translate ("Select a battery"));
    selector->hide ();
    layout->addLayout (row);
    layout->addLayout (buttons);
    info->setObjectName (battery ? "chargeInfo" : "profileInfo");
    info->setTextFormat (Qt::PlainText);
    info->setWordWrap (true);
    info->setText (translate ("Reading settings…"));
    layout->addWidget (info);

    connect (selector, &QComboBox::activated, this, [this] {
      feedback.clear ();
      render ();
    });
    connect (&source, &PowerSource::updated, this, [this] {
      feedback.clear ();
      render ();
    });
    connect (&source, &PowerSource::finished, this, [this] (bool, const QString &text) {
      feedback = text;
      render ();
    });
  }

private:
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
    identifier->setText (ids.size () == 1 ? ids.first () : QString ());
    const auto *setting = state.find (selector->currentText ());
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
        int i = 0;
        for (const auto &token : choices)
          {
            auto *button = new QRadioButton (choice_label (token));
            button->setObjectName ((charging ? "charge-" : "profile-") + token);
            buttons->addWidget (button, i / 3, i % 3);
            connect (button, &QRadioButton::clicked, this, [this, token] {
              source.change (token, selector->currentText ());
            });
            ++i;
          }
      }
    for (int i = 0; setting && i < buttons->count (); ++i)
      {
        auto *button = static_cast<QRadioButton *> (buttons->itemAt (i)->widget ());
        button->setAutoExclusive (false);
        button->setChecked (tokens.at (i) == setting->current);
        button->setAutoExclusive (true);
        button->setEnabled (!source.pending () && !state.incomplete && setting->writable);
      }

    QString text;
    if (source.pending ())
      text = translate ("Applying and checking the new setting…");
    else if (!feedback.isEmpty ())
      text = feedback;
    else if (state.incomplete || !state.readable ())
      text = charging ? translate ("Battery information is unavailable. Check UPower.")
                      : translate ("No power profile service is available.");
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
    info->setText (text);
  }

  PowerSource &source;
  const bool charging;
  QComboBox *selector = new QComboBox;
  QLabel *identifier = new QLabel;
  QLabel *info = new QLabel;
  QGridLayout *buttons = new QGridLayout;
  QStringList tokens;
  QStringList known_ids;
  QString feedback;
};
} // namespace

PowerWindow::PowerWindow (bool use_tray)
{
  setWindowTitle ("OpenVantage");
  setWindowIcon (QApplication::windowIcon ());
  auto *layout = new QVBoxLayout (this);
  layout->setContentsMargins (20, 20, 20, 20);
  layout->setSpacing (14);
  auto *header = new QHBoxLayout;
  auto *icon = new QLabel;
  icon->setPixmap (windowIcon ().pixmap (36, 36));
  header->addWidget (icon);
  header->addSpacing (4);
  header->addWidget (heading (translate ("Power settings"), 1.4));
  header->addStretch ();
  auto *reload = new QPushButton (translate ("&Refresh"));
  reload->setObjectName ("refresh");
  reload->setShortcut (QKeySequence::Refresh);
  connect (reload, &QPushButton::clicked, this, &PowerWindow::refresh);
  header->addWidget (reload);
  layout->addLayout (header);
  layout->addWidget (new Panel (charging, true));
  layout->addWidget (new Panel (profile, false));
  auto *footer = new QHBoxLayout;
  auto *advanced = new QPushButton (translate ("&Advanced…"));
  advanced->setObjectName ("advanced");
  auto *summary = new QLabel;
  summary->setTextFormat (Qt::PlainText);
  summary->setWordWrap (true);
  auto show_firmware = [summary] {
    const auto state = discover_firmware ("/sys");
    QStringList values;
    if (!state.profile.isEmpty ())
      values << translate ("Firmware: %1").arg (choice_label (state.profile));
    if (state.limit >= 0)
      values << translate ("CPU limit: %1 °C").arg (state.limit);
    summary->setText (values.join ("  ·  "));
  };
  connect (&profile, &PowerSource::updated, this, show_firmware);
  footer->addWidget (summary, 1);
  footer->addWidget (advanced);
  layout->addLayout (footer);
  connect (advanced, &QPushButton::clicked, this, [this, show_firmware] {
    auto *dialog = new AdvancedDialog (this);
    dialog->setAttribute (Qt::WA_DeleteOnClose);
    connect (&profile, &PowerSource::updated, dialog, &AdvancedDialog::refresh);
    connect (dialog, &QDialog::finished, this, show_firmware);
    dialog->open ();
  });
  setMinimumWidth (440);

  QDBusConnection::systemBus ().connect (
    "org.freedesktop.login1", "/org/freedesktop/login1",
    "org.freedesktop.login1.Manager", "PrepareForSleep", this, SLOT (resume (bool)));
  if (use_tray && QSystemTrayIcon::isSystemTrayAvailable ())
    create_tray ();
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
  if (!sleeping)
    refresh ();
}

void
PowerWindow::refresh ()
{
  charging.refresh ();
  profile.refresh ();
}

void
PowerWindow::show_window ()
{
  showNormal ();
  raise ();
  activateWindow ();
  refresh ();
}

void
PowerWindow::closeEvent (QCloseEvent *event)
{
  if (tray && tray->isVisible () && QSystemTrayIcon::isSystemTrayAvailable ())
    {
      event->ignore ();
      hide ();
    }
  else
    QWidget::closeEvent (event);
}
