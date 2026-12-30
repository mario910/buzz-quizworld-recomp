#include "document.h"
#include "buzz_import.h"
#include "languages.h"
#include "kip_import.h"
#include "legacy_import.h"
#include "ps3_source.h"
#include "project_media.h"
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
#include <QImageReader>
#include <QPainter>
#include <QSet>
#include <QUrl>
#include <QXmlStreamReader>
#include <QUuid>
#include <algorithm>
#include <stdexcept>
#include <utility>

namespace studio {
const RoundPlans &defaultRoundPlans() {
    static const RoundPlans plans{
        {"1p", {{"TriggerFinger"}, {"TriggerFinger"}, {"TriggerFinger"}}},
        {"4p", {{"PointBuilder"}, {"PassTheBomb"}, {"FastestFingerFirst"}, {"PieFight"}, {"PointStealerMix"},
                {"BetIt"}, {"FinalCountdown"}}},
        {"8p", {{"PointBuilder"}, {"TriggerFinger"}, {"BetIt"}, {"FinalCountdown"}}}};
    return plans;
}

QStringList roundTypesForMode(const QString &mode) {
    if (mode == "1p") {
        // Quiz World registers both challenges as solo round types.
        return {"TriggerFinger", "StopTheClockChallenge", "OverTheEdgeChallenge"};
    }
    if (mode == "4p" || mode == "8p") {
        // Every multiplayer round type the game registers (roundtypes.clu).
        QStringList types{"PointBuilder", "TriggerFinger", "FastestFingerFirst", "OnTheSpot",
                          "PassTheBomb",  "PieFight",      "Eliminator",         "BoilingPoint",
                          "BetIt",        "PointStealerMix", "FinalCountdown"};
        return types;
    }
    return {};
}

int defaultRoundSettings(const QString &type) {
    static const QSet<QString> textOnly{"PassTheBomb", "PieFight", "FinalCountdown", "Eliminator", "OnTheSpot",
                                        "BoilingPoint"};
    static const QSet<QString> gradual{"PieFight", "Eliminator"};
    return (textOnly.contains(type) ? RoundText : roundQuestionKinds) | (gradual.contains(type) ? RoundGradual : 0);
}

int roundSettings(const RoundPlanEntry &round) {
    return round.settings >= 0 && (round.settings & roundQuestionKinds) ? round.settings
                                                                        : defaultRoundSettings(round.type);
}

namespace {
const QList<QPair<const char *, int>> &roundSettingKeys() {
    static const QList<QPair<const char *, int>> keys{{"text", RoundText},   {"picture", RoundPicture},
                                                      {"music", RoundMusic}, {"video", RoundVideo},
                                                      {"gradual", RoundGradual}};
    return keys;
}
bool validRoundPlan(const QString &mode, const QList<RoundPlanEntry> &rounds) {
    const auto types = roundTypesForMode(mode);
    return !rounds.isEmpty() && std::all_of(rounds.cbegin(), rounds.cend(), [&](const RoundPlanEntry &round) {
        return types.contains(round.type) && round.questionCount >= 0 && round.questionCount <= maxRoundQuestionCount;
    });
}
} // namespace

RoundPlans Document::roundPlans() const {
    auto plans = defaultRoundPlans();
    const auto stored = packExtra.value("round_plans").toObject();
    for (auto it = stored.constBegin(); it != stored.constEnd(); ++it) {
        QList<RoundPlanEntry> rounds;
        for (const auto &entry : it.value().toArray()) {
            const auto fields = entry.toObject();
            RoundPlanEntry round{entry.toString(fields.value("type").toString()), fields.value("question_count").toInt()};
            if (const auto settings = fields.value("settings").toObject(); !settings.isEmpty()) {
                int mask = 0;
                for (const auto &[key, flag] : roundSettingKeys())
                    if (settings.value(key).toBool())
                        mask |= flag;
                if (mask & roundQuestionKinds)
                    round.settings = mask;
            }
            rounds.append(round);
        }
        if (validRoundPlan(it.key(), rounds))
            plans[it.key()] = rounds;
    }
    return plans;
}

void Document::setRoundPlans(const RoundPlans &plans) {
    QJsonObject stored;
    for (auto it = plans.cbegin(); it != plans.cend(); ++it) {
        // Omit defaults to preserve the original project format.
        auto plan = it.value();
        for (auto &round : plan)
            if (round.settings >= 0 && roundSettings(round) == defaultRoundSettings(round.type))
                round.settings = -1;
        if (!validRoundPlan(it.key(), plan) || plan == defaultRoundPlans().value(it.key()))
            continue;
        QJsonArray rounds;
        for (const auto &round : it.value()) {
            const bool ownSettings = round.settings >= 0 && roundSettings(round) != defaultRoundSettings(round.type);
            if (round.questionCount == 0 && !ownSettings) {
                rounds.append(round.type);
                continue;
            }
            QJsonObject entry{{"type", round.type}};
            if (round.questionCount != 0)
                entry["question_count"] = round.questionCount;
            if (ownSettings) {
                QJsonObject settings;
                for (const auto &[key, flag] : roundSettingKeys())
                    settings[key] = bool(round.settings & flag);
                entry["settings"] = settings;
            }
            rounds.append(entry);
        }
        stored[it.key()] = rounds;
    }
    if (stored.isEmpty())
        packExtra.remove("round_plans");
    else
        packExtra["round_plans"] = stored;
}

QString categoryName(int id) {
    static const QMap<int, QString> names = {{174, "Sport"},
                                             {175, "Muzyka"},
                                             {177, "Sztuka i literatura"},
                                             {178, "Sztuka i artyści"},
                                             {179, "Książki i pisarze"},
                                             {181, "Teatr"},
                                             {182, "Historia i wydarzenia"},
                                             {183, "Aktualności"},
                                             {184, "Historia"},
                                             {187, "Trendy"},
                                             {188, "Czas wolny"},
                                             {189, "Dom"},
                                             {191, "Zainteresowania"},
                                             {196, "Gry i zabawy"},
                                             {199, "Film"},
                                             {208, "Kino"},
                                             {230, "Ludzie"},
                                             {232, "Społeczeństwo"},
                                             {235, "Nauka i przyroda"},
                                             {236, "Internet i technologia"},
                                             {237, "Nauka"},
                                             {238, "Człowiek"},
                                             {239, "Fizyka i chemia"},
                                             {240, "Przyroda"},
                                             {247, "Dyscypliny sportowe"},
                                             {250, "Świat"},
                                             {251, "Wierzenia"},
                                             {253, "Geografia"},
                                             {257, "Telewizja"},
                                             {271, "Programy TV"},
                                             {224, "Muzyka popularna"}};
    return names.value(id, id ? QStringLiteral("Kategoria %1").arg(id) : QStringLiteral("Bez kategorii"));
}
QString localPath(const QString &value, const QString &baseDir) {
    if (value.isEmpty())
        return {};
    const QUrl url(value);
    QString path = url.isLocalFile() ? url.toLocalFile() : value;
    if (QFileInfo(path).isRelative() && !baseDir.isEmpty())
        path = QDir(baseDir).absoluteFilePath(path);
    return QDir::cleanPath(path);
}
static QString persistedPath(const QString &path, const QString &baseDir) {
    if (path.isEmpty() || baseDir.isEmpty())
        return path;
    return QDir::fromNativeSeparators(QDir(baseDir).relativeFilePath(path));
}
Question newQuestion() {
    Question q;
    q.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    q.answers = QStringList{"", "", "", ""};
    q.category = QStringLiteral("Bez kategorii");
    q.source = QStringLiteral("Własne");
    return q;
}
bool adaptImportedAnswers(Question &question, const QList<int> &correctAnswers) {
    const auto &answers = question.answers;
    if (answers.size() < 2 || answers.size() > 4 || correctAnswers.isEmpty())
        return false;
    if (std::any_of(correctAnswers.begin(), correctAnswers.end(), [&](int i) { return i < 0 || i >= answers.size(); }))
        return false;
    if (answers.size() == 4 && correctAnswers.size() == 1) {
        question.correct = correctAnswers.first();
        return true;
    }
    struct Labels {
        QString both, neither, completeSet;
    };
    // These strings become part of the imported quiz, in its content language.
    static const QMap<QString, Labels> labels = {
        {"pl", {"Obie odpowiedzi", "Żadna z powyższych", "Wybierz pełny zestaw poprawnych odpowiedzi."}},
        {"en", {"Both answers", "None of the above", "Choose the complete set of correct answers."}},
        {"cs", {"Obě odpovědi", "Žádná z uvedených", "Vyberte úplný soubor správných odpovědí."}},
        {"da", {"Begge svar", "Ingen af ovenstående", "Vælg sættet med alle de rigtige svar."}},
        {"de", {"Beide Antworten", "Keine der genannten Antworten", "Wähle die Kombination mit allen richtigen Antworten."}},
        {"el", {"Και οι δύο απαντήσεις", "Καμία από τις παραπάνω", "Επίλεξε το σύνολο με όλες τις σωστές απαντήσεις."}},
        {"es", {"Ambas respuestas", "Ninguna de las anteriores", "Elige la opción que incluye todas las respuestas correctas."}},
        {"fi", {"Molemmat vastaukset", "Ei mikään edellisistä", "Valitse vaihtoehto, jossa ovat kaikki oikeat vastaukset."}},
        {"fr", {"Les deux réponses", "Aucune des réponses", "Choisissez l’ensemble qui contient toutes les bonnes réponses."}},
        {"hr", {"Oba odgovora", "Ništa od navedenog", "Odaberite skup koji sadrži sve točne odgovore."}},
        {"it", {"Entrambe le risposte", "Nessuna delle precedenti", "Scegli l’opzione che contiene tutte le risposte corrette."}},
        {"nl", {"Beide antwoorden", "Geen van de bovenstaande", "Kies de optie met alle juiste antwoorden."}},
        {"no", {"Begge svarene", "Ingen av alternativene", "Velg alternativet med alle de riktige svarene."}},
        {"pt", {"Ambas as respostas", "Nenhuma das anteriores", "Escolhe a opção com todas as respostas certas."}},
        {"ru", {"Оба ответа", "Ни один из вариантов", "Выберите вариант со всеми правильными ответами."}},
        {"hu", {"Mindkét válasz", "Egyik sem", "Válaszd ki az összes helyes választ tartalmazó lehetőséget!"}},
        {"tr", {"Her iki yanıt", "Hiçbiri", "Tüm doğru yanıtları içeren seçeneği seç."}},
        {"uk", {"Обидві відповіді", "Жодна з наведених", "Виберіть повний набір правильних відповідей."}},
        {"ja", {"両方", "どれでもない", "正解をすべて含む組み合わせを選んでください。"}},
        {"ko", {"둘 다", "해당 없음", "정답을 모두 포함한 항목을 선택하세요."}},
        {"zh", {"两者都是", "以上都不是", "请选择包含所有正确答案的组合。"}},
        {"sv", {"Båda svaren", "Inget av alternativen", "Välj alternativet med alla rätta svar."}},
    };
    const auto label = labels.constFind(question.language.section('-', 0, 0));
    if (label == labels.cend())
        return false;
    QSet<QString> unique;
    for (const auto &answer : answers) {
        const auto key = answer.simplified().toCaseFolded();
        if (key.isEmpty() || unique.contains(key))
            return false;
        unique.insert(key);
    }
    if (correctAnswers.size() == 1) {
        if (unique.contains(label->neither.toCaseFolded()) ||
            (answers.size() == 2 && unique.contains(label->both.toCaseFolded())))
            return false;
        if (answers.size() == 2)
            question.answers << label->both;
        question.answers << label->neither;
        question.correct = correctAnswers.first();
        return true;
    }
    int correctMask = 0;
    for (const int index : correctAnswers)
        correctMask |= 1 << index;
    const auto combination = [&](int mask) {
        QStringList parts;
        for (int i = 0; i < answers.size(); ++i)
            if (mask & (1 << i))
                parts << answers[i];
        return parts.isEmpty() ? label->neither : parts.join(QStringLiteral(" + "));
    };
    QStringList choices{combination(correctMask)};
    for (int mask = (1 << answers.size()) - 1; mask >= 0 && choices.size() < 4; --mask) {
        auto choice = combination(mask);
        if (!choices.contains(choice, Qt::CaseInsensitive))
            choices << std::move(choice);
    }
    if (choices.size() != 4)
        return false;
    question.text += '\n' + label->completeSet;
    question.answers = std::move(choices);
    question.correct = 0;
    return true;
}
namespace {
bool modQuestion(const Question &q) {
    return q.allThatApply() || q.pictureAnswers() || !q.classicRound().isEmpty() ||
           q.extra["shared_rollover"].toBool();
}

QString firstInOrderPrompt(const QString &language) {
    static const QMap<QString, QString> prompts = {
        {"pl", "Co jest pierwsze w tej kolejności?"}, {"en", "Which comes first in this order?"},
        {"cs", "Co je v tomto pořadí první?"}, {"da", "Hvad kommer først i denne rækkefølge?"},
        {"de", "Was kommt in dieser Reihenfolge zuerst?"}, {"el", "Τι έρχεται πρώτο σε αυτή τη σειρά;"},
        {"es", "¿Qué va primero en este orden?"}, {"fi", "Mikä tulee tässä järjestyksessä ensin?"},
        {"fr", "Quel élément vient en premier dans cet ordre ?"}, {"hr", "Što je prvo u ovom redoslijedu?"},
        {"it", "Quale viene per primo in questo ordine?"}, {"nl", "Wat komt eerst in deze volgorde?"},
        {"no", "Hva kommer først i denne rekkefølgen?"}, {"pt", "Qual vem primeiro nesta ordem?"},
        {"hu", "Mi az első ebben a sorrendben?"}, {"tr", "Bu sıralamada ilk hangisi gelir?"},
        {"uk", "Що перше в цьому порядку?"}, {"ja", "この順序で最初に来るのはどれ？"},
        {"ko", "이 순서에서 첫 번째는 무엇일까요?"}, {"zh", "按此顺序哪一个排在第一？"},
        {"ru", "Что идёт первым в этом порядке?"}, {"sv", "Vad kommer först i den här ordningen?"},
    };
    return prompts.value(language.section('-', 0, 0), prompts.value("en"));
}

// Quiz World shuffles text answers, so numbers point to positions on a single
// still image, never to the color or position of a buzzer button.
bool numberedBoard(Question &q) {
    if (q.answerImages.size() != 4 || !q.image.isEmpty() || !q.video.isEmpty() || q.multipleCorrect())
        return false;
    QImage board(640, 360, QImage::Format_RGB32);
    board.fill(Qt::black);
    QPainter painter(&board);
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    QFont font;
    font.setPixelSize(28);
    font.setBold(true);
    painter.setFont(font);
    painter.setPen(Qt::white);
    for (int i = 0; i < 4; ++i) {
        QImageReader reader(q.answerImages[i]);
        reader.setAutoTransform(true);
        const auto image = reader.read();
        if (image.isNull()) return false;
        const QRect cell(320 * (i % 2), 180 * (i / 2), 320, 180);
        const auto area = cell.adjusted(40, 4, -4, -4);
        QRect fit(QPoint(), image.size().scaled(area.size(), Qt::KeepAspectRatio));
        fit.moveCenter(area.center());
        painter.drawImage(fit, image);
        painter.drawText(cell.adjusted(0, 0, -280, 0), Qt::AlignCenter, QString::number(i + 1));
    }
    painter.end();
    const auto cache = QStandardPaths::writableLocation(QStandardPaths::CacheLocation);
    if (cache.isEmpty() || !QDir(cache).mkpath("quiz-world-boards")) return false;
    const auto pixels = QByteArray::fromRawData(reinterpret_cast<const char *>(board.constBits()), board.sizeInBytes());
    const auto hash = QCryptographicHash::hash(pixels, QCryptographicHash::Sha256).toHex();
    const auto path = QDir(cache).filePath("quiz-world-boards/" + hash + ".png");
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) || !board.save(&file, "PNG") || !file.commit()) return false;
    q.image = path;
    q.answers = {"1", "2", "3", "4"};
    q.answerImages.clear();
    return true;
}

bool convertVariant(Question &q) {
    if (q.pictureAnswers()) return numberedBoard(q);
    const auto type = q.classicRound();
    if (type == "TopRank") {
        q.text += '\n' + firstInOrderPrompt(q.language);
        q.correct = 0;
    } else if (type == "FactOrFiction" || type == "HigherLower") {
        if (q.correct < 0 || q.correct > 1 || q.answers.size() < 2) return false;
        q.answers = q.answers.mid(0, 2);
        if (type == "HigherLower") {
            static const QMap<QString, QStringList> sides{
                {"pl", {"Lewa", "Prawa"}}, {"en", {"Left", "Right"}}, {"de", {"Links", "Rechts"}},
                {"fr", {"Gauche", "Droite"}}, {"es", {"Izquierda", "Derecha"}}, {"it", {"Sinistra", "Destra"}},
                {"nl", {"Links", "Rechts"}}, {"pt", {"Esquerda", "Direita"}}, {"cs", {"Vlevo", "Vpravo"}},
                {"fi", {"Vasen", "Oikea"}}, {"sv", {"Vänster", "Höger"}}, {"da", {"Venstre", "Højre"}},
                {"no", {"Venstre", "Høyre"}}, {"ru", {"Слева", "Справа"}}, {"hr", {"Lijevo", "Desno"}},
                {"hu", {"Bal", "Jobb"}}, {"tr", {"Sol", "Sağ"}}, {"uk", {"Ліворуч", "Праворуч"}},
                {"ja", {"左", "右"}}, {"ko", {"왼쪽", "오른쪽"}}, {"zh", {"左", "右"}},
                {"el", {"Αριστερά", "Δεξιά"}}};
            q.answers = sides.value(q.language.section('-', 0, 0), sides.value("en"));
        }
        if (!adaptImportedAnswers(q, {q.correct})) return false;
    } else if (q.multipleCorrect()) {
        QList<int> correct;
        for (int i = 0; i < 4; ++i)
            if (q.isCorrect(i)) correct << i;
        if (!adaptImportedAnswers(q, correct)) return false;
        q.correctMask = 0;
    }
    return true;
}

void clearRoundMetadata(QJsonObject &obj) {
    if (obj.value("source_round").toString().endsWith("_allthatapply", Qt::CaseInsensitive))
        obj["original_round"] = obj.take("source_round");
    for (auto key : {"round_type", "shared_rollover", "warped_clip", "correct_indices", "answer_images",
                     "source_answer_sheet", "source_answer_group"})
        obj.remove(key);
}

bool convertQuestion(Question &q) {
    const auto active = q.language;
    auto variants = q.translations;
    variants[active] = q.localized();
    for (const auto &code : variants.keys()) {
        q.language = code;
        q.loadLocalized(variants[code].toObject());
        if (!convertVariant(q)) return false;
        auto local = q.localized();
        clearRoundMetadata(local);
        variants[code] = local;
    }
    clearRoundMetadata(q.extra);
    q.translations = variants;
    q.language = active;
    q.loadLocalized(variants[active].toObject());
    return !modQuestion(q);
}
} // namespace

bool convertActiveForQuizWorld(Question &q) {
    if (!modQuestion(q)) return true;
    if (!convertVariant(q)) return false;
    auto local = q.localized();
    clearRoundMetadata(local);
    clearRoundMetadata(q.extra);
    q.translations[q.language] = local;
    return !modQuestion(q);
}

int modQuestionCount(const Document &doc) {
    return std::count_if(doc.questions.begin(), doc.questions.end(), modQuestion);
}

LoadResult convertToQuizWorld(LoadResult input) {
    int converted = 0, skipped = 0;
    auto &doc = input.document;
    QVector<Question> output;
    output.reserve(doc.questions.size());
    for (auto &q : doc.questions) {
        if (modQuestion(q)) {
            if (!convertQuestion(q)) {
                ++skipped;
                continue;
            }
            ++converted;
        }
        output.append(std::move(q));
    }
    doc.questions = std::move(output);
    if (converted) input.warnings << adaptedAnswersWarning(converted);
    if (skipped) input.warnings << unsupportedAnswersWarning(skipped);
    if (doc.questions.isEmpty()) input.error = unsupportedAnswersWarning(skipped);
    doc.rootExtra["quiz_world_only"] = true;
    return input;
}

QString adaptedAnswersWarning(int count) {
    return QCoreApplication::translate("Document", "Pytania przekształcone na jednokrotny wybór: %1.").arg(count);
}
QString unsupportedAnswersWarning(int count) {
    return QCoreApplication::translate("Document", "Pytania pominięte z powodu formatu odpowiedzi: %1.").arg(count);
}
QJsonArray Question::sourceMedia() const {
    return (translations.isEmpty() ? extra.value("source_media")
                                   : translations.value(language).toObject().value("source_media")).toArray();
}
namespace {
bool isMusicReference(const QJsonValue &type) { return type == 1 || type == "ps2-audio" || type == "psp-audio"; }
}
QJsonObject Question::sourceMusic() const {
    for (const auto &entry : sourceMedia()) {
        const auto ref = entry.toObject();
        if (isMusicReference(ref["type"]))
            return ref;
    }
    return {};
}
bool Question::usesMusic() const { return !music.isEmpty() || !sourceMusic().isEmpty(); }
bool Question::canAddTuneWarp() const {
    const auto type = classicRound();
    const auto pack = sourceMusic().value("pack").toString();
    if (pack.startsWith("Q-") || pack.endsWith("SPEAK.PAK")) return false;
    return (type.isEmpty() || type == "NameThatArtist" || type == "NameThatTune") &&
           !allThatApply() && !multipleCorrect() && !pictureAnswers() && answers.size() == 4 &&
           !extra["warped_clip"].toBool() && usesMusic() && contentType() == QuestionContentType::Text;
}

void Question::detectMusicRound(bool musicVideo) {
    if (!extra["round_type"].toString().isEmpty() || multipleCorrect() || allThatApply() ||
        pictureAnswers() || answers.size() != 4 || extra["shared_rollover"].toBool())
        return;
    auto table = extra["source_round"].toString().section('/', -1).toLower();
    if (table.endsWith("_hard")) table.chop(5);
    if (table.startsWith("q_")) table.remove(0, 2);
    if (contentType() == QuestionContentType::Video) {
        if (!usesMusic() && (musicVideo || table == "videostars" || table == "staytuned" || table == "watchit"))
            extra["round_type"] = "WatchIt";
        return;
    }
    if (!canAddTuneWarp()) return;
    static const QHash<QString, QString> tables{
        {"namethatband", "NameThatArtist"}, {"namethatartist", "NameThatArtist"},
        {"namethattune", "NameThatTune"}, {"tunewarp", "TuneWarp"}};
    if (tables.contains(table)) {
        extra["round_type"] = tables.value(table);
        return;
    }
    // Mixed banks also hold spoken quotes, album trivia and dates. Only
    // classify complete identification prompts, never a keyword or clip alone.
    auto prompt = text.simplified().toUpper();
    prompt.replace(QChar(0x2019), u'\'');
    while (!prompt.isEmpty() && QStringLiteral(" .!?¿¡！？。").contains(prompt.back()))
        prompt.chop(1);
    if (prompt.startsWith(u'¿')) prompt.remove(0, 1);
    static const QSet<QString> titles{
        "WHAT'S THIS TRACK CALLED", "WHAT IS THIS TRACK CALLED", "HOE HEET DEZE HIT",
        "WHAT IS THIS SONG CALLED", "WHAT IS THE TITLE OF THIS SONG", "WHAT'S THE TITLE OF THIS SONG",
        "CAN YOU NAME THIS HIT", "NAME THIS SONG", "NAME THIS TUNE", "WHAT'S THIS SONG CALLED",
        "JAKI TYTUŁ NOSI TEN UTWÓR", "JAK BRZMI TYTUŁ TEJ PIOSENKI", "MOŻESZ PODAĆ TYTUŁ TEGO HITU",
        "JAKI TYTUŁ NOSI TA PIOSENKA", "JAK SE JMENUJE TATO PÍSEŇ", "КАК НАЗЫВАЕТСЯ ЭТА ПЕСНЯ",
        "QUEL EST LE TITRE DE CE MORCEAU", "QUEL EST LE TITRE DE CETTE CHANSON", "HOE HEET DIT NUMMER",
        "WIE HEISST DIESES LIED", "WIE HEISST DIESER SONG", "CÓMO SE LLAMA ESTA CANCIÓN",
        "COME SI INTITOLA QUESTA CANZONE", "COMO SE CHAMA ESTA CANÇÃO", "HVA HETER DENNE HITEN",
        "VAD HETER DEN HÄR LÅTEN", "HVAD HEDDER DENNE SANG", "MIKÄ ON TÄMÄN KAPPALEEN NIMI",
        "ΠΟΙΟΣ ΕΙΝΑΙ Ο ΤΙΤΛΟΣ ΑΥΤΟΥ ΤΟΥ ΤΡΑΓΟΥΔΙΟΥ", "KAKO SE ZOVE OVA PJESMA"};
    static const QSet<QString> artists{
        "WHO HAD A HIT WITH THIS SONG", "WHICH ARTIST HAD A HIT WITH THIS SONG", "CAN YOU NAME THE ARTIST",
        "WHO SINGS THIS SONG", "SPOT THE PERFORMER OF THIS HIT", "KTO JEST WYKONAWCĄ TEGO PRZEBOJU",
        "MOŻESZ NAZWAĆ TEGO ARTYSTĘ", "WSKAŻ JEDNEGO Z WYKONAWCÓW TEGO PRZEBOJU", "KTO WYKONUJE TEN UTWÓR",
        "KDO USPĚL S TOUTO PÍSNÍ", "ODHALTE INTERPRETA TOHOTO HITU", "КТО ИСПОЛНЯЕТ ЭТУ ПЕСНЮ",
        "НАЗОВИТЕ ИСПОЛНИТЕЛЯ ПЕСНИ", "QUI INTERPRÈTE CETTE CHANSON", "QUI A FAIT UN TABAC AVEC CETTE CHANSON",
        "WIE HAD EEN HIT MET DIT NUMMER", "WER SINGT DIESES LIED", "QUIÉN CANTA ESTA CANCIÓN",
        "CHI CANTA QUESTA CANZONE", "QUEM CANTA ESTA CANÇÃO", "HVEM SYNGER DENNE SANGEN",
        "VEM SJUNGER DEN HÄR LÅTEN", "HVEM SYNGER DENNE SANG", "KUKA ESITTÄÄ TÄMÄN KAPPALEEN",
        "ΠΟΙΟΣ ΤΡΑΓΟΥΔΑΕΙ ΑΥΤΟ ΤΟ ΤΡΑΓΟΥΔΙ", "TKO PJEVA OVU PJESMU"};
    // Quiz TV and Quiz World vary the description of the same task for
    // individual tracks. Require an identification request and a song noun.
    static const QRegularExpression titlePattern(QStringLiteral(
        "^(?:(?:WHAT(?:'S| IS) THE (?:TITLE|NAME) OF THIS|NAME THIS) .{0,52}(?:SONG|HIT|TUNE|TRACK|BALLAD|CLASSIC)"
        "|(?:JAKI TYTUŁ NOSI (?:TA|TEN)|JAK BRZMI TYTUŁ (?:TEJ|TEGO)) .{0,40}"
        "(?:PIOSENK[AI]|UTWÓR|UTWORU|PRZEBÓJ|PRZEBOJU|KAWAŁEK|BALLAD[AY]|HIT|HITU|KLASYK)(?: .{1,32})?"
        "|QUEL EST LE TITRE DE CE(?:TTE)? .{0,42}(?:TUBE|CHANSON|MORCEAU|TITRE)"
        "|WIE HEISST DIESE[RS] .{0,42}(?:HIT|LIED|SONG|TITEL)(?: AUS DEM JAHR [0-9]{4})?"
        "|CUÁL ES EL TÍTULO DE EST[AE] .{0,42}(?:ÉXITO|TEMA|CANCIÓN|BALADA)"
        "|QUAL È IL TITOLO DI QUEST[AO] .{0,42}(?:BRANO|CANZONE|SUCCESSO)"
        "|QUAL É O TÍTULO DEST[AE] .{0,42}(?:CANÇÃO|MÚSICA|ÊXITO)"
        "|HOE HEET DIT .{0,42}NUMMER)$"));
    static const QRegularExpression artistPattern(QStringLiteral(
        "^(?:WHO (?:SANG|SINGS|PERFORMS|PERFORMED|CHARTED WITH|HAD A HIT WITH) THIS .{0,42}(?:SONG|TRACK|HIT|TUNE)"
        "|(?:WHO'S THIS|WHO ARE THESE) .{0,40}(?:SINGER|BAND|ROCKERS|POP STAR|POPSTAR|DUO|GROUP)"
        "|KTO (?:ŚPIEWA|WYKONUJE) (?:TEN|TĘ) .{0,42}(?:UTWÓR|PIOSENKĘ|PRZEBÓJ|HIT)"
        "|(?:À QUI|À QUEL GROUPE) DOIT-ON CE (?:TITRE|TUBE|MORCEAU))$"));
    if (titles.contains(prompt) || titlePattern.match(prompt).hasMatch()) extra["round_type"] = "NameThatTune";
    else if (artists.contains(prompt) || artistPattern.match(prompt).hasMatch()) extra["round_type"] = "NameThatArtist";
}

QuestionContentType Question::contentType() const {
    if (!video.isEmpty())
        return QuestionContentType::Video;
    if (!image.isEmpty())
        return QuestionContentType::Picture;
    auto kind = QuestionContentType::Text;
    for (const auto &entry : sourceMedia()) {
        const auto type = entry.toObject().value("type");
        if (type == 2 || type == "ps2-video" || type == "psp-video")
            return QuestionContentType::Video;
        if (type == 3 || type == "ps2-picture" || type == "psp-picture")
            kind = QuestionContentType::Picture;
    }
    return kind;
}
bool Question::hasUnresolvedMusic() const {
    return music.isEmpty() ? !sourceMusic().isEmpty() : !QFileInfo(music).isFile();
}
bool Question::hasUnresolvedVisualMedia() const {
    if (answerImages.size() == 4 &&
        (extra.contains("source_answer_group") || translations.value(language).toObject().contains("source_answer_group")) &&
        std::any_of(answerImages.cbegin(), answerImages.cend(), [](const QString &p) { return !QFileInfo(p).isFile(); }))
        return true;
    if (!image.isEmpty() || !video.isEmpty())
        return false;
    const auto refs = sourceMedia();
    return std::any_of(refs.cbegin(), refs.cend(), [](const auto &entry) {
        return !isMusicReference(entry.toObject()["type"]);
    });
}
bool Question::hasUnresolvedSourceMedia() const {
    return hasUnresolvedMusic() || hasUnresolvedVisualMedia();
}
void Question::setCorrectAnswers(int mask) {
    mask &= 15;
    if (!mask)
        mask = 1 << std::clamp(correct, 0, 3);
    for (int i = 0; i < 4; ++i)
        if ((mask >> i) & 1) {
            correct = i;
            break;
        }
    correctMask = (mask & (mask - 1)) ? mask : 0;
}
// Quiz TV sometimes gives a single correct answer in All That Apply.
// Older projects also retain the original round filename.
bool Question::allThatApply() const {
    if (pictureAnswers() || !classicRound().isEmpty())
        return false;
    if (multipleCorrect() || extra["round_type"].toString() == "AllThatApply")
        return true;
    const auto localized = translations.value(language).toObject();
    const auto round = localized.value("source_round").toString(extra["source_round"].toString());
    return round.endsWith("_allthatapply", Qt::CaseInsensitive);
}

bool Question::includedIn(const QString &code) const {
    return includedLanguages.isEmpty() || includedLanguages.contains(code);
}
void Question::resolveSharedMedia() {
    for (const auto &[field, member] : mediaFields)
        if ((this->*member).isEmpty())
            (this->*member) = sharedMedia.value(field).toString();
}
QStringList Question::problems() const {
    QStringList out;
    const auto classic = classicRound();
    if (!classic.isEmpty()) {
        const int lastAnswer = classic == "TopRank" ? 0 : (revealRound() || choiceRound() || musicRound()) ? 3 : 1;
        if (pictureAnswers() || multipleCorrect() || correct > lastAnswer)
            out << QCoreApplication::translate("Document", "Nieprawidłowa kolejność lub odpowiedź dla rundy klasycznej.");
        if (revealRound() && (image.isEmpty() || !video.isEmpty()))
            out << classic + " · " + QCoreApplication::translate("Document", "Wybierz obraz.");
        if (classic == "Globetrotter" && topic.trimmed().isEmpty())
            out << QCoreApplication::translate("Document", "Wpisz kraj lub miasto.");
        if (classic == "HigherLower" && (image.isEmpty() || !video.isEmpty()))
            out << QCoreApplication::translate("Document", "Runda „Przegrany odpada” wymaga obrazu z parą zdjęć.");
    }
    if (text.trimmed().isEmpty())
        out << QCoreApplication::translate("Document", "Wpisz treść pytania.");
    if (pictureAnswers()) {
        if (answerImages.size() != 4 ||
            std::any_of(answerImages.begin(), answerImages.end(),
                        [](const QString &a) { return a.isEmpty() || !QFileInfo::exists(a); }))
            out << QCoreApplication::translate("Document", "Przypisz cztery obrazki odpowiedzi.");
        if (multipleCorrect())
            out << QCoreApplication::translate(
                "Document", "Pytanie z obrazkami w odpowiedziach może mieć tylko jedną poprawną odpowiedź.");
        if (!image.isEmpty() || !video.isEmpty())
            out << QCoreApplication::translate(
                "Document", "Pytanie z obrazkami w odpowiedziach nie może mieć własnego obrazka ani filmu.");
    } else if (answers.size() != 4 || std::any_of(answers.begin(), answers.end(),
                                                  [](const QString &a) { return a.trimmed().isEmpty(); }))
        out << QCoreApplication::translate("Document", "Uzupełnij cztery odpowiedzi.");
    if (correct < 0 || correct >= answers.size())
        out << QCoreApplication::translate("Document", "Wskaż poprawną odpowiedź.");
    QSet<QString> seen;
    for (const auto &a : pictureAnswers() ? QStringList() : answers) {
        const auto key = a.simplified().toCaseFolded();
        if (!key.isEmpty() && seen.contains(key)) {
            out << QCoreApplication::translate("Document", "Odpowiedzi nie mogą się powtarzać.");
            break;
        }
        seen.insert(key);
    }
    if (video.isEmpty() && !image.isEmpty() && !QFileInfo::exists(image))
        out << QCoreApplication::translate("Document", "Nie znaleziono obrazka.");
    if (!speech.isEmpty() && !QFileInfo::exists(speech))
        out << QCoreApplication::translate("Document", "Nie znaleziono nagrania.");
    if ((classic == "WatchIt" && video.isEmpty()) || (!video.isEmpty() && !QFileInfo::exists(video)))
        out << QCoreApplication::translate("Document", "Nie znaleziono filmu.");
    if (hasUnresolvedMusic() || (musicRound() && classic != "WatchIt" && music.isEmpty()))
        out << QCoreApplication::translate("Document", "Brakuje klipu muzycznego do pytania.");
    if (hasUnresolvedVisualMedia())
        out << QCoreApplication::translate("Document",
                                           "Pytanie korzysta z nierozwiązanych mediów z gry. Przypisz obrazek lub film.");
    return out;
}
QJsonObject Question::localized(const QString &baseDir) const {
    auto o = translations[language].toObject();
    o["question"] = text;
    o["answers"] = QJsonArray::fromStringList(answers);
    o["correct_index"] = correct;
    o.remove("correct");
    if (correctMask) {
        QJsonArray indices;
        for (int i = 0; i < 4; ++i)
            if (isCorrect(i))
                indices << i;
        o["correct_indices"] = indices;
    } else
        o.remove("correct_indices"); // Single-answer projects stay byte-identical.
    if (answerImages.isEmpty())
        o.remove("answer_images");
    else {
        QJsonArray images;
        for (const auto &path : answerImages)
            images << persistedPath(path, baseDir);
        o["answer_images"] = images;
    }
    o["topic"] = topic;
    o["image"] = persistedPath(image, baseDir);
    o["speech"] = persistedPath(speech, baseDir);
    if (video.isEmpty())
        o.remove("video"); // Older projects stay byte-identical.
    else
        o["video"] = persistedPath(video, baseDir);
    if (music.isEmpty())
        o.remove("music");
    else
        o["music"] = persistedPath(music, baseDir);
    o["tts_text"] = ttsText;
    if (pronounce.isEmpty())
        o.remove("pronounce");
    else
        o["pronounce"] = pronounce;
    return o;
}
QStringList Question::languages() const {
    auto codes = translations.keys();
    for (const auto &code : includedLanguages)
        if (!codes.contains(code))
            codes << code;
    if (!codes.contains(language))
        codes << language;
    codes.sort();
    return codes;
}
QStringList Question::sourceCategoryPath() const {
    if (source.isEmpty() || source == "Własne" || source == "JSON")
        return {};
    QStringList path;
    auto original = extra["source_category_labels"].toObject().value(language);
    if (!original.isArray())
        original = extra["source_category_path"];
    if (original.isArray()) {
        for (const auto &part : original.toArray())
            if (const auto name = part.toString().trimmed(); !name.isEmpty())
                path << name;
    } else if (!category.isEmpty() && category != "Bez kategorii") {
        path << category;
    }
    // An imported question can be assigned even if its game supplied no section.
    if (path.isEmpty())
        path << QString();
    return path;
}
void Question::switchLanguage(const QString &code) {
    if (language == code)
        return;
    translations[language] = localized();
    const auto next = translations[code].toObject();
    language = code;
    loadLocalized(next);
}
void Question::loadLocalized(const QJsonObject &next) {
    text = next["question"].toString();
    answers.clear();
    const auto nextAnswers = next["answers"].toArray();
    for (int i = 0; i < 4; ++i)
        answers << (i < nextAnswers.size() ? nextAnswers[i].toString() : QString());
    correct = next["correct_index"].toInt();
    loadAnswerExtras(next);
    topic = next["topic"].toString();
    image = next["image"].toString();
    speech = next["speech"].toString();
    video = next["video"].toString();
    music = next["music"].toString();
    ttsText = next["tts_text"].toString();
    pronounce = next["pronounce"].toObject();
}
void Question::loadAnswerExtras(const QJsonObject &value) {
    int mask = 0;
    for (const auto &index : value["correct_indices"].toArray())
        mask |= 1 << index.toInt();
    correctMask = 0;
    if (mask)
        setCorrectAnswers(mask);
    answerImages.clear();
    for (const auto &path : value["answer_images"].toArray())
        answerImages << path.toString();
}
QJsonObject Question::json(const QString &baseDir) const {
    QJsonObject o = extra;
    if (!translations.isEmpty())
        o.remove("source_media");
    // A loaded project also has a snapshot of the old active language in extra.
    // Optional keys omitted by localized() must not survive from that snapshot.
    for (const auto *key : {"correct", "correct_indices", "answer_images", "video", "music", "pronounce"})
        o.remove(key);
    const auto active = localized(baseDir);
    for (auto it = active.constBegin(); it != active.constEnd(); ++it)
        o[it.key()] = it.value();
    auto variants = translations;
    for (auto it = variants.begin(); it != variants.end(); ++it) {
        auto v = it.value().toObject();
        v["image"] = persistedPath(v["image"].toString(), baseDir);
        v["speech"] = persistedPath(v["speech"].toString(), baseDir);
        if (v.contains("video"))
            v["video"] = persistedPath(v["video"].toString(), baseDir);
        if (v.contains("music"))
            v["music"] = persistedPath(v["music"].toString(), baseDir);
        if (v.contains("answer_images")) {
            QJsonArray images;
            for (const auto &path : v["answer_images"].toArray())
                images << persistedPath(path.toString(), baseDir);
            v["answer_images"] = images;
        }
        it.value() = v;
    }
    variants[language] = active;
    o["translations"] = variants;
    o.remove("included_languages");
    o.remove("shared_media");
    if (!includedLanguages.isEmpty())
        o["included_languages"] = QJsonArray::fromStringList(includedLanguages);
    if (!sharedMedia.isEmpty()) {
        auto paths = sharedMedia;
        for (auto it = paths.begin(); it != paths.end(); ++it)
            it.value() = persistedPath(it.value().toString(), baseDir);
        o["shared_media"] = paths;
    }
    o["language"] = language;
    o["id"] = id;
    o["difficulty"] = difficulty;
    o["category_name"] = category;
    o["subject"] = subjectId;
    o["category"] = categoryId;
    o.remove("also_in");
    if (!alsoIn.isEmpty()) {
        QJsonArray pairs;
        for (const auto &[alsoSubject, alsoCategory] : alsoIn)
            pairs.append(QJsonObject{{"subject", alsoSubject}, {"category", alsoCategory}});
        o["also_in"] = pairs;
    }
    o["source"] = source;
    return o;
}
QVector<QPair<int, int>> cleanAlsoIn(const QVector<QPair<int, int>> &pairs, int subject, int category) {
    QVector<QPair<int, int>> out;
    QSet<QPair<int, int>> seen;
    for (const auto &pair : pairs)
        if (pair.first > 0 && pair.second > 0 && pair.first != pair.second &&
            pair != qMakePair(subject, category) && !seen.contains(pair)) {
            seen.insert(pair);
            out << pair;
        }
    return out;
}
QVector<QPair<int, int>> alsoInFromJson(const QJsonValue &value) {
    QVector<QPair<int, int>> out;
    for (const auto &item : value.toArray()) {
        const auto o = item.toObject();
        out << qMakePair(o["subject"].toInt(), o["category"].toInt());
    }
    return out;
}
QStringList Document::languages() const {
    QSet<QString> codes{language};
    for (const auto &code : languageCodes)
        codes.insert(code);
    for (const auto &q : questions)
        for (const auto &code : q.languages())
            codes.insert(code);
    auto list = codes.values();
    list.sort();
    return list;
}
void Document::switchLanguage(const QString &code) {
    if (!languageCodes.contains(language))
        languageCodes << language;
    if (!languageCodes.contains(code))
        languageCodes << code;
    for (auto &q : questions)
        q.switchLanguage(code);
    titles[language] = title;
    if (description.isEmpty())
        descriptions.remove(language);
    else
        descriptions[language] = description;
    // A language without its own title keeps the current one until renamed.
    title = titles.value(code).toString(title);
    description = descriptions.value(code).toString();
    language = code;
    refreshCategoryNames();
}
const CustomCategory *Document::customCategory(int id) const {
    for (const auto &c : categories)
        if (c.id == id)
            return &c;
    return nullptr;
}
QString Document::categoryLabel(int id) const {
    if (const auto *c = customCategory(id)) {
        const auto name = c->name(language);
        return name.isEmpty() ? QCoreApplication::translate("Document", "Kategoria bez nazwy") : name;
    }
    return categoryName(id);
}
void Document::refreshCategoryNames() {
    for (auto &q : questions)
        if (isCustomCategory(q.subjectId))
            q.category = categoryLabel(q.subjectId);
}
int nextCustomCategoryId(const Document &document) {
    int next = firstCustomCategory + 1;
    for (const auto &c : document.categories)
        next = std::max(next, c.id + 1);
    return next;
}
QMap<int, int> mergeCustomCategories(Document &into, const QVector<CustomCategory> &incoming) {
    QMap<int, int> remap;
    // Subjects first, so subcategories can find their merged parent.
    for (const bool subjects : {true, false})
        for (auto c : incoming) {
            if ((c.parent == 0) != subjects)
                continue;
            c.parent = c.parent ? remap.value(c.parent) : 0;
            const auto same = std::find_if(into.categories.begin(), into.categories.end(), [&](const auto &e) {
                return e.parent == c.parent &&
                       (c.sourceKey.isEmpty() ? e.sourceKey.isEmpty() && e.names == c.names : e.sourceKey == c.sourceKey);
            });
            if (same != into.categories.end()) {
                remap[c.id] = same->id;
                for (auto it = c.names.constBegin(); it != c.names.constEnd(); ++it)
                    if (!same->names.contains(it.key()))
                        same->names[it.key()] = it.value();
                continue;
            }
            if (into.categories.size() >= studio::maxPackCategories)
                throw std::runtime_error(
                    QCoreApplication::translate("Document", "Projekt może mieć najwyżej 499 kategorii własnych.")
                        .toStdString());
            const int id = nextCustomCategoryId(into);
            remap[c.id] = id;
            c.id = id;
            into.categories << c;
        }
    return remap;
}

static QString categorySourceKey(const QString &game, const QStringList &path) {
    auto array = QJsonArray::fromStringList(path);
    array.prepend(game);
    return QString::fromLatin1(QCryptographicHash::hash(
        QJsonDocument(array).toJson(QJsonDocument::Compact), QCryptographicHash::Sha256).toHex());
}

// Older projects used the interface language for generated PS2/PSP labels.
// Match by provenance, since the user may have reassigned or renamed a category.
static void refreshLegacyLabels(Document &document) {
    QHash<QString, CustomCategory *> generated;
    for (auto &category : document.categories)
        if (!category.sourceKey.isEmpty() && category.names.value(document.language) == category.sourceName)
            generated.insert(category.sourceKey, &category);
    for (auto &q : document.questions) {
        if (!q.id.startsWith("buzz-ps2:") && !q.id.startsWith("buzz-psp:"))
            continue;
        const auto section = q.extra.value("source_section_key").toString();
        const auto path = q.extra.value("source_category_path").toArray();
        if (section.isEmpty() || path.size() != 1 || !q.translations.contains(document.language))
            continue;
        const auto label = gameCategoryName(section, document.language);
        if (label == path.first().toString())
            continue;
        for (const auto &identity : {QStringList{section}, QStringList{section, QString()}}) {
            auto *category = generated.take(categorySourceKey(q.source, identity));
            if (category && category->sourceName == path.first().toString()) {
                category->names[document.language] = label;
                category->sourceName = label;
            }
        }
        q.extra["source_category_path"] = QJsonArray{label};
    }
}

int retainGameCategories(Document &document, qsizetype firstQuestion, const QString &sourceLanguage,
                         QStringList &warnings) {
    QHash<QString, int> bySource;
    for (const auto &category : std::as_const(document.categories))
        if (!category.sourceKey.isEmpty())
            bySource.insert(category.sourceKey, category.id);
    int nextId = nextCustomCategoryId(document);
    int kept = 0, unmapped = 0;
    const auto validName = [](const QString &originalName) {
        // Game packs use BMP text and the Studio category editor caps names at 40 characters.
        QString name;
        for (const QChar character : originalName.simplified()) {
            if (!character.isSurrogate() && character.unicode() != 0xfefe && character.unicode() != 0xfe00)
                name += character;
            if (name.size() == customCategoryNameLimit)
                break;
        }
        return name;
    };
    auto addCategory = [&](const QString &sourceKey, const QString &name, const QJsonObject &labels, int parent,
                           bool create) {
        if (const int id = bySource.value(sourceKey)) {
            auto &category = *std::find_if(document.categories.begin(), document.categories.end(),
                                           [id](const CustomCategory &c) { return c.id == id; });
            for (auto it = labels.constBegin(); it != labels.constEnd(); ++it) {
                const bool oldSourceLabel = category.sourceName == name && category.names.value(it.key()) == name;
                if (!category.names.contains(it.key()) || oldSourceLabel)
                    category.names[it.key()] = it.value();
            }
            if (category.sourceName == name && labels.contains(sourceLanguage))
                category.sourceName = labels.value(sourceLanguage).toString();
            return id;
        }
        if (!create)
            return 0;
        const int id = nextId++;
        document.categories << CustomCategory{id, parent, labels, sourceKey, labels.value(sourceLanguage).toString(name)};
        bySource.insert(sourceKey, id);
        return id;
    };
    for (qsizetype i = 0; i < document.questions.size(); ++i) {
        auto &question = document.questions[i];
        const bool refreshOnly = i < firstQuestion || question.extra["category_override"].toBool();
        const auto localized = question.extra["source_category_labels"].toObject();
        if (refreshOnly && localized.isEmpty())
            continue;
        if (question.extra["source_uses_quiz_world_categories"].toBool() && question.subjectId > 0 &&
            question.subjectId <= 999 && question.categoryId > 0 && question.categoryId <= 999 &&
            question.categoryId != question.subjectId) {
            if (!refreshOnly)
                ++kept;
            continue;
        }
        QStringList path;
        for (const auto &part : question.extra["source_pack_category_path"].toArray())
            if (!part.toString().isEmpty())
                path << part.toString();
        if (path.isEmpty())
            path = question.sourceCategoryPath();
        if (path.isEmpty())
            continue;
        if (!refreshOnly) {
            question.subjectId = question.categoryId = 0;
            question.extra["category_override"] = true;
        }
        if (path.first().isEmpty()) {
            if (!refreshOnly)
                ++unmapped;
            continue;
        }
        auto identity = path;
        for (const auto *field : {"source_subject_key", "source_section_key"})
            if (const auto value = question.extra.value(field).toString(); !value.isEmpty())
                identity[0] = value;
        if (path.size() > 1)
            if (const auto value = question.extra.value("source_category_key").toString(); !value.isEmpty())
                identity[1] = value;
        const auto subjectKey = categorySourceKey(question.source, identity.first(1));
        auto childIdentity = identity;
        if (childIdentity.size() == 1)
            childIdentity << QString();
        const auto childKey = categorySourceKey(question.source, childIdentity);
        const int needed = !bySource.contains(subjectKey) + !bySource.contains(childKey);
        const auto subjectName = validName(path.first());
        const auto childName = validName(path.size() > 1 ? path.mid(1).join(" / ") : path.first());
        if (subjectName.isEmpty() || childName.isEmpty() ||
            (!refreshOnly && (document.categories.size() + needed > studio::maxPackCategories || nextId + needed > 100000))) {
            if (!refreshOnly)
                ++unmapped;
            continue;
        }
        QJsonObject subjectLabels{{sourceLanguage, subjectName}}, childLabels{{sourceLanguage, childName}};
        for (auto it = localized.constBegin(); it != localized.constEnd(); ++it) {
            QStringList parts;
            const auto names = it.value().toArray();
            for (qsizetype n = 0; n < path.size() && n < names.size(); ++n)
                parts << names[n].toString();
            if (parts.size() != path.size())
                continue;
            const auto subject = validName(parts.first());
            const auto child = validName(parts.size() > 1 ? parts.mid(1).join(" / ") : parts.first());
            if (!subject.isEmpty() && !child.isEmpty()) {
                subjectLabels[it.key()] = subject;
                childLabels[it.key()] = child;
            }
        }
        const int subject = addCategory(subjectKey, subjectName, subjectLabels, 0, !refreshOnly);
        const int child = addCategory(childKey, childName, childLabels, subject, !refreshOnly);
        if (refreshOnly)
            continue;
        question.subjectId = subject;
        question.categoryId = child;
        ++kept;
    }
    document.refreshCategoryNames();
    if (unmapped)
        warnings << QCoreApplication::translate("Document",
            "Pytania bez przypisanej kategorii gry: %1. Brakuje nazwy źródłowej lub miejsca na kolejne kategorie.").arg(unmapped);
    return kept;
}

static QVector<CustomCategory> readCustomCategories(const QJsonValue &value) {
    auto invalid = [] {
        throw std::runtime_error(
            QCoreApplication::translate("Document", "Niepoprawna lista kategorii własnych.").toStdString());
    };
    if (value.isUndefined() || value.isNull())
        return {};
    if (!value.isArray() || value.toArray().size() > studio::maxPackCategories)
        invalid();
    QVector<CustomCategory> out;
    QSet<int> subjects, ids;
    QSet<QString> sourceKeys;
    for (const auto &v : value.toArray()) {
        const auto o = v.toObject();
        CustomCategory c{o["id"].toInt(), o["parent"].toInt(), o["names"].toObject(),
                         o["source_key"].toString(), o["source_name"].toString()};
        if (!isCustomCategory(c.id) || c.id > 99999 || ids.contains(c.id))
            invalid();
        if (c.sourceName.size() > customCategoryNameLimit ||
            (!c.sourceKey.isEmpty() && (c.sourceKey.size() != 64 || sourceKeys.contains(c.sourceKey))))
            invalid();
        if (!c.sourceKey.isEmpty())
            sourceKeys.insert(c.sourceKey);
        for (auto it = c.names.constBegin(); it != c.names.constEnd(); ++it)
            if (!it.value().isString() || it.value().toString().size() > customCategoryNameLimit)
                invalid();
        ids.insert(c.id);
        if (!c.parent)
            subjects.insert(c.id);
        out << c;
    }
    for (const auto &c : out)
        if (c.parent && !subjects.contains(c.parent))
            invalid();
    return out;
}
static QJsonObject readLocalized(QJsonObject o, const QString &baseDir) {
    if (!o["question"].isString() || !o["answers"].isArray() || o["answers"].toArray().size() != 4)
        throw std::runtime_error(
            QCoreApplication::translate("Document",
                                        "Wymagana treść i cztery odpowiedzi w każdej wersji językowej.")
                .toStdString());
    for (const auto &answer : o["answers"].toArray())
        if (!answer.isString())
            throw std::runtime_error(
                QCoreApplication::translate("Document", "Odpowiedź nie jest tekstem.").toStdString());
    const auto correct = o.contains("correct_index") ? o["correct_index"]
                         : o.contains("correct")     ? o["correct"]
                                                     : QJsonValue(0);
    if (!correct.isDouble() || correct.toDouble() != correct.toInt() || correct.toInt() < 0 ||
        correct.toInt() > 3)
        throw std::runtime_error(
            QCoreApplication::translate("Document", "Poprawna odpowiedź musi mieć indeks 0–3.")
                .toStdString());
    o["correct_index"] = correct;
    o.remove("correct");
    if (o.contains("correct_indices")) {
        int mask = 0;
        for (const auto &index : o["correct_indices"].toArray()) {
            if (!index.isDouble() || index.toDouble() != index.toInt() || index.toInt() < 0 || index.toInt() > 3)
                throw std::runtime_error(
                    QCoreApplication::translate("Document", "Poprawna odpowiedź musi mieć indeks 0–3.")
                        .toStdString());
            mask |= 1 << index.toInt();
        }
        if (!((mask >> correct.toInt()) & 1))
            throw std::runtime_error(
                QCoreApplication::translate("Document",
                                            "Lista poprawnych odpowiedzi musi zawierać correct_index.")
                    .toStdString());
        if (!(mask & (mask - 1)))
            o.remove("correct_indices");
    }
    if (o.contains("answer_images")) {
        const auto images = o["answer_images"].toArray();
        if (images.size() != 4)
            throw std::runtime_error(
                QCoreApplication::translate("Document", "Wymagane są cztery obrazki odpowiedzi.").toStdString());
        QJsonArray resolved;
        for (const auto &path : images) {
            if (!path.isString())
                throw std::runtime_error(
                    QCoreApplication::translate("Document", "Wymagane są cztery obrazki odpowiedzi.")
                        .toStdString());
            resolved << localPath(path.toString(), baseDir);
        }
        o["answer_images"] = resolved;
    }
    o["image"] = localPath(o["image"].toString(), baseDir);
    o["speech"] = localPath(o["speech"].toString(), baseDir);
    if (o.contains("video"))
        o["video"] = localPath(o["video"].toString(), baseDir);
    if (o.contains("music"))
        o["music"] = localPath(o["music"].toString(), baseDir);
    if (o["tts_text"].toString().isEmpty() && o["say"].isString())
        o["tts_text"] = o["say"].toString();
    if (o.contains("pronounce")) {
        QJsonObject cleaned;
        if (o["pronounce"].isObject()) {
            const auto raw = o["pronounce"].toObject();
            for (auto it = raw.constBegin(); it != raw.constEnd(); ++it) {
                const auto k = it.key().trimmed();
                const auto v = it.value().toString().trimmed();
                if (!k.isEmpty() && !v.isEmpty())
                    cleaned[k] = v;
            }
        } else if (o["pronounce"].isString()) {
            const auto parts = o["pronounce"].toString().split(QRegularExpression("[;\r\n]+"), Qt::SkipEmptyParts);
            for (const auto &part : parts) {
                const auto eq = part.indexOf('=');
                if (eq > 0) {
                    const auto k = part.left(eq).trimmed();
                    const auto v = part.mid(eq + 1).trimmed();
                    if (!k.isEmpty() && !v.isEmpty())
                        cleaned[k] = v;
                }
            }
        }
        if (cleaned.isEmpty())
            o.remove("pronounce");
        else
            o["pronounce"] = cleaned;
    }
    return o;
}
static QString idString(const QJsonValue &v) {
    return v.isString() ? v.toString() : (v.isDouble() ? QString::number(v.toDouble(), 'f', 0) : QString());
}
static void addQuestion(LoadResult &out, Question q, QSet<QString> &ids, int row) {
    if (q.id.isEmpty())
        q.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    if (ids.contains(q.id))
        throw std::runtime_error(
            QCoreApplication::translate("Document", "Pytanie %1: powtórzony identyfikator %2.")
                .arg(row)
                .arg(q.id)
                .toStdString());
    ids.insert(q.id);
    out.document.questions.append(std::move(q));
}
LoadResult parseJson(const QByteArray &bytes, const QString &baseDir, const QString &requestedLanguage) {
    LoadResult out;
    try {
        QJsonParseError parseError;
        const auto doc = QJsonDocument::fromJson(bytes, &parseError);
        if (parseError.error != QJsonParseError::NoError)
            throw std::runtime_error(
                QCoreApplication::translate("Document", "Niepoprawny JSON: %1 (bajt %2).")
                    .arg(parseError.errorString())
                    .arg(parseError.offset)
                    .toStdString());
        if (!doc.isObject() && !doc.isArray())
            throw std::runtime_error(
                QCoreApplication::translate("Document", "Oczekiwano projektu lub tablicy pytań.")
                    .toStdString());
        const auto root = doc.object();
        if (root.contains("format") && root["format"].toString() != "buzz-question-studio")
            throw std::runtime_error(
                QCoreApplication::translate("Document", "Nieznany format projektu.").toStdString());
        const int version = root["version"].toInt();
        if (root.contains("format") && (version < 1 || version > 3))
            throw std::runtime_error(
                QCoreApplication::translate("Document",
                                            "Ta wersja projektu nie jest obsługiwana. Zaktualizuj aplikację.")
                    .toStdString());
        if (!doc.isArray() && !root["questions"].isArray())
            throw std::runtime_error(
                QCoreApplication::translate("Document", "Brak tablicy questions.").toStdString());
        out.document.rootExtra = root;
        out.document.rootExtra.remove("questions");
        const auto pack = root["pack"].toObject();
        out.document.packExtra = pack;
        out.document.title = pack["title"].toString(QStringLiteral("Zaimportowana paczka"));
        out.document.description = pack["description"].toString();
        out.document.titles = pack["titles"].toObject();
        out.document.descriptions = pack["descriptions"].toObject();
        out.document.categories = readCustomCategories(pack["categories"]);
        for (const char *key : {"titles", "descriptions", "categories"})
            out.document.packExtra.remove(key);
        out.document.language = languageCode(pack["language"].toString("pl"));
        if (out.document.language.isEmpty())
            throw std::runtime_error(
                QCoreApplication::translate("Document", "Niepoprawny kod języka paczki.").toStdString());
        for (const auto &v : pack["languages"].toArray()) {
            const auto code = languageCode(v.toString());
            if (code.isEmpty())
                throw std::runtime_error(
                    QCoreApplication::translate("Document", "Niepoprawny kod języka paczki.").toStdString());
            if (!out.document.languageCodes.contains(code))
                out.document.languageCodes << code;
        }
        const auto list = doc.isArray() ? doc.array() : root["questions"].toArray();
        if (list.size() > 100000)
            throw std::runtime_error(
                QCoreApplication::translate("Document", "Projekt przekracza limit 100 000 pytań.")
                    .toStdString());
        QSet<QString> sourceCodes;
        for (const auto &v : list) {
            const auto o = v.toObject();
            const auto langs = o["langs"].toObject();
            for (auto it = langs.constBegin(); it != langs.constEnd(); ++it)
                sourceCodes.insert(languageCode(it.key()));
        }
        sourceCodes.remove(QString());
        QString targetLanguage =
            requestedLanguage.isEmpty() ? out.document.language : languageCode(requestedLanguage);
        if (targetLanguage.isEmpty())
            throw std::runtime_error(
                QCoreApplication::translate("Document", "Niepoprawny kod języka importu.").toStdString());
        if (!root.contains("format") && !sourceCodes.isEmpty() && requestedLanguage.isEmpty())
            targetLanguage = preferredLanguage(sourceCodes.values());
        QSet<QString> ids, availableCodes;
        availableCodes.unite(sourceCodes);
        if (root.contains("format") || sourceCodes.isEmpty())
            availableCodes.insert(out.document.language);
        for (const auto &code : out.document.languageCodes)
            availableCodes.insert(code);
        int missing = 0, skipped = 0;
        for (int i = 0; i < list.size(); ++i) {
            if (!list[i].isObject())
                throw std::runtime_error(
                    QCoreApplication::translate("Document", "Pytanie %1 nie jest obiektem.")
                        .arg(i + 1)
                        .toStdString());
            const auto o = list[i].toObject();
            if (!root.contains("format") && o["langs"].isObject()) {
                out.gameImport = true;
                const auto variants = o["langs"].toObject();
                bool present = false;
                for (auto it = variants.constBegin(); it != variants.constEnd(); ++it)
                    present |= languageCode(it.key()) == targetLanguage;
                if (!present) {
                    ++skipped;
                    continue;
                }
            }
            Question q = newQuestion();
            q.extra = o;
            q.language = languageCode(o["language"].toString(out.document.language));
            if (q.language.isEmpty())
                throw std::runtime_error(
                    QCoreApplication::translate("Document", "Niepoprawny kod języka pytania.").toStdString());
            q.id = idString(o["id"]);
            q.subjectId = o["subject"].toInt();
            q.categoryId = o["category"].toInt();
            const auto additional = alsoInFromJson(o["also_in"]);
            if ((o.contains("also_in") && !o["also_in"].isArray()) ||
                std::any_of(additional.cbegin(), additional.cend(), [](const auto &pair) {
                    return pair.first <= 0 || pair.second <= 0 || pair.first == pair.second;
                }))
                throw std::runtime_error(
                    QCoreApplication::translate("Document", "Pytanie %1: niepoprawne pole also_in.")
                        .arg(i + 1).toStdString());
            q.alsoIn = cleanAlsoIn(additional, q.subjectId, q.categoryId);
            q.extra.remove("also_in");
            q.category = o["category_name"].toString(
                o["category"].isString() ? o["category"].toString()
                                         : categoryName(q.subjectId ? q.subjectId : q.categoryId));
            q.difficulty = o["difficulty"].toInt(2);
            if (q.difficulty < 1 || q.difficulty > 3)
                throw std::runtime_error(
                    QCoreApplication::translate("Document", "Pytanie %1: trudność musi wynosić 1–3.")
                        .arg(i + 1)
                        .toStdString());
            auto t = o;
            if (o.contains("translations") && !o["translations"].isObject())
                throw std::runtime_error(
                    QCoreApplication::translate("Document", "Niepoprawny lub powtórzony język tłumaczenia.")
                        .toStdString());
            auto variants = o["translations"].toObject();
            if (variants.isEmpty() && o["source_languages"].isObject())
                variants = o["source_languages"].toObject();
            if (!root.contains("format") && o["langs"].isObject()) {
                const auto langs = o["langs"].toObject();
                variants = langs;
                const auto firstKey = preferredLanguage(langs.keys());
                q.language = languageCode(firstKey);
                // KiP pictures are shared; voice references remain per-language metadata.
                for (auto it = variants.begin(); it != variants.end(); ++it) {
                    auto variant = it.value().toObject();
                    if (!variant.contains("image"))
                        variant["image"] = o["image"];
                    it.value() = variant;
                }
                t = variants[firstKey].toObject();
                q.extra["import_language"] = targetLanguage;
                q.source = "Knowledge Is Power";
                q.extra.remove("langs");
                const auto path = o["category"].toArray();
                QStringList names;
                for (const auto &v : path)
                    if (!v.toString().isEmpty())
                        names << v.toString();
                q.category = names.isEmpty() ? QStringLiteral("Bez kategorii") : names.last();
                q.extra["source_category_path"] = QJsonArray::fromStringList(names);
                q.difficulty = o["difficulty"].isString() ? (o["difficulty"] == "EASY"     ? 1
                                                             : o["difficulty"] == "EXPERT" ? 3
                                                                                           : 2)
                                                          : q.difficulty;
            } else
                q.source = o["source"].toString(QStringLiteral("JSON"));
            // Migrate Studio 0.1 Buzz identities to a game/version namespace.
            // Language imports may merge only the same source question.
            if (q.id.startsWith("buzz:") && q.id.count(':') == 2) {
                if (q.source == "Buzz! Quiz TV")
                    q.id = "buzz:1002:" + q.id.mid(5);
                else if (q.source == "Buzz! Quiz World")
                    q.id = "buzz:1003:" + q.id.mid(5);
            }
            if (version == 3 && root.contains("format")) {
                if (o.contains("included_languages") && !o["included_languages"].isArray())
                    throw std::runtime_error(
                        QCoreApplication::translate("Document", "Niepoprawna lista języków pytania.").toStdString());
                for (const auto &value : o["included_languages"].toArray()) {
                    const auto code = languageCode(value.toString());
                    if (code.isEmpty() || q.includedLanguages.contains(code))
                        throw std::runtime_error(
                            QCoreApplication::translate("Document", "Niepoprawna lista języków pytania.").toStdString());
                    q.includedLanguages << code;
                    availableCodes.insert(code);
                }
                const auto shared = o["shared_media"].toObject();
                for (const auto &media : Question::mediaFields) {
                    const auto path = localPath(shared[media.first].toString(), baseDir);
                    if (!path.isEmpty())
                        q.sharedMedia[media.first] = path;
                }
            }
            q.extra.remove("included_languages");
            q.extra.remove("shared_media");
            q.extra.remove("translations");
            q.extra.remove("source_languages");
            for (auto it = variants.constBegin(); it != variants.constEnd(); ++it) {
                const auto code = languageCode(it.key());
                if (code.isEmpty() || q.translations.contains(code))
                    throw std::runtime_error(QCoreApplication::translate(
                                                 "Document", "Niepoprawny lub powtórzony język tłumaczenia.")
                                                 .toStdString());
                q.translations[code] = readLocalized(it.value().toObject(), baseDir);
                availableCodes.insert(code);
            }
            t = readLocalized(t, baseDir);
            q.text = t["question"].toString();
            q.answers.clear();
            for (const auto &answer : t["answers"].toArray()) {
                if (!answer.isString())
                    throw std::runtime_error(
                        QCoreApplication::translate("Document", "Pytanie %1: odpowiedź nie jest tekstem.")
                            .arg(i + 1)
                            .toStdString());
                q.answers << answer.toString();
            }
            q.correct = t["correct_index"].toInt();
            q.loadAnswerExtras(t);
            q.topic = t["topic"].toString();
            q.ttsText = t["tts_text"].toString();
            q.pronounce = t["pronounce"].toObject();
            q.image = t["image"].toString();
            q.speech = t["speech"].toString();
            q.video = t["video"].toString();
            q.music = t["music"].toString();
            if (root["version"].toInt(1) <= 1 && q.extra["source_media"].isArray() &&
                !q.translations[q.language].toObject().contains("source_media")) {
                auto localized = q.translations[q.language].toObject();
                localized["source_media"] = q.extra["source_media"];
                q.translations[q.language] = localized;
            }
            availableCodes.insert(q.language);
            if (q.language != targetLanguage && !q.translations.contains(targetLanguage)) {
                if (!root.contains("format")) {
                    ++skipped;
                    continue;
                }
                if (q.includedIn(targetLanguage))
                    ++missing;
            }
            q.switchLanguage(targetLanguage);
            addQuestion(out, std::move(q), ids, i + 1);
        }
        if (!requestedLanguage.isEmpty() && !availableCodes.contains(targetLanguage))
            throw std::runtime_error(
                QCoreApplication::translate("Document", "Źródło nie zawiera wybranego języka.")
                    .toStdString());
        out.document.language = targetLanguage;
        out.document.title = out.document.titles.value(targetLanguage).toString(out.document.title);
        out.document.description =
            out.document.descriptions.value(targetLanguage).toString(out.document.description);
        refreshLegacyLabels(out.document);
        out.document.refreshCategoryNames();
        if (skipped)
            out.warnings << QCoreApplication::translate("Document", "Pominięto %1 pytań bez wersji %2.")
                                .arg(skipped)
                                .arg(targetLanguage);
        if (missing)
            out.warnings << QCoreApplication::translate(
                                "Document",
                                "%1 pytań nie ma wersji %2. Utworzono puste szkice; inne języki zachowano.")
                                .arg(missing)
                                .arg(targetLanguage);
    } catch (const std::exception &e) {
        out.error = QString::fromUtf8(e.what());
        out.document.questions.clear();
    }
    return out;
}
// A MyBuzz file contains text questions, not game resources. Route the
// validated rows through the same language and project handling as JSON.
static LoadResult importMyBuzz(QFile &file, const QString &language) {
    LoadResult failure;
    auto invalid = [&](int row) {
        failure.error = QCoreApplication::translate("Document", "Nieprawidłowy lub nieobsługiwany plik MyBuzz XML %1 (wiersz %2).")
            .arg(QFileInfo(file).fileName()).arg(row);
        return failure;
    };
    constexpr int limit = 8 * 1024 * 1024;
    const auto data = file.read(limit + 1);
    if (data.size() > limit || file.error() != QFileDevice::NoError)
        return invalid(0);
    QXmlStreamReader xml(data);
    QJsonArray rows;
    QString prompt, answer, mark;
    QJsonArray answers;
    int correct = -1;
    QStringList stack;
    while (!xml.atEnd()) {
        const auto token = xml.readNext();
        if (token == QXmlStreamReader::DTD || token == QXmlStreamReader::EntityReference)
            return invalid(xml.lineNumber());
        // Field contents are consumed by readElementText below. Any remaining
        // text inside a question would be silently dropped on import.
        if (xml.isCharacters() && !xml.isWhitespace() && stack.contains("question"))
            return invalid(xml.lineNumber());
        const auto name = xml.name().toString().toLower();
        if (xml.isStartElement()) {
            if (stack.size() >= 16) return invalid(xml.lineNumber());
            const auto parent = stack.isEmpty() ? QString() : stack.last();
            if (name == "round") {
                const auto type = xml.attributes().value("type");
                const auto version = xml.attributes().value("version");
                if ((!type.isEmpty() && type != u"standard") || (!version.isEmpty() && version != u"1.0") ||
                    stack.contains("question") || stack.contains("round"))
                    return invalid(xml.lineNumber());
            } else if (name == "question") {
                if (parent != "round" || rows.size() >= 10000) return invalid(xml.lineNumber());
                prompt.clear();
                answers = {};
                correct = -1;
            } else if (name == "answerset") {
                if (parent != "question" || !answers.isEmpty()) return invalid(xml.lineNumber());
            } else if (name == "answer") {
                if (parent != "answerset" || answers.size() >= 4) return invalid(xml.lineNumber());
                answer.clear();
                mark = xml.attributes().value("answercorrect").toString();
            } else if (name == "questiontext" || name == "answertext" || name == "answercorrect") {
                if (parent != (name == "questiontext" ? "question" : "answer"))
                    return invalid(xml.lineNumber());
                auto &field = name == "questiontext" ? prompt : name == "answertext" ? answer : mark;
                if (!field.isEmpty()) return invalid(xml.lineNumber());
                field = xml.readElementText().trimmed();
                if (field.isEmpty()) return invalid(xml.lineNumber());
                continue;
            } else if (stack.contains("question")) {
                return invalid(xml.lineNumber());
            }
            stack.append(name);
        } else if (xml.isEndElement()) {
            if (name == "answer") {
                if (answer.isEmpty()) return invalid(xml.lineNumber());
                const auto flag = mark.trimmed().toLower();
                if (flag == "1" || flag == "true") {
                    if (correct >= 0) return invalid(xml.lineNumber());
                    correct = answers.size();
                } else if (!flag.isEmpty() && flag != "0" && flag != "false")
                    return invalid(xml.lineNumber());
                answers.append(answer);
            } else if (name == "answerset") {
                if (answers.size() != 4) return invalid(xml.lineNumber());
            } else if (name == "question") {
                if (prompt.isEmpty() || answers.size() != 4 || correct < 0)
                    return invalid(xml.lineNumber());
                rows.append(QJsonObject{{"source", "MyBuzz"}, {"question", prompt}, {"answers", answers}, {"correct_index", correct},
                                        {"subject", firstCustomCategory + 1}, {"category", firstCustomCategory + 2}});
            }
            stack.removeLast();
        }
    }
    if (xml.hasError() || rows.isEmpty()) return invalid(xml.lineNumber());
    const auto code = language.isEmpty() ? QStringLiteral("en") : languageCode(language);
    const auto title = QFileInfo(file).completeBaseName().trimmed();
    const auto label = title.left(customCategoryNameLimit);
    const QJsonArray categories{
        QJsonObject{{"id", firstCustomCategory + 1}, {"names", QJsonObject{{code, "MyBuzz"}}}},
        QJsonObject{{"id", firstCustomCategory + 2}, {"parent", firstCustomCategory + 1},
                    {"names", QJsonObject{{code, label}}}}};
    const QJsonObject pack{{"title", title}, {"language", code}, {"categories", categories}};
    const QJsonObject root{{"pack", pack}, {"questions", rows}};
    return parseJson(QJsonDocument(root).toJson(QJsonDocument::Compact), {}, language);
}

LoadResult loadDocument(const QString &path, const QString &language) {
    const auto gameImport = [](LoadResult result) {
        result.gameImport = true;
        return result;
    };
    if (isProjectArchive(path))
        return openProjectArchive(path);
    if (ps3::isPs3Source(path))
        return gameImport(ps3::importPs3(path, language));
    if (isKipSource(path))
        return gameImport(importKip(path, language));
    if (isLegacySource(path))
        return gameImport(importLegacy(path, language));
    if (path.endsWith(".pak", Qt::CaseInsensitive) || path.endsWith(".edat", Qt::CaseInsensitive))
        return gameImport(importBuzz(path, language));
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        LoadResult r;
        r.error = f.errorString();
        return r;
    }
    if (path.endsWith(".xml", Qt::CaseInsensitive))
        return importMyBuzz(f, language);
    if (f.size() > 128 * 1024 * 1024) {
        LoadResult r;
        r.error = QCoreApplication::translate("Document", "Plik JSON przekracza 128 MB.");
        return r;
    }
    return parseJson(f.readAll(), QFileInfo(path).absolutePath(), language);
}
QByteArray serialize(const Document &doc, const QString &baseDir, bool legacy) {
    auto root = doc.rootExtra;
    auto pack = doc.packExtra;
    if (legacy) {
        if (doc.roundPlans() != defaultRoundPlans())
            throw std::runtime_error(QCoreApplication::translate(
                "Document", "Zmieniony plan rund wymaga paczki .edat. Zbuduj ją w Studio.").toStdString());
        pack.remove("round_plans");
    }
    pack["title"] = doc.title;
    pack["description"] = doc.description;
    if (!legacy) {
        auto titles = doc.titles, descriptions = doc.descriptions;
        titles[doc.language] = doc.title;
        if (doc.description.isEmpty())
            descriptions.remove(doc.language);
        else
            descriptions[doc.language] = doc.description;
        // Written only when they say more than the title/description above.
        if (titles.size() > 1)
            pack["titles"] = titles;
        if (descriptions.size() > (descriptions.contains(doc.language) ? 1 : 0))
            pack["descriptions"] = descriptions;
        if (!doc.categories.isEmpty()) {
            QJsonArray categories;
            for (const auto &c : doc.categories) {
                QJsonObject category{{"id", c.id}, {"parent", c.parent}, {"names", c.names}};
                if (!c.sourceKey.isEmpty())
                    category["source_key"] = c.sourceKey;
                if (!c.sourceName.isEmpty())
                    category["source_name"] = c.sourceName;
                categories << category;
            }
            pack["categories"] = categories;
        }
    }
    pack["language"] = doc.language;
    pack["languages"] = QJsonArray::fromStringList(legacy ? QStringList{doc.language} : doc.languages());
    root["pack"] = pack;
    QJsonArray questions;
    bool multilingualFields = false;
    for (auto q : doc.questions) {
        if (legacy && !q.includedIn(doc.language))
            continue;
        if (legacy) {
            q.switchLanguage(doc.language);
            q.resolveSharedMedia();
        }
        auto o = q.json(baseDir);
        multilingualFields |= !q.includedLanguages.isEmpty() || !q.sharedMedia.isEmpty();
        if (legacy) {
            if (!q.music.isEmpty() || !q.sourceMusic().isEmpty())
                throw std::runtime_error(
                    QCoreApplication::translate("Document", "Eksport JSON pomija klipy muzyczne. Zbuduj paczkę .edat w Studiu.")
                        .toStdString());
            if (q.image.isEmpty() && !q.sourceMedia().isEmpty())
                throw std::runtime_error(
                    QCoreApplication::translate(
                        "Document",
                        "Paczka zawiera media SDI, które nie zostały jeszcze przekonwertowane. "
                        "Eksport JSON dla buzzpack pominąłby te media; zapisz projekt lub przypisz obrazki.")
                        .toStdString());
            if (!cleanAlsoIn(q.alsoIn, q.subjectId, q.categoryId).isEmpty())
                throw std::runtime_error(
                    QCoreApplication::translate("Document",
                                                "Eksport do buzzpack nie obsługuje dodatkowych kategorii. "
                                                "Zbuduj paczkę .edat w Studiu.")
                        .toStdString());
            o.remove("also_in");
            if (isCustomCategory(q.subjectId) || isCustomCategory(q.categoryId))
                throw std::runtime_error(
                    QCoreApplication::translate("Document",
                                                "Eksport do buzzpack nie obsługuje kategorii własnych. "
                                                "Zbuduj paczkę .edat w Studiu.")
                        .toStdString());
            if (q.allThatApply() || q.pictureAnswers() || !q.classicRound().isEmpty())
                throw std::runtime_error(
                    QCoreApplication::translate("Document",
                                                "Eksport do buzzpack nie obsługuje rund klasycznych, kilku poprawnych odpowiedzi "
                                                "ani obrazków w odpowiedziach. Zbuduj paczkę .edat w Studiu.")
                        .toStdString());
            if (q.subjectId == 0 || q.categoryId == 0 || !q.problems().isEmpty())
                throw std::runtime_error(
                    QCoreApplication::translate("Document",
                                                "Eksport do buzzpack wymaga poprawnych pytań i numerycznego "
                                                "mapowania kategorii Quiz World.")
                        .toStdString());
            QStringList ordered;
            ordered << q.answers[q.correct];
            for (int i = 0; i < 4; ++i)
                if (i != q.correct)
                    ordered << q.answers[i];
            o["answers"] = QJsonArray::fromStringList(ordered);
            o.remove("correct_index");
            o.remove("correct");
            o.remove("translations");
            o.remove("included_languages");
            o.remove("shared_media");
        }
        questions << o;
    }
    root["questions"] = questions;
    if (legacy) {
        root.remove("format");
        root.remove("version");
    } else {
        root["format"] = "buzz-question-studio";
        root["version"] = multilingualFields ? 3 : 2;
    }
    return QJsonDocument(root).toJson(QJsonDocument::Indented);
}
bool saveDocument(const Document &doc, const QString &path, QString *error, bool legacy) {
    try {
        const auto bytes = serialize(doc, QFileInfo(path).absolutePath(), legacy);
        QSaveFile f(path);
        if (!f.open(QIODevice::WriteOnly) || f.write(bytes) != bytes.size() || !f.commit()) {
            if (error)
                *error = f.errorString();
            return false;
        }
        return true;
    } catch (const std::exception &e) {
        if (error)
            *error = QString::fromUtf8(e.what());
        return false;
    }
}
Document exampleDocument(const QString &language) {
    Document d;
    d.language = language;
    d.title = "Wieczór z przyjaciółmi";
    d.description = "Przykładowy projekt — pytania własne";
    auto add = [&](QString text, QStringList answers, int subject, int category, int level) {
        auto q = newQuestion();
        q.language = language;
        q.text = text;
        q.answers = answers;
        q.subjectId = subject;
        q.categoryId = category;
        q.category = categoryName(subject);
        q.difficulty = level;
        d.questions << q;
    };
    if (language != "pl") {
        // The examples use numerical choices so the same answer order works in every language.
        static const QHash<QString, QStringList> examples{
            {"en", {"Quiz night", "Sample questions", "How many planets orbit the Sun?",
                    "How many white keys does a standard piano have?", "How many sides does a hexagon have?",
                    "How many acts are in Shakespeare's Hamlet?", "How many players per team are on court in indoor volleyball?"}},
            {"de", {"Quizabend", "Beispielfragen", "Wie viele Planeten umkreisen die Sonne?",
                    "Wie viele weiße Tasten hat ein Standardklavier?", "Wie viele Seiten hat ein Sechseck?",
                    "Wie viele Akte hat Shakespeares Hamlet?", "Wie viele Spieler pro Mannschaft stehen beim Hallenvolleyball auf dem Feld?"}},
            {"fr", {"Soirée quiz", "Questions d’exemple", "Combien de planètes tournent autour du Soleil ?",
                    "Combien de touches blanches compte un piano standard ?", "Combien de côtés a un hexagone ?",
                    "Combien d’actes compte Hamlet de Shakespeare ?", "Combien de joueurs par équipe sont sur le terrain en volley-ball en salle ?"}},
            {"it", {"Serata quiz", "Domande di esempio", "Quanti pianeti orbitano intorno al Sole?",
                    "Quanti tasti bianchi ha un pianoforte standard?", "Quanti lati ha un esagono?",
                    "Quanti atti ha l’Amleto di Shakespeare?", "Quanti giocatori per squadra sono in campo nella pallavolo indoor?"}},
            {"es", {"Noche de quiz", "Preguntas de ejemplo", "¿Cuántos planetas orbitan alrededor del Sol?",
                    "¿Cuántas teclas blancas tiene un piano estándar?", "¿Cuántos lados tiene un hexágono?",
                    "¿Cuántos actos tiene Hamlet de Shakespeare?", "¿Cuántos jugadores por equipo hay en pista en el voleibol de sala?"}},
            {"nl", {"Quizavond", "Voorbeeldvragen", "Hoeveel planeten draaien om de zon?",
                    "Hoeveel witte toetsen heeft een standaardpiano?", "Hoeveel zijden heeft een zeshoek?",
                    "Hoeveel bedrijven heeft Hamlet van Shakespeare?", "Hoeveel spelers per team staan bij zaalvolleybal op het veld?"}},
            {"pt", {"Noite de quiz", "Perguntas de exemplo", "Quantos planetas orbitam o Sol?",
                    "Quantas teclas brancas tem um piano normal?", "Quantos lados tem um hexágono?",
                    "Quantos atos tem Hamlet, de Shakespeare?", "Quantos jogadores por equipa estão em campo no voleibol de pavilhão?"}},
            {"sv", {"Quizkväll", "Exempelfrågor", "Hur många planeter kretsar kring solen?",
                    "Hur många vita tangenter har ett standardpiano?", "Hur många sidor har en sexhörning?",
                    "Hur många akter har Shakespeares Hamlet?", "Hur många spelare per lag är på planen i inomhusvolleyboll?"}},
            {"da", {"Quizaften", "Eksempelspørgsmål", "Hvor mange planeter kredser om Solen?",
                    "Hvor mange hvide tangenter har et almindeligt klaver?", "Hvor mange sider har en sekskant?",
                    "Hvor mange akter har Shakespeares Hamlet?", "Hvor mange spillere pr. hold er på banen i indendørs volleyball?"}},
            {"no", {"Quizkveld", "Eksempelspørsmål", "Hvor mange planeter går i bane rundt sola?",
                    "Hvor mange hvite tangenter har et vanlig piano?", "Hvor mange sider har en sekskant?",
                    "Hvor mange akter har Shakespeares Hamlet?", "Hvor mange spillere per lag er på banen i innendørsvolleyball?"}},
            {"fi", {"Tietovisailta", "Esimerkkikysymyksiä", "Kuinka monta planeettaa kiertää Aurinkoa?",
                    "Kuinka monta valkoista kosketinta tavallisessa pianossa on?", "Kuinka monta sivua kuusikulmiossa on?",
                    "Kuinka monta näytöstä Shakespearen Hamletissa on?", "Kuinka monta pelaajaa joukkueesta on kentällä sisälentopallossa?"}},
            {"ru", {"Вечер викторин", "Примеры вопросов", "Сколько планет обращается вокруг Солнца?",
                    "Сколько белых клавиш у стандартного фортепиано?", "Сколько сторон у шестиугольника?",
                    "Сколько действий в «Гамлете» Шекспира?", "Сколько игроков от каждой команды находится на площадке в классическом волейболе?"}},
            {"cs", {"Kvízový večer", "Ukázkové otázky", "Kolik planet obíhá kolem Slunce?",
                    "Kolik bílých kláves má standardní klavír?", "Kolik stran má šestiúhelník?",
                    "Kolik dějství má Shakespearův Hamlet?", "Kolik hráčů každého týmu je na hřišti při halovém volejbalu?"}},
            {"el", {"Βραδιά κουίζ", "Ενδεικτικές ερωτήσεις", "Πόσοι πλανήτες περιφέρονται γύρω από τον Ήλιο;",
                    "Πόσα λευκά πλήκτρα έχει ένα τυπικό πιάνο;", "Πόσες πλευρές έχει ένα εξάγωνο;",
                    "Πόσες πράξεις έχει ο Άμλετ του Σαίξπηρ;", "Πόσοι παίκτες κάθε ομάδας βρίσκονται στο γήπεδο στο βόλεϊ σάλας;"}},
            {"hr", {"Kviz večer", "Primjeri pitanja", "Koliko planeta kruži oko Sunca?",
                    "Koliko bijelih tipki ima standardni klavir?", "Koliko stranica ima šesterokut?",
                    "Koliko činova ima Shakespeareov Hamlet?", "Koliko je igrača svake ekipe na terenu u dvoranskoj odbojci?"}}};
        const auto sample = examples.value(language, examples.value("en"));
        d.title = sample[0];
        d.description = sample[1];
        add(sample[2], {"8", "7", "9", "10"}, 235, 237, 1);
        add(sample[3], {"52", "36", "44", "60"}, 175, 224, 1);
        add(sample[4], {"6", "5", "7", "8"}, 235, 237, 1);
        add(sample[5], {"5", "3", "4", "6"}, 177, 179, 2);
        add(sample[6], {"6", "5", "7", "8"}, 174, 247, 1);
        for (auto &q : d.questions)
            q.category = QCoreApplication::translate("Main", q.category.toUtf8().constData());
        return d;
    }
    add("Która planeta Układu Słonecznego jest największa?", {"Jowisz", "Saturn", "Ziemia", "Neptun"}, 235,
        237, 1);
    add("Który instrument ma zwykle 88 klawiszy?", {"Fortepian", "Skrzypce", "Flet", "Trąbka"}, 175, 224, 1);
    add("Jak nazywa się stolica Portugalii?", {"Lizbona", "Porto", "Madryt", "Braga"}, 250, 253, 1);
    add("Kto napisał powieść „Lalka”?",
        {"Bolesław Prus", "Henryk Sienkiewicz", "Stefan Żeromski", "Władysław Reymont"}, 177, 179, 2);
    add("Ilu zawodników jednej drużyny przebywa na boisku w siatkówce?",
        {"Sześciu", "Pięciu", "Siedmiu", "Ośmiu"}, 174, 247, 1);
    return d;
}
} // namespace studio
