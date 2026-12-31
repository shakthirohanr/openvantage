#!/bin/sh
# CTest starts a throwaway bus with dbus-run-session.
export DBUS_SYSTEM_BUS_ADDRESS="${DBUS_SESSION_BUS_ADDRESS:?missing private bus}"
export OPENVANTAGE_PRIVATE_BUS=1
export LC_ALL=C
unset LANGUAGE
exec "$1"
