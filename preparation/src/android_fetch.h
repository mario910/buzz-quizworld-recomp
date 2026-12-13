#pragma once
#include <QByteArray>

namespace prepare {
// Android: Qt Network has no TLS backend in the app, so pinned HTTPS sources are
// read through Java (PrepareService.fetch). Returns an empty array on failure or
// when the response exceeds limit bytes; callers verify size and SHA-256.
QByteArray androidFetch(const char *url, qsizetype limit);
} // namespace prepare
