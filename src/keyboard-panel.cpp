// SPDX-License-Identifier: GPL-3.0-or-later
#include "keyboard-panel.h"
#include "bus.h"
#include "i18n.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDBusReply>
#include <QDBusVariant>
#include <QFile>
#include <QLabel>
#include <QSocketNotifier>
#include <QTimer>
#include <QVBoxLayout>

namespace
{
constexpr auto login = "org.freedesktop.login1";
constexpr auto session = "/org/freedesktop/login1/session/auto";
constexpr auto session_interface = "org.freedesktop.login1.Session";
} // namespace

KeyboardPanel::KeyboardPanel (const QString &sysfs_root)
  : SettingsPanel (translate ("Keyboard"), "keyboardInfo"), root (sysfs_root)
{
  setObjectName ("keyboardPanel");
  hide ();
  auto *line = new QHBoxLayout;
  label = detail_label (translate ("Backlight"));
  levels = new QComboBox;
  levels->setObjectName ("keyboardBacklight");
  levels->setAccessibleName (label->text ());
  label->setBuddy (levels);
  line->addWidget (label, 1);
  line->addWidget (levels);
  body->addLayout (line);
  fn_lock = new QCheckBox (translate ("Fn Lock"));
  fn_lock->setObjectName ("fnLock");
  header->addWidget (fn_lock);
  setTabOrder (fn_lock, levels);
  connect (levels, &QComboBox::activated, this, [this] (int level) {
    change (KeyboardControl::Backlight, level);
  });
  connect (fn_lock, &QCheckBox::clicked, this, [this] (bool checked) {
    change (KeyboardControl::FnLock, checked ? 1 : 0);
  });
}

void
KeyboardPanel::refresh ()
{
  if (writing || checking)
    return;
  observe ();
  if (!light.available () && !lock.available ())
    return;
  checking = true;
  auto request = QDBusMessage::createMethodCall (login, session, properties_interface, "Get");
  request << session_interface << "Active";
  send_call (this, request, [this] (const QDBusMessage &reply) {
    checking = false;
    const auto value = QDBusReply<QDBusVariant> (reply).value ().variant ();
    active = value.typeId () == QMetaType::Bool && value.toBool ();
    show_status (active ? QString () : translate ("Changes require an active local logind session."));
    render ();
  });
}

void
KeyboardPanel::observe ()
{
  light = read_led (root, KeyboardControl::Backlight);
  lock = read_led (root, KeyboardControl::FnLock);
  watch (light_event, light);
  watch (lock_event, lock);
  render ();
}

void
KeyboardPanel::watch (QFile *&file, const KeyboardLed &led)
{
  const auto path = led.directory + "/brightness_hw_changed";
  if (file && file->fileName () == path)
    return;
  if (file)
    file->deleteLater ();
  file = nullptr;
  if (!led.available () || !QFile::exists (path))
    return;
  auto *event = new QFile (path, this);
  if (!event->open (QIODevice::ReadOnly | QIODevice::Unbuffered))
    {
      delete event;
      return;
    }
  // Linux signals hotkeys with POLLPRI. The first read may return ENODATA.
  file = event;
  event->read (16);
  auto *notifier = new QSocketNotifier (event->handle (), QSocketNotifier::Exception, event);
  connect (notifier, &QSocketNotifier::activated, this, [this, event, notifier] {
    if (!event->seek (0) || event->read (16).isEmpty ())
      notifier->setEnabled (false);
    if (!writing)
      observe ();
  });
}

void
KeyboardPanel::render ()
{
  label->setVisible (light.available ());
  levels->setVisible (light.available ());
  if (light.available () && levels->count () != light.maximum + 1)
    {
      levels->clear ();
      levels->addItem (translate ("Off"));
      if (light.maximum == 2)
        levels->addItems ({ translate ("Low"), translate ("High") });
      else
        levels->addItem (translate ("On"));
    }
  levels->setCurrentIndex (light.level);
  fn_lock->setVisible (lock.available ());
  fn_lock->setChecked (lock.level == 1);
  levels->setEnabled (active && !writing && light.available ());
  fn_lock->setEnabled (active && !writing && lock.available ());
  setVisible (light.available () || lock.available ());
}

void
KeyboardPanel::change (KeyboardControl control, int value)
{
  if (writing || !active || !isVisible ())
    return;
  const auto before = control == KeyboardControl::Backlight ? light : lock;
  if (!before.available () || value < 0 || value > before.maximum || before.level == value)
    return render ();
  const auto fresh = read_led (root, control);
  if (fresh.directory != before.directory || fresh.maximum != before.maximum
      || fresh.level != before.level)
    {
      observe ();
      return show_status (translate ("The keyboard setting changed. Check it and try again."), true);
    }

  writing = true;
  levels->setEnabled (false);
  fn_lock->setEnabled (false);
  show_status ({});
  // logind checks the foreground session and device seat. No path comes from the UI.
  auto request = QDBusMessage::createMethodCall (login, session, session_interface, "SetBrightness");
  request << "leds" << led_name (control) << uint (value);
  send_call (this, request, [this, control, before, value] (const QDBusMessage &reply) {
    const auto error = reply.type () == QDBusMessage::ErrorMessage ? request_error (reply) : QString ();
    verify (control, before, value, error, true);
  });
}

void
KeyboardPanel::verify (KeyboardControl control, const KeyboardLed &before, int value,
                       const QString &error, bool retry)
{
  const auto result = read_led (root, control);
  const bool same = result.directory == before.directory && result.maximum == before.maximum;
  if (error.isEmpty () && same && result.level != value && retry)
    return QTimer::singleShot (150, this, [this, control, before, value] {
      verify (control, before, value, {}, false);
    });
  writing = false;
  observe ();
  if (!error.isEmpty ())
    show_status (error, true);
  else if (!same || result.level != value)
    show_status (translate ("The keyboard did not confirm the change."), true);
}
