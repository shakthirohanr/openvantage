// SPDX-License-Identifier: GPL-3.0-or-later
#include "advanced-dialog.h"
#include "i18n.h"
#include "window.h"

#include <QDialogButtonBox>
#include <QGroupBox>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QSpinBox>
#include <QVBoxLayout>

AdvancedDialog::AdvancedDialog (QWidget *parent) : QDialog (parent)
{
  setWindowTitle (translate ("Advanced power settings"));
  setMinimumWidth (440);
  auto *layout = new QVBoxLayout (this);
  layout->setSpacing (14);
  auto *firmware = new QGroupBox (translate ("Lenovo firmware"));
  auto *modes = new QVBoxLayout (firmware);
  mode_label = new QLabel;
  mode_label->setTextFormat (Qt::PlainText);
  modes->addWidget (mode_label);
  auto *actions = new QHBoxLayout;
  custom = new QPushButton (translate ("Switch to Custom"));
  max_power = new QPushButton (translate ("Switch to Max Power"));
  custom->setObjectName ("custom");
  max_power->setObjectName ("maxPower");
  custom->hide ();
  max_power->hide ();
  actions->addWidget (custom);
  actions->addWidget (max_power);
  modes->addLayout (actions);
  auto *hint = new QLabel (translate ("Use Fn+Q to leave Custom or Max Power if your desktop profile and firmware mode differ."));
  hint->setWordWrap (true);
  modes->addWidget (hint);
  layout->addWidget (firmware);

  auto *thermal = new QGroupBox (translate ("CPU temperature limit"));
  auto *settings = new QVBoxLayout (thermal);
  temperature_label = new QLabel;
  temperature_label->setWordWrap (true);
  settings->addWidget (temperature_label);
  auto *row = new QHBoxLayout;
  limit = new QSpinBox;
  limit->setAccessibleName (translate ("New temperature limit"));
  limit->setSuffix (" °C");
  apply = new QPushButton (translate ("Apply limit…"));
  restore = new QPushButton (translate ("Restore default…"));
  apply->setObjectName ("applyLimit");
  restore->setObjectName ("restore");
  limit->hide ();
  apply->hide ();
  restore->hide ();
  row->addWidget (limit);
  row->addWidget (apply);
  row->addWidget (restore);
  row->addStretch ();
  settings->addLayout (row);
  auto *warning = new QLabel (translate ("Changes require Custom mode and may reset after a mode change or restart."));
  warning->setWordWrap (true);
  settings->addWidget (warning);
  layout->addWidget (thermal);
  feedback = new QLabel;
  feedback->setObjectName ("firmwareInfo");
  feedback->setTextFormat (Qt::PlainText);
  feedback->setWordWrap (true);
  layout->addWidget (feedback);
  auto *buttons = new QDialogButtonBox (QDialogButtonBox::Close);
  reload = buttons->addButton (translate ("Refresh"), QDialogButtonBox::ActionRole);
  layout->addWidget (buttons);

  connect (buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
  connect (reload, &QPushButton::clicked, this, &AdvancedDialog::refresh);
  connect (custom, &QPushButton::clicked, this, [this] { change ("custom"); });
  connect (max_power, &QPushButton::clicked, this, [this] { change ("max-power"); });
  connect (apply, &QPushButton::clicked, this, [this] { apply_limit (limit->value ()); });
  connect (restore, &QPushButton::clicked, this, [this] { apply_limit (state.default_limit); });
  for (auto *button : findChildren<QPushButton *> ())
    button->setAutoDefault (false);
  refresh ();
}

void
AdvancedDialog::set_busy ()
{
  busy = true;
  for (auto *button : { custom, max_power, apply, restore, reload })
    button->setEnabled (false);
  limit->setEnabled (false);
}

void
AdvancedDialog::refresh ()
{
  if (busy)
    return;
  set_busy ();
  feedback->setText (translate ("Reading firmware settings…"));
  feedback->show ();
  read_advanced (this, [this] (const FirmwareResult &result) { display (result); });
}

void
AdvancedDialog::display (const FirmwareResult &result)
{
  state = result.state;
  busy = false;
  reload->setEnabled (true);
  mode_label->setText (state.profile.isEmpty ()
    ? translate ("No supported Lenovo firmware profile was found.")
    : translate ("Current mode: %1").arg (choice_label (state.profile)));
  custom->setVisible (state.allows_mode ("custom") && state.profile != "custom");
  custom->setEnabled (result.connected);
  max_power->setVisible (state.allows_mode ("max-power") && state.profile != "max-power");
  max_power->setEnabled (result.connected);
  QString range = state.limit < 0 ? translate ("No CPU temperature limit was found.")
                                 : translate ("Current limit: %1 °C").arg (state.limit);
  if (state.minimum > 0 && state.maximum >= state.minimum)
    range += translate ("   Range: %1–%2 °C").arg (state.minimum).arg (state.maximum);
  if (state.step > 0)
    range += translate ("   Step: %1 °C").arg (state.step);
  temperature_label->setText (range);
  const bool editable = result.connected && state.allows_limit (state.limit);
  limit->setVisible (editable);
  apply->setVisible (editable);
  restore->setVisible (editable && state.allows_limit (state.default_limit));
  if (editable)
    {
      limit->setRange (state.minimum, state.maximum);
      limit->setSingleStep (state.step);
      limit->setValue (state.limit);
      limit->setEnabled (true);
      apply->setEnabled (true);
      restore->setEnabled (true);
    }
  feedback->setText (result.error);
  feedback->setVisible (!result.error.isEmpty ());
  adjustSize ();
}

void
AdvancedDialog::apply_limit (int value)
{
  if (!state.allows_limit (value))
    {
      feedback->setText (translate ("Choose a value that follows the driver's step size."));
      feedback->show ();
      return;
    }
  if (QMessageBox::question (this, translate ("Confirm temperature limit"),
                              translate ("Set the CPU temperature limit to %1 °C?").arg (value),
                              QMessageBox::Yes | QMessageBox::No, QMessageBox::No)
      == QMessageBox::Yes)
    change ({}, value);
}

void
AdvancedDialog::change (const QString &mode, int degrees)
{
  if (busy)
    return;
  set_busy ();
  feedback->setText (translate ("Waiting for authorization and verification…"));
  feedback->show ();
  change_firmware (this, mode, degrees, [this] (const FirmwareResult &result) {
    display (result);
    if (result.error.isEmpty ())
      {
        feedback->setText (translate ("Setting verified."));
        feedback->show ();
      }
  });
}
