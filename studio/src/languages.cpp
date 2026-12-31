#include "languages.h"
#include "buzz_import.h"
#include "kip_import.h"
#include "legacy_import.h"
#include "ps3_source.h"
#include "project_media.h"
#include <QCoreApplication>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QMap>
#include <QHash>
#include <QRegularExpression>
#include <QSet>
#include <QTranslator>
#include <QVariantMap>

static void registerTranslations() { Q_INIT_RESOURCE(studio_translations); }

namespace studio {
void initializeTranslations() {
    static const bool registered = (registerTranslations(), true);
    Q_UNUSED(registered);
}

// Game data must not depend on the translator installed for the Studio interface.
QString gameCategoryName(const QString &source, const QString &language) {
    const auto code = languageCode(language).section('-', 0, 0);
    if (code == "pl")
        return source;
    initializeTranslations();
    static thread_local QMap<QString, QMap<QString, QString>> cache;
    auto &labels = cache[code];
    if (!labels.contains(source)) {
        QTranslator translator;
        QString label;
        if (translator.load(":/i18n/studio_" + code + ".qm"))
            label = translator.translate("LegacyImport", source.toUtf8().constData());
        if (label.isEmpty())
            label = code == "en" ? source : gameCategoryName(source, "en");
        labels.insert(source, label);
    }
    return labels.value(source);
}

static const QMap<QString, QString> &discLanguages() {
    static const QMap<QString, QString> aliases = {
        {"pol", "pl"}, {"eng", "en"}, {"fre", "fr"}, {"fra", "fr"}, {"ger", "de"}, {"deu", "de"},
        {"spa", "es"}, {"ita", "it"}, {"dut", "nl"}, {"nld", "nl"}, {"por", "pt"}, {"prt", "pt"}, {"bra", "pt-BR"},
        {"rus", "ru"}, {"swe", "sv"}, {"dan", "da"}, {"nor", "no"}, {"fin", "fi"}, {"gre", "el"},
        {"grc", "el"}, {"cro", "hr"}, {"ell", "el"}, {"cze", "cs"}, {"ces", "cs"}, {"hun", "hu"},
        {"tur", "tr"}, {"jpn", "ja"}, {"chi", "zh"}, {"zho", "zh"}, {"kor", "ko"}, {"usa", "en-US"},
        // Buzz! international English/French folders (PS2 INEROUND, PS3 INEPACK).
        {"ine", "en"}, {"inf", "fr"},
        // PS3 DLC/disc pack prefixes (GBRPACK0022, ESPPACK…).
        {"gbr", "en"}, {"esp", "es"}, {"ukr", "uk"}, {"aus", "en-AU"}, {"irl", "en-IE"},
        {"hol", "nl"}, {"czr", "cs"}, {"hrv", "hr"}, {"dnk", "da"}, {"chn", "zh"}, {"jap", "ja"}, {"grk", "el"}};
    return aliases;
}
QString languageCode(const QString &value) {
    const auto &aliases = discLanguages();
    auto code = value.trimmed().replace('_', '-').toLower();
    if (aliases.contains(code))
        return aliases[code];
    static const QRegularExpression valid("^[a-z]{2,3}(?:-[a-z0-9]{2,8})*$");
    if (!valid.match(code).hasMatch())
        return {};
    auto parts = code.split('-');
    for (int i = 1; i < parts.size(); ++i) {
        if (parts[i].size() == 2)
            parts[i] = parts[i].toUpper();
        else if (parts[i].size() == 4)
            parts[i][0] = parts[i][0].toUpper();
    }
    return parts.join('-');
}
// Prefer the requested region and then a neutral recording in the same language.
int mediaLanguageRank(const QString &requested, const QString &available) {
    const auto code = languageCode(requested), candidate = languageCode(available);
    if (code.isEmpty() || candidate.isEmpty())
        return 0;
    if (code == candidate)
        return 3;
    if (code.section('-', 0, 0) == candidate)
        return 2;
    return candidate.section('-', 0, 0) == code ? 1 : 0;
}
QStringList mediaLanguageFolders(const QString &requested) {
    static const auto byLanguage = [] {
        QMap<QString, QStringList> groups;
        for (auto it = discLanguages().cbegin(); it != discLanguages().cend(); ++it)
            groups[it.value()] << it.key().toUpper();
        return groups;
    }();
    const auto code = languageCode(requested);
    auto folders = byLanguage.value(code);
    if (code.contains('-'))
        folders << byLanguage.value(code.section('-', 0, 0));
    else
        for (auto it = byLanguage.cbegin(); it != byLanguage.cend(); ++it)
            if (it.key().startsWith(code + '-'))
                folders << it.value();
    return folders;
}
// "INE"/"INF" are the PS2/PS3 international English/French folders.
QString legacyLanguageCode(const QString &folder) {
    static const QHash<QString, QString> names = {
        {"INE", "en"},        {"INF", "fr"},       {"UK", "en"},         {"CZR", "cs"},
        {"AUS", "en-AU"},     {"HOL", "nl"},        {"AUSTRALIAN", "en-AU"}, {"ENGLISHUS", "en-US"},
        {"ENGLISHINT", "en"}, {"ENGLISHUK", "en-GB"}, {"IRISH", "en-IE"},
        {"POLISH", "pl"},     {"ENGLISH", "en"},   {"FRENCH", "fr"},
        {"GERMAN", "de"},     {"ITALIAN", "it"},   {"SPANISH", "es"},    {"DUTCH", "nl"},    {"PORTUGUESE", "pt"},
        {"SWEDISH", "sv"},    {"DANISH", "da"},    {"NORWEGIAN", "no"},  {"FINNISH", "fi"},  {"RUSSIAN", "ru"},
        {"CROATIAN", "hr"},   {"CZECH", "cs"},     {"GREEK", "el"},      {"HUNGARIAN", "hu"},
        {"BRAZILIAN", "pt-BR"}, {"PORTUGUESEBR", "pt-BR"}, {"TURKISH", "tr"}, {"UKRAINIAN", "uk"},
        {"JAPANESE", "ja"}, {"KOREAN", "ko"}, {"CHINESE", "zh"}};
    const auto upper = folder.toUpper();
    return names.contains(upper) ? names[upper] : languageCode(folder);
}

QString languageName(const QString &code) {
    const QLocale locale(code);
    const auto name = locale.nativeLanguageName();
    return name.isEmpty() || locale.language() == QLocale::C ? code : name + " (" + code + ")";
}
QString preferredLanguage(const QStringList &available) {
    for (const auto &code : {QString("pl"), QString("en")})
        if (available.contains(code))
            return code;
    return available.value(0);
}
QVariantList languageChoices(const QStringList &codes) {
    const auto list = codes.isEmpty()
                          ? QStringList{"pl", "en", "de", "fr", "es", "it", "pt", "pt-BR", "nl", "sv", "da",
                                        "no", "fi", "cs", "hu", "el", "ru", "uk", "tr",    "ja", "zh", "ko"}
                          : codes;
    QVariantList result;
    for (const auto &code : list)
        result << QVariantMap{{"code", code}, {"name", languageName(code)}};
    return result;
}
SourceLanguages inspectLanguages(const QString &path) {
    if (isProjectArchive(path)) {
        SourceLanguages project;
        project.project = true; // A whole project: every language is kept.
        project.codes << "pl";
        return project;
    }
    if (ps3::isPs3Source(path))
        return ps3::ps3Languages(path);
    if (isKipSource(path))
        return kipLanguages(path);
    if (isLegacySource(path))
        return legacyLanguages(path);
    if (path.endsWith(".pak", Qt::CaseInsensitive) || path.endsWith(".edat", Qt::CaseInsensitive))
        return buzzLanguages(path);
    SourceLanguages result;
    if (path.endsWith(".xml", Qt::CaseInsensitive)) {
        // Standard MyBuzz question text has no reliable language metadata.
        result.codes = discLanguages().values();
        result.codes << "en-GB";
        result.codes.removeDuplicates();
        result.codes.sort();
        result.preferred = preferredLanguage(result.codes);
        return result;
    }
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        result.error = file.errorString();
        return result;
    }
    if (file.size() > 128 * 1024 * 1024) {
        result.error = QCoreApplication::translate("Languages", "Plik JSON przekracza 128 MB.");
        return result;
    }
    QJsonParseError error;
    const auto doc = QJsonDocument::fromJson(file.readAll(), &error);
    if (error.error != QJsonParseError::NoError || (!doc.isArray() && !doc.isObject())) {
        result.error = QCoreApplication::translate("Languages", "Niepoprawny JSON.");
        return result;
    }
    const auto root = doc.object();
    result.project = root["format"] == "buzz-question-studio";
    const auto packLanguage = languageCode(root["pack"].toObject()["language"].toString());
    QSet<QString> codes;
    if (!packLanguage.isEmpty())
        codes.insert(packLanguage);
    const auto questions = doc.isArray() ? doc.array() : root["questions"].toArray();
    for (const auto &v : questions) {
        const auto q = v.toObject();
        // Keep the object alive while traversing its iterators.
        for (const auto &key : {"langs", "translations", "source_languages"}) {
            const auto variants = q[key].toObject();
            for (auto it = variants.constBegin(); it != variants.constEnd(); ++it) {
                const auto code = languageCode(it.key());
                if (!code.isEmpty())
                    codes.insert(code);
            }
        }
    }
    result.codes = codes.values();
    result.codes.sort();
    if (result.codes.isEmpty())
        result.codes << "pl"; // Compatibility with existing single-language buzzpack JSON.
    result.preferred = packLanguage.isEmpty() ? preferredLanguage(result.codes) : packLanguage;
    return result;
}
} // namespace studio
