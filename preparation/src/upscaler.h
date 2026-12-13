#pragma once
#include "common.h"

namespace prepare {
QString installUpscaler(const QString &runtime, const QString &cache, const QString &archive,
                        const Log &log = {}, const Cancel &cancel = {});
}
