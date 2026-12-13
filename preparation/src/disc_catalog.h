#pragma once

#include "common.h"

namespace prepare {
struct DiscCatalogEntry {
    qint64 size;
    const char *sha1;
    const char *title;
    const char *keySha256;
};

const DiscCatalogEntry *discCatalogEntry(qint64 size);
QByteArray verifiedCatalogKey(const QByteArray &catalog, const DiscCatalogEntry &disc);
QByteArray downloadCatalogKey(const DiscCatalogEntry &disc, const Cancel &cancel = {});
} // namespace prepare
