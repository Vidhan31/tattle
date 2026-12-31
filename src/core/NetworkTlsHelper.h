#pragma once

#include <QNetworkRequest>
#include <QSslConfiguration>

namespace NetworkTlsHelper {

void ensureSystemProxyConfigured();
[[nodiscard]] QSslConfiguration secureTlsConfiguration();
void applySecureTls(QNetworkRequest& request);
} // namespace NetworkTlsHelper
