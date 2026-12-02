#pragma once

#include "media_upscale.h"

class StudioController;
class QWidget;

namespace studio {
void openMediaUpscaleDialog(StudioController &controller, UpscaleScope initialScope, const QString &language,
                            QWidget *parent, const std::function<bool(QWidget *)> &chooseFfmpeg);
}
