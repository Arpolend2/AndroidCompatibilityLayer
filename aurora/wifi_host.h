#ifndef AURORA_WIFI_HOST_H
#define AURORA_WIFI_HOST_H

#include "../core/include/megler.h"

#include <QByteArray>
#include <QString>
#include <QVariantMap>

/*
 * The phone's Wi-Fi for an app's WifiManager (megler_wifi_host) over ConnMan: the wifi technology's Powered for the state and
 * setWifiEnabled, its Scan and the Manager's services for scans and the connection, and a service's Passphrase and Connect for
 * WifiManager.connect. The callbacks block (QDBus calls from the core's threads); none is called on the GUI thread.
 */
megler_wifi_host auroraWifiHost();

/* The SSID's bytes from a ConnMan wifi service path (wifi_<mac>_<hex ssid>_<mode>_<security>); empty for a hidden one. */
QByteArray connmanWifiSsid(const QString &path);
/* A ConnMan wifi service as Android's scan result has it; false for a service that is not Wi-Fi. */
bool connmanWifiNetwork(const QString &path, const QVariantMap &properties, megler_wifi_network *out);
/* A ConnMan error from Service.Connect as MEGLER_WIFI_JOIN_*. */
int connmanJoinResult(const QString &errorName, const QString &errorMessage);

#endif
