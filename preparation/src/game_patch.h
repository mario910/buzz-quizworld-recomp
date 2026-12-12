#pragma once
#include "common.h"

namespace prepare {
QString downloadGamePatch(const QString &game, const QString &keyFile, const QString &out, const Cancel &cancel);
}
