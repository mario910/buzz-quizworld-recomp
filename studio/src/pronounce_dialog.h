#pragma once

#include <QString>
#include <functional>

class QDialog;
class QWidget;
class StudioController;

namespace studio {

QDialog *createQuestionPronounceDialog(StudioController &studio, QWidget *parent,
                                       const std::function<void()> &openLanguageList,
                                       const QString &language = {});

} // namespace studio
