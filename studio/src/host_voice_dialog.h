#pragma once

#include <functional>

class QDialog;
class QWidget;
class StudioController;

namespace studio {

QDialog *createHostVoiceDialog(StudioController &studio, QWidget *parent, int initialTab = 0,
                               const std::function<void()> &onEditQuestionPronunciation = {});

} // namespace studio
