// SPDX-License-Identifier: GPL-3.0-or-later
#include "display.h"

#ifdef HAVE_KSCREEN
#include "kscreen.h"
#include <KScreen/Config>
#include <KScreen/GetConfigOperation>
#include <KScreen/Mode>
#include <KScreen/Output>
#include <KScreen/SetConfigOperation>
#include <QGuiApplication>
#include <QTimer>

namespace
{
// Let the UI recover if the compositor disappears, even during rollback.
// KScreen owns the operation until it completes. Ignore any late signal.
void
on_result (KScreen::ConfigOperation *operation,
           std::function<void (KScreen::ConfigOperation *)> done)
{
  auto *timeout = new QTimer (operation);
  timeout->setSingleShot (true);
  QObject::connect (timeout, &QTimer::timeout, operation, [done] { done (nullptr); });
  QObject::connect (operation, &KScreen::ConfigOperation::finished, timeout,
                    [timeout, done] (KScreen::ConfigOperation *result) {
    if (timeout->isActive ())
      {
        timeout->stop ();
        done (result);
      }
  });
  timeout->start (5000);
}

KScreen::OutputPtr
active_panel (const KScreen::ConfigPtr &config)
{
  if (!config || !config->screen ())
    return {};
  KScreen::OutputPtr panel;
  const auto outputs = config->outputs ();
  for (const auto &output : outputs)
    {
      if (!output || !output->isConnected () || !output->isEnabled ())
        continue;
      if (output->type () == KScreen::Output::Panel)
        {
          if (panel || output->name ().isEmpty () || !output->currentMode ()
              || !output->clones ().isEmpty () || output->replicationSource ())
            return {};
          panel = output;
        }
    }
  if (!panel)
    return {};
  for (const auto &other : outputs)
    if (other && other != panel && other->isConnected () && other->isEnabled ()
        && (other->replicationSource () == panel->id () || other->clones ().contains (panel->id ())
            || other->pos () == panel->pos ()))
      return {};
  return panel;
}

// A normal panel mode may also include CVT timings. Only the desktop's
// custom mode list identifies user-created modes on newer libkscreen.
template<typename Output, typename Mode>
bool
custom_timing (const Output &output, const Mode &mode)
{
  if constexpr (requires { output.customModes (); })
    for (const auto &custom : output.customModes ())
      if (custom.size == mode.size () && qFuzzyCompare (custom.refreshRate, mode.refreshRate ()))
        return true;
  return false;
}
} // namespace

PanelModes
laptop_display (const KScreen::ConfigPtr &config)
{
  const auto output = active_panel (config);
  if (!output)
    return {};
  PanelModes display;
  display.panel = QString::number (output->id ()) + "/" + output->name () + "/" + output->hash ();
  display.size = output->currentMode ()->size ();
  if (display.size.isEmpty ())
    return {};
  const auto modes = output->modes ();
  for (auto it = modes.cbegin (); it != modes.cend (); ++it)
    {
      const auto &mode = it.value ();
      if (!mode || mode->id ().isEmpty () || mode->id () != it.key ()
          || mode->size () != display.size || custom_timing (*output, *mode))
        continue;
      const float hz = mode->refreshRate ();
      if (!qIsFinite (hz) || hz < 1 || hz > 2000)
        continue;
      const int rate = qRound (hz * 1000);
      const bool current = mode->id () == output->currentModeId ();
      if (current)
        display.current = rate;
      if (current || !display.modes.contains (rate))
        display.modes.insert (rate, mode->id ());
    }
  return display.current ? display : PanelModes {};
}

KScreen::ConfigPtr
with_rate (const KScreen::ConfigPtr &config, int rate)
{
  const auto display = laptop_display (config);
  if (!display.modes.contains (rate) || rate == display.current)
    return {};
  const auto candidate = config->clone ();
  const auto panel = candidate->output (active_panel (config)->id ());
  if (!panel)
    return {};
  panel->setCurrentModeId (display.modes.value (rate));
  // Some panels expose two IDs with the same rate. Refuse the preview if
  // changing the active ID would make the exact previous mode ambiguous.
  auto expected = display;
  expected.current = rate;
  if (!expected.matches (laptop_display (candidate)))
    return {};
  return candidate;
}

void
read_display (QObject *context, DisplayRead done)
{
  // XWayland reports virtual outputs. Only use the Plasma Wayland backend.
  if (QGuiApplication::platformName () != "wayland"
      || !qEnvironmentVariable ("XDG_CURRENT_DESKTOP").split (':').contains ("KDE", Qt::CaseInsensitive))
    return done ({}, {});
  auto *read = new KScreen::GetConfigOperation (KScreen::ConfigOperation::NoOptions, context);
  on_result (read, [context, done] (KScreen::ConfigOperation *op) {
    const auto config = op && !op->hasError () ? op->config () : KScreen::ConfigPtr {};
    const auto display = laptop_display (config);
    if (!display.current)
      return done ({}, {});
    done (display, [context, config] (int rate, DisplayResult result) {
      const auto candidate = with_rate (config, rate);
      if (!candidate || !KScreen::Config::canBeApplied (
            candidate, KScreen::Config::ValidityFlag::RequireAtLeastOneEnabledScreen))
        return result (false);
      auto *apply = new KScreen::SetConfigOperation (candidate, context);
      on_result (apply, [result] (KScreen::ConfigOperation *op) { result (op && !op->hasError ()); });
    });
  });
}
#else
void
read_display (QObject *, DisplayRead done)
{
  done ({}, {});
}
#endif
