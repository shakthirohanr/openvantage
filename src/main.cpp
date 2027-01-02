// SPDX-License-Identifier: GPL-3.0-or-later
#include "i18n.h"
#include "advanced.h"
#include "status.h"
#include "window.h"

#include <QApplication>
#include <QCoreApplication>
#include <QIcon>
#include <QStyle>
#include <clocale>
#include <cstdio>

namespace
{
struct Options
{
  QString action;
  QString value;
  QString battery;
};

bool
parse (int argc, char **argv, Options &options)
{
  for (int i = 1; i < argc; ++i)
    {
      const QString arg = QString::fromLocal8Bit (argv[i]);
      if (arg == "--" && i + 1 == argc)
        break;
      const auto key = arg.section ('=', 0, 0);
      if (key == "--battery" || key == "--charge" || key == "--profile"
          || key == "--firmware" || key == "--cpu-temperature-limit")
        {
          QString value;
          if (arg.contains ('='))
            value = arg.section ('=', 1);
          else if (i + 1 < argc)
            value = QString::fromLocal8Bit (argv[++i]);
          if (key == "--battery")
            {
              if (!options.battery.isEmpty () || !valid_battery_id (value))
                return false;
              options.battery = value;
              continue;
            }
          if (key == "--charge" && charge_name (value).isEmpty ())
            return false;
          if (key == "--profile" && !valid_profile (value))
            return false;
          if (key == "--firmware" && value != "custom" && value != "max-power")
            return false;
          if (key == "--cpu-temperature-limit"
              && (value.toInt () <= 0 || QString::number (value.toInt ()) != value))
            return false;
          options.value = value;
        }
      else if (arg != "--status" && arg != "--tray" && arg != "--help" && arg != "--version")
        return false;
      if (!options.action.isEmpty ())
        return false;
      options.action = key;
    }
  return options.battery.isEmpty () || options.action == "--charge";
}

void
diagnose (const QString &message)
{
  std::fprintf (stderr, "openvantage: %s\n", qPrintable (message));
}

int
show_status (QCoreApplication &app)
{
  PowerSource charging (Source::Charging);
  PowerSource profile (Source::Profile);
  bool have_batteries = false;
  bool have_profile = false;
  auto finish = [&] {
    if (!have_batteries || !have_profile)
      return;
    Report report;
    append_status (report, Source::Charging, charging.state ());
    append_status (report, Source::Profile, profile.state ());
    read_firmware (report, "/sys");
    read_keyboard (report, "/sys");
    for (const auto &line : report.lines)
      std::puts (qPrintable (line));
    if (!report.readable)
      diagnose (translate ("No laptop settings could be read."));
    app.exit (report.readable ? 0 : 1);
  };
  QObject::connect (&charging, &PowerSource::refreshed, &app, [&] {
    have_batteries = true;
    finish ();
  });
  QObject::connect (&profile, &PowerSource::refreshed, &app, [&] {
    have_profile = true;
    finish ();
  });
  charging.refresh ();
  profile.refresh ();
  return app.exec ();
}
} // namespace

int
main (int argc, char **argv)
{
  std::setlocale (LC_ALL, "");
  bindtextdomain ("openvantage", LOCALEDIR);
  bind_textdomain_codeset ("openvantage", "UTF-8");
  textdomain ("openvantage");

  Options options;
  if (!parse (argc, argv, options))
    {
      diagnose (translate ("Invalid arguments. Try --help."));
      return 2;
    }
  if (options.action == "--help")
    {
      const auto help = translate (
        "Usage: openvantage [OPTION]\n"
        "  With no options, open the laptop settings window.\n"
        "  --tray                         Start in the system tray if available.\n"
        "  --status                       Show current settings and choices.\n"
        "  --charge=fast|standard|long-life  Set the battery charging mode.\n"
        "  --battery=ID                   Select a battery with --charge.\n"
        "  --profile=NAME                 Select an advertised power profile.\n"
        "  --firmware=custom|max-power     Select a Lenovo mode with the helper.\n"
        "                                 Entering Custom reapplies a saved non-default CPU limit.\n"
        "  --cpu-temperature-limit=N      Set or reapply the limit in °C in Custom mode.\n"
        "  --help                         Show this help.\n"
        "  --version                      Show version information.\n\n"
        "Report bugs at %1.");
      std::puts (qPrintable (help.arg ("https://github.com/shakthirohanr/openvantage/issues")));
      return 0;
    }
  if (options.action == "--version")
    {
      std::puts (PACKAGE_STRING);
      std::puts (gettext ("Copyright (C) 2026 OpenVantage contributors.\n"
                          "License GPLv3+: GNU GPL version 3 or later.\n"
                          "This is free software; there is NO WARRANTY."));
      return 0;
    }

  if (options.action.isEmpty () || options.action == "--tray")
    {
      if (qEnvironmentVariableIsEmpty ("DISPLAY")
          && qEnvironmentVariableIsEmpty ("WAYLAND_DISPLAY")
          && qEnvironmentVariableIsEmpty ("QT_QPA_PLATFORM"))
        {
          diagnose (translate ("No display is available. Try --status."));
          return 1;
        }
      QApplication app (argc, argv);
      QApplication::setApplicationDisplayName ("OpenVantage");
      QApplication::setDesktopFileName ("io.github.shakthirohanr.openvantage");
      QIcon icon (":/openvantage.svg");
      if (icon.pixmap (32).isNull ())
        icon = QIcon::fromTheme ("battery", app.style ()->standardIcon (QStyle::SP_ComputerIcon));
      QApplication::setWindowIcon (icon);
      PowerWindow window (options.action == "--tray");
      window.start ();
      return app.exec ();
    }

  QCoreApplication app (argc, argv);
  if (options.action == "--status")
    return show_status (app);
  if (options.action == "--firmware" || options.action == "--cpu-temperature-limit")
    {
      const bool temperature = options.action == "--cpu-temperature-limit";
      change_firmware (&app, temperature ? QString () : options.value, options.value.toInt (),
                       [&] (const FirmwareResult &result) {
        if (!result.error.isEmpty ())
          diagnose (result.error);
        else if (temperature)
          std::printf ("cpu.temperature-limit=%d\n", result.state.limit);
        else
          std::printf ("firmware.profile=%s\n", qPrintable (result.state.profile));
        app.exit (result.error.isEmpty () ? 0 : 1);
      });
      return app.exec ();
    }
  const bool charging = options.action == "--charge";
  PowerSource control (charging ? Source::Charging : Source::Profile);
  QObject::connect (&control, &PowerSource::finished, &app,
                    [&] (bool success, const QString &message, const QString &device) {
    if (!success)
      diagnose (message);
    else
      {
        const auto *setting = control.state ().find (device);
        const QString key = charging ? "battery." + setting->id + ".charge"
                                     : QString ("profile.active");
        std::puts (qPrintable (key + "=" + setting->current));
        if (!charging)
          {
            const auto mode = discover_firmware ("/sys").profile;
            if (mode == "custom" || mode == "max-power")
              diagnose (translate ("Firmware is still in %1 mode. Use Fn+Q to leave it.").arg (mode));
          }
      }
    app.exit (success ? 0 : 1);
  });
  control.change (options.value, options.battery);
  return app.exec ();
}
