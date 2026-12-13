#pragma once
#include "elf.h"

namespace prepare {
QJsonObject emitPpuProgram(const ElfImage &elf, const QString &directory,
                           bool allowIncomplete = false, const Cancel &cancel = {},
                           quint64 codeEnd = quint64(1) << 32);
} // namespace prepare
