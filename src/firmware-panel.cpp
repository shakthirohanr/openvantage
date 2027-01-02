// SPDX-License-Identifier: GPL-3.0-or-later
#include "firmware-panel.h"
#include "i18n.h"

#include <KLed>
#include <QColor>
#include <QFormLayout>
#include <QLabel>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QStyle>
#include <QVBoxLayout>

static QColor
mode_color (const QString &profile)
{
  // The Lenovo Gamezone power light uses purple for both advanced modes.
  if (profile == "low-power") return QColorConstants::Svg::dodgerblue;
  if (profile == "balanced") return Qt::white;
  if (profile == "performance") return Qt::red;
  if (profile == "max-power" || profile == "custom") return QColorConstants::Svg::mediumorchid;
  return {};
}

static QFormLayout *
wrapping_row ()
{
  auto *row = new QFormLayout;
  row->setRowWrapPolicy (QFormLayout::WrapLongRows);
  row->setFieldGrowthPolicy (QFormLayout::FieldsStayAtSizeHint);
  row->setFormAlignment (Qt::AlignLeft | Qt::AlignVCenter);
  row->setContentsMargins (0, 0, 0, 0);
  return row;
}

FirmwarePanel::FirmwarePanel () : SettingsPanel (translate ("Lenovo firmware"), "firmwareInfo")
{
  toggle = new QPushButton;
  toggle->setObjectName ("advanced");
  toggle->setCheckable (true);
  header->addWidget (toggle);
  auto *mode_row = new QHBoxLayout;
  mode_led = new KLed (Qt::white, KLed::On, KLed::Sunken, KLed::Circular);
  mode_led->setObjectName ("firmwareLed");
  mode_led->setFixedSize (mode_led->sizeHint ());
  mode_row->addWidget (mode_led, 0, Qt::AlignVCenter);
  summary = detail_label ();
  summary->setObjectName ("firmwareSummary");
  mode_row->addWidget (summary, 1);
  body->addLayout (mode_row);

  controls = new QWidget;
  auto *settings = new QVBoxLayout (controls);
  settings->setContentsMargins (0, 0, 0, 0);
  settings->setSpacing (10);
  auto *modes = wrapping_row ();
  custom = new QPushButton (translate ("Switch to Custom"));
  custom->setToolTip (translate ("Switch to Custom and reapply a saved non-default CPU limit."));
  max_power = new QPushButton (translate ("Switch to Max Power"));
  custom->setObjectName ("custom");
  max_power->setObjectName ("maxPower");
  modes->addRow (custom, max_power);
  settings->addLayout (modes);
  hint = detail_label (translate ("Press Fn+Q to leave this firmware mode."));
  settings->addWidget (hint);

  temperature = new QWidget;
  auto *details = new QVBoxLayout (temperature);
  details->setContentsMargins (0, 0, 0, 0);
  details->setSpacing (settings->spacing ());
  settings->addWidget (temperature);
  auto *divider = new QFrame;
  divider->setFrameShape (QFrame::HLine);
  divider->setFrameShadow (QFrame::Sunken);
  details->addWidget (divider);
  auto *thermal = new QHBoxLayout;
  thermal->addWidget (heading (translate ("CPU temperature limit")), 1);
  current_limit = heading ({});
  current_limit->setObjectName ("currentLimit");
  thermal->addWidget (current_limit);
  details->addLayout (thermal);
  range = detail_label ();
  details->addWidget (range);

  editor = new QWidget;
  auto *row = wrapping_row ();
  editor->setLayout (row);
  limit = new QSpinBox;
  limit->setAccessibleName (translate ("New CPU temperature limit"));
  limit->setSuffix (" °C");
  apply = new QPushButton (translate ("Apply limit"));
  restore = new QPushButton (translate ("Restore default"));
  apply->setObjectName ("applyLimit");
  restore->setObjectName ("restore");
  auto *buttons = new QHBoxLayout;
  buttons->addWidget (apply);
  buttons->addWidget (restore);
  row->addRow (limit, buttons);
  details->addWidget (editor);

  review = new QWidget;
  auto *prompt = new QVBoxLayout (review);
  prompt->setContentsMargins (0, 0, 0, 0);
  question = detail_label ();
  question->setObjectName ("limitQuestion");
  prompt->addWidget (question);
  auto *actions = new QHBoxLayout;
  cancel = new QPushButton (translate ("Cancel"));
  cancel->setObjectName ("cancelLimit");
  cancel->setShortcut (Qt::Key_Escape);
  confirm = new QPushButton;
  confirm->setObjectName ("confirmLimit");
  actions->addStretch ();
  actions->addWidget (cancel);
  actions->addWidget (confirm);
  prompt->addLayout (actions);
  details->addWidget (review);
  review->hide ();
  body->addWidget (controls);

  connect (toggle, &QPushButton::toggled, this, &FirmwarePanel::set_expanded);
  connect (custom, &QPushButton::clicked, this, [this] { change ("custom"); });
  connect (max_power, &QPushButton::clicked, this, [this] { change ("max-power"); });
  connect (limit, &QSpinBox::valueChanged, this, &FirmwarePanel::update_input);
  connect (apply, &QPushButton::clicked, this, [this] { change ({}, limit->value ()); });
  connect (restore, &QPushButton::clicked, this, &FirmwarePanel::review_restore);
  connect (cancel, &QPushButton::clicked, this, [this] {
    cancel_review ();
    limit->setFocus ();
    emit reveal (editor);
  });
  connect (confirm, &QPushButton::clicked, this, [this] { change ({}, proposed); });
  state = discover_firmware ("/sys");
  set_expanded (false);
}

void
FirmwarePanel::set_expanded (bool expanded)
{
  toggle->setIcon (style ()->standardIcon (expanded ? QStyle::SP_ArrowUp : QStyle::SP_ArrowDown));
  toggle->setText (expanded ? translate ("&Hide controls") : translate ("&Show controls"));
  if (expanded)
    return refresh ();
  cancel_review ();
  controls->hide ();
  show_status ({});
  show_summary ();
}

void
FirmwarePanel::show_summary ()
{
  const auto color = mode_color (state.profile);
  mode_led->setVisible (color.isValid ());
  if (color.isValid ())
    {
      mode_led->setColor (color);
      mode_led->setAccessibleName (translate ("Firmware mode: %1").arg (choice_label (state.profile)));
    }
  QStringList values;
  if (!state.profile.isEmpty ())
    values << translate ("Mode: %1").arg (choice_label (state.profile));
  if (!toggle->isChecked () && state.limit_applicable () && state.limit >= 0)
    values << translate ("CPU limit: %1 °C").arg (state.limit);
  summary->setText (values.isEmpty () ? translate ("No supported Lenovo mode was found.")
                                      : values.join ("   ·   "));
}

void
FirmwarePanel::refresh ()
{
  if (reading || changing)
    {
      refresh_pending = true;
      return;
    }
  refresh_pending = false;
  if (!toggle->isChecked ())
    {
      // The basic view can read these values without starting the optional helper.
      const auto current = discover_firmware ("/sys");
      if (current.profile == state.profile && current.limit == state.limit)
        return;
      state = current;
      show_summary ();
      return;
    }

  // Keep the last confirmed view interactive while reading in the background.
  reading = true;
  read_advanced (this, [this] (const FirmwareResult &result) {
    reading = false;
    if (refresh_pending)
      return refresh ();
    // An unchanged read must leave focus, draft edits and feedback alone.
    if (!controls->isHidden () && connected == result.connected
        && (connected || status->text () == result.error)
        && state.capabilities () == result.state.capabilities ())
      return;
    display (result);
  });
}

void
FirmwarePanel::clear_feedback ()
{
  // Explicit Refresh dismisses a failed edit or restore prompt. Leave a
  // valid draft in place until the underlying firmware settings change.
  if (changing || !connected || controls->isHidden () || (status->isHidden () && proposed < 0))
    return;
  if (state.allows_limit (state.limit) && limit->value () != state.limit)
    limit->setValue (state.limit);
  show_status ({});
}

void
FirmwarePanel::display (const FirmwareResult &result, int attempted)
{
  cancel_review ();
  state = result.state;
  connected = result.connected;
  show_summary ();
  if (!toggle->isChecked ())
    return;

  custom->setVisible (state.allows_mode ("custom") && state.profile != "custom");
  custom->setEnabled (connected);
  max_power->setVisible (state.allows_mode ("max-power") && state.profile != "max-power");
  max_power->setEnabled (connected);
  hint->setVisible (state.profile == "custom" || state.profile == "max-power");
  temperature->setVisible (state.limit_applicable ());
  current_limit->setText (state.limit < 0 ? translate ("Unavailable")
                                           : translate ("%1 °C").arg (state.limit));
  QString bounds;
  if (state.minimum > 0 && state.maximum >= state.minimum)
    {
      bounds = translate ("%1–%2 °C").arg (state.minimum).arg (state.maximum);
      if (state.step > 0)
        bounds += translate (" in steps of %1 °C").arg (state.step);
    }
  const bool editable = connected && state.allows_limit (state.limit);
  if (!editable && state.limit >= 0 && connected)
    {
      if (!bounds.isEmpty ())
        bounds += "\n";
      bounds += state.profile != "custom" && state.allows_mode ("custom")
        ? translate ("Switch to Custom to change this limit.")
        : translate ("This limit is read-only.");
    }
  range->setText (bounds);
  range->setVisible (!bounds.isEmpty ());
  editor->setVisible (editable);
  if (editable)
    {
      const QSignalBlocker block (limit);
      limit->setRange (state.minimum, state.maximum);
      limit->setSingleStep (state.step);
      // Keep a failed edit separate from the observed limit shown above it.
      const bool keep_edit = !result.error.isEmpty () && state.allows_limit (attempted);
      limit->setValue (keep_edit ? attempted : state.limit);
      restore->setVisible (state.allows_limit (state.default_limit));
      restore->setEnabled (state.default_limit != state.limit);
      update_input ();
    }
  const bool opening = controls->isHidden ();
  controls->show ();
  if (result.reapplied)
    show_status (translate ("Sent the saved limit of %1 °C to the firmware.").arg (state.limit));
  else
    show_status (result.error, true);
  if (opening)
    emit reveal (result.error.isEmpty () ? controls : status);
}

void
FirmwarePanel::update_input ()
{
  const bool valid = state.allows_limit (limit->value ());
  apply->setText (limit->value () == state.limit ? translate ("Reapply limit")
                                                  : translate ("Apply limit"));
  apply->setEnabled (valid);
  show_status (valid ? QString () : translate ("Choose a value in steps of %1 °C from %2 °C.")
                                      .arg (state.step).arg (state.minimum), !valid);
}

void
FirmwarePanel::review_restore ()
{
  const int value = state.default_limit;
  if (changing || !state.allows_limit (value) || value == state.limit)
    return;
  proposed = value;
  question->setText (translate ("Restore the CPU limit from %1 °C to %2 °C?")
                       .arg (state.limit).arg (value)
                     + "\n" + translate ("Changing modes or restarting can reset the limit."));
  confirm->setText (translate ("Restore %1 °C").arg (value));
  show_status ({});
  custom->setEnabled (false);
  max_power->setEnabled (false);
  editor->hide ();
  review->show ();
  cancel->setFocus ();
  emit reveal (review);
}

void
FirmwarePanel::cancel_review ()
{
  if (proposed < 0)
    return;
  proposed = -1;
  review->hide ();
  editor->show ();
  custom->setEnabled (true);
  max_power->setEnabled (true);
}

void
FirmwarePanel::change (const QString &mode, int degrees)
{
  if (changing || (mode.isEmpty () && !state.allows_limit (degrees)))
    return;
  cancel_review ();
  changing = true;
  // A write validates the displayed state afresh. Discard any earlier read,
  // even if its reply arrives after the write has finished.
  if (reading)
    refresh_pending = true;
  toggle->setEnabled (false);
  controls->setEnabled (false);
  show_status (translate ("Waiting for authorization and verification…"));
  change_firmware (this, mode, degrees, [this, degrees] (const FirmwareResult &result) {
    changing = false;
    toggle->setEnabled (true);
    controls->setEnabled (true);
    display (result, degrees);
    auto *target = editor->isVisible () ? editor : controls;
    emit reveal (result.error.isEmpty () && !result.reapplied ? target : status);
    if (refresh_pending)
      refresh ();
  }, mode.isEmpty () ? state.capabilities () : QVariantMap {});
}
