#pragma once
#include <QString>
#include <QStringList>
#include <QVariantList>

namespace studio {
void initializeTranslations();
QString gameCategoryName(const QString &source, const QString &language);
QString languageCode(const QString &value);
int mediaLanguageRank(const QString &requested, const QString &available);
QStringList mediaLanguageFolders(const QString &requested);
QString legacyLanguageCode(const QString &folder);
QString languageName(const QString &code);
QString preferredLanguage(const QStringList &available);
QVariantList languageChoices(const QStringList &codes = {});
struct SourceLanguages {
    QStringList codes;
    QString preferred, error;
    // Content ID of a PS3 package that needs the user's .rap license file.
    QString license;
    bool project = false;
    bool ok() const { return error.isEmpty(); }
};
SourceLanguages inspectLanguages(const QString &path);
} // namespace studio
