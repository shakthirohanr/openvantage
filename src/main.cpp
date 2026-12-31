// SPDX-License-Identifier: GPL-3.0-or-later
#include "i18n.h"
#include "status.h"

#include <QCoreApplication>
#include <clocale>
#include <cstdio>
#include <cstring>

namespace
{
static const char usage[]
  = "Usage: openvantage OPTION\n"
    "Show power settings of a Lenovo laptop.  Nothing is changed.\n\n"
    "  --status    print current settings and supported values\n"
    "  --help      print this help and exit\n"
    "  --version   print version information and exit\n\n"
    "OpenVantage is unofficial and not affiliated with Lenovo.\n";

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
    for (const auto &line : report.lines)
      std::puts (qPrintable (line));
    if (!report.readable)
      diagnose (translate ("No power settings could be read."));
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

  const char *option = argc == 2 ? argv[1] : "";

  if (!std::strcmp (option, "--help"))
    {
      std::fputs (usage, stdout);
      return 0;
    }
  if (!std::strcmp (option, "--version"))
    {
      std::puts (PACKAGE_STRING "\n"
                 "License GPLv3+: GNU GPL version 3 or later.\n"
                 "This is free software; there is NO WARRANTY.");
      return 0;
    }
  if (std::strcmp (option, "--status"))
    {
      std::fputs ("openvantage: expected one option; try --help\n", stderr);
      return 2;
    }

  QCoreApplication app (argc, argv);
  return show_status (app);
}
