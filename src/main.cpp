// SPDX-License-Identifier: GPL-3.0-or-later
#include "status.h"

#include <QCoreApplication>
#include <cstdio>
#include <cstring>

static const char usage[]
  = "Usage: openvantage OPTION\n"
    "Show power settings of a Lenovo laptop.  Nothing is changed.\n\n"
    "  --status    print current settings and supported values\n"
    "  --help      print this help and exit\n"
    "  --version   print version information and exit\n\n"
    "OpenVantage is unofficial and not affiliated with Lenovo.\n";

int
main (int argc, char **argv)
{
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

  QCoreApplication application (argc, argv);
  Report report;
  read_services (report);
  read_firmware (report, "/sys");
  for (const QString &line : report.lines)
    std::puts (qPrintable (line));
  if (!report.readable)
    {
      std::fputs ("openvantage: no power settings could be read\n", stderr);
      return 1;
    }
  return 0;
}
