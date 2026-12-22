#pragma once
#include <QRegularExpression>
#include <QString>
#include <QVariantList>

namespace studio {
struct SpeechResult {
    QString path, error;
    bool ok() const { return error.isEmpty(); }
};
// OS adapter boundary: the editor/controller does not depend on a provider SDK.
QVariantList speechVoices();
// "[pause]" or "[pause 1.5]" (seconds) in narration text is a silence for the
// BuzzToolkit host voice. Other engines read the text with a comma instead.
inline QString withoutPauseMarkers(QString text) {
    static const QRegularExpression marker(
        QStringLiteral("\\s*\\[\\s*pause(?:\\s+\\d+(?:[.,]\\d+)?\\s*s?)?\\s*\\]\\s*"),
        QRegularExpression::CaseInsensitiveOption);
    text.replace(marker, QStringLiteral(", "));
    text = text.trimmed();
    while (text.startsWith(QLatin1Char(',')))
        text = text.mid(1).trimmed();
    while (text.endsWith(QLatin1Char(',')))
        text = text.chopped(1).trimmed();
    return text;
}
// The text other engines read: without pause markers while mod host-voice is on, as is otherwise.
QString narrationForOtherEngines(const QString &text);
SpeechResult synthesizeSpeech(const QString &text, const QString &voice, int rate, const QString &path);
} // namespace studio
