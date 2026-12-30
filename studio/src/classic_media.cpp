#include "classic_media.h"
#include "disc_image.h"
#include "languages.h"
#include "pack_codec.h"
#include "pack_media.h"
#include "ps2_media.h"
#include "source_movie.h"

#include <QGuiApplication>
#include <QJsonArray>
#include <QPainter>
#include <QPainterPath>
#include <QTemporaryDir>
#include <cmath>

namespace studio::pack {
QString classicTitle(const QString &type, const QString &language) {
    struct Titles { const char *rank, *fact, *higher, *multiple, *steal, *globe, *pot, *virus, *picture, *warp, *watch, *tune, *artist; };
    static const QMap<QString, Titles> names{
        {"en", {"Top Rank", "Fact or Fiction", "Higher Lower", "All That Apply", "Point Stealer", "Globetrotter", "Rollover", "Virus", "Picture Perfect", "Tune Warp", "Watch It", "Name That Tune", "Name That Artist"}},
        {"pl", {"Wysoko notowani", "Fakt czy fikcja", "Przegrany odpada", "Wszystko w temacie", "Łowca punktów", "Dookoła świata", "Kumulacja", "Wirus", "Ukryty obraz", "Zakręcone hity", "Patrz uważnie", "Jaka to piosenka", "Kto to gra"}},
        {"de", {"Rangliste", "Fakt oder Fiktion", "Höher oder tiefer", "Alles, was zutrifft", "Punkteklau", "Weltenbummler", "Jackpot", "Virus", "Bilderrätsel", "Hits verzerrt", "Schau genau hin", "Wie heißt der Song", "Wer spielt da"}},
        {"fr", {"Classement", "Vrai ou faux", "Plus ou moins", "Toutes les bonnes réponses", "Voleur de points", "Globe-trotter", "Cagnotte", "Virus", "Image mystère", "Mélodie déformée", "Ouvrez l’œil", "Quel titre", "Quel artiste"}},
        {"es", {"Clasificación", "Verdadero o falso", "Mayor o menor", "Todas las correctas", "Ladrón de puntos", "Trotamundos", "Bote acumulado", "Virus", "Imagen oculta", "Música distorsionada", "Ojo al vídeo", "Adivina el título", "Adivina el artista"}},
        {"it", {"Classifica", "Vero o falso", "Più o meno", "Tutte le risposte corrette", "Ruba punti", "Giramondo", "Montepremi", "Virus", "Immagine misteriosa", "Note distorte", "Occhio al video", "Indovina il titolo", "Indovina l’artista"}},
        {"pt", {"Classificação", "Verdadeiro ou falso", "Maior ou menor", "Todas as corretas", "Ladrão de pontos", "Volta ao mundo", "Prémio acumulado", "Vírus", "Imagem escondida", "Música distorcida", "Olho no vídeo", "Qual é o título", "Quem toca"}},
        {"pt-BR", {"Ranking", "Verdade ou mentira", "Maior ou menor", "Todas as corretas", "Rouba-pontos", "Volta ao mundo", "Prêmio acumulado", "Vírus", "Imagem secreta", "Som distorcido", "De olho no vídeo", "Qual é a música", "Quem canta"}},
        {"nl", {"Ranglijst", "Feit of fictie", "Hoger of lager", "Alle juiste antwoorden", "Puntendief", "Wereldreiziger", "Jackpot", "Virus", "Verborgen foto", "Vervormde hits", "Goed opletten", "Raad de titel", "Raad de artiest"}},
        {"sv", {"Topplistan", "Sant eller falskt", "Högre eller lägre", "Alla rätta svar", "Poängtjuven", "Jorden runt", "Jackpott", "Virus", "Dolda bilden", "Förvrängda hits", "Titta noga", "Gissa låten", "Gissa artisten"}},
        {"da", {"Toplisten", "Sandt eller falsk", "Højere eller lavere", "Alle rigtige svar", "Pointtyven", "Jorden rundt", "Puljen", "Virus", "Det skjulte billede", "Forvrængede hits", "Se godt efter", "Gæt sangen", "Gæt kunstneren"}},
        {"no", {"Topplisten", "Sant eller usant", "Høyere eller lavere", "Alle riktige svar", "Poengtyven", "Jorda rundt", "Jackpot", "Virus", "Skjult bilde", "Forvrengte låter", "Følg med", "Gjett låten", "Gjett artisten"}},
        {"fi", {"Kärkisijat", "Totta vai tarua", "Enemmän vai vähemmän", "Kaikki oikeat vastaukset", "Pistevaras", "Maailman ympäri", "Potti", "Virus", "Piilokuva", "Vääristynyt sävel", "Katso tarkkaan", "Arvaa kappale", "Arvaa esittäjä"}},
        {"cs", {"Žebříček", "Pravda, nebo lež", "Více, nebo méně", "Všechny správné odpovědi", "Zloděj bodů", "Cesta kolem světa", "Jackpot", "Virus", "Skrytý obrázek", "Zkreslené hity", "Dívej se pozorně", "Hádej název", "Hádej interpreta"}},
        {"hr", {"Poredak", "Istina ili laž", "Više ili manje", "Svi točni odgovori", "Kradljivac bodova", "Put oko svijeta", "Glavni zgoditak", "Virus", "Skrivena slika", "Izobličeni hitovi", "Gledaj pažljivo", "Pogodi pjesmu", "Pogodi izvođača"}},
        {"hu", {"Rangsor", "Igaz vagy hamis", "Több vagy kevesebb", "Minden helyes válasz", "Pontrabló", "Világjáró", "Nyereményalap", "Vírus", "Rejtett kép", "Torzított dallamok", "Jól figyelj", "Találd ki a címet", "Ki az előadó"}},
        {"el", {"Κατάταξη", "Σωστό ή λάθος", "Πάνω ή κάτω", "Όλες οι σωστές απαντήσεις", "Κλέφτης πόντων", "Γύρος του κόσμου", "Τζακ ποτ", "Ιός", "Κρυμμένη εικόνα", "Παραμορφωμένες μελωδίες", "Κοίτα προσεκτικά", "Βρες το τραγούδι", "Βρες τον καλλιτέχνη"}},
        {"ru", {"Рейтинг", "Правда или вымысел", "Больше или меньше", "Все верные ответы", "Похититель очков", "Вокруг света", "Джекпот", "Вирус", "Скрытая картинка", "Искажённые хиты", "Смотри внимательно", "Угадай мелодию", "Кто исполняет"}},
        {"uk", {"Рейтинг", "Правда чи вигадка", "Більше чи менше", "Усі правильні відповіді", "Викрадач балів", "Навколо світу", "Джекпот", "Вірус", "Прихована картинка", "Спотворені хіти", "Дивись уважно", "Вгадай пісню", "Хто виконує"}},
        {"tr", {"Sıralama", "Doğru mu yanlış mı", "Daha çok mu daha az mı", "Tüm doğru cevaplar", "Puan hırsızı", "Dünya turu", "Büyük ödül", "Virüs", "Gizli resim", "Bozuk melodiler", "Dikkatle izle", "Şarkıyı bul", "Sanatçıyı bul"}},
        {"ja", {"ランキング", "ホントかウソか", "多いのはどっち？", "正解をすべて選ぼう", "ポイント争奪戦", "世界一周", "ジャックポット", "ウイルス", "隠された写真", "ゆがんだメロディー", "よく見て", "曲名当て", "アーティスト当て"}},
        {"zh", {"排行榜", "是真是假", "比大小", "选出所有正确答案", "抢分大战", "环游世界", "累积大奖", "病毒", "神秘图片", "变调金曲", "仔细看", "猜歌名", "猜歌手"}},
        {"ko", {"순위 맞히기", "진실 혹은 거짓", "어느 쪽이 더 클까?", "정답 모두 고르기", "점수 빼앗기", "세계 일주", "잭팟", "바이러스", "숨겨진 사진", "뒤틀린 멜로디", "눈을 크게 뜨고", "노래 제목 맞히기", "가수 맞히기"}},
    };
    const auto code = languageCode(language);
    const auto title = names.value(code, names.value(code.section('-', 0, 0), names.value("en")));
    if (type == "TuneWarp") return QString::fromUtf8(title.warp);
    if (type == "WatchIt") return QString::fromUtf8(title.watch);
    if (type == "NameThatTune") return QString::fromUtf8(title.tune);
    if (type == "NameThatArtist") return QString::fromUtf8(title.artist);
    if (type == "Globetrotter") return QString::fromUtf8(title.globe);
    if (type == "Rollover") return QString::fromUtf8(title.pot);
    if (type == "Virus") return QString::fromUtf8(title.virus);
    if (type == "PicturePerfect") return QString::fromUtf8(title.picture);
    if (type == "AllThatApply")
        return QString::fromUtf8(title.multiple);
    if (type == "PointStealer")
        return QString::fromUtf8(title.steal);
    return QString::fromUtf8(type == "TopRank" ? title.rank : type == "HigherLower" ? title.higher : title.fact);
}

QString hostIntroduction(const QString &type, const QString &language) {
    // Spoken instructions follow the question locale, even on a different game slot.
    static const QStringList modes{"TopRank", "FactOrFiction", "HigherLower", "AllThatApply", "PointStealer", "Globetrotter", "Rollover", "Virus", "PicturePerfect", "TuneWarp", "WatchIt", "NameThatTune", "NameThatArtist"};
    static const QMap<QString, QStringList> lines{
        {"en", {"Put the answers in order!", "True or false? You decide!", "Pick the right picture to stay in!", "Select every correct answer!", "Buzz on the right picture, then pick a rival!", "Answer first to choose the next destination!", "Win the jackpot with a correct answer!", "Identify the picture before you lose your points!", "Reveal the tiles and guess the picture!", "Can you spot the distorted tune?", "Watch closely, then answer the questions!", "Listen and pick the song title!", "Who’s playing? Pick the artist!"}},
        {"pl", {"Co na początek, co na koniec? Ułóżcie odpowiedzi!", "Prawda czy fałsz? Decyzja należy do was!", "Wybierzcie właściwy obrazek, żeby zostać w grze!", "Które odpowiedzi pasują? Zaznaczcie je wszystkie!", "Widzisz właściwy obrazek? Wciśnij guzik i okradnij rywala!", "Kto pierwszy odpowie, ten wybiera kolejny kraj!", "Kto zgarnie całą pulę? Wystarczy jedna dobra odpowiedź!", "Rozpoznaj zdjęcie, zanim wirus pożre twoje punkty!", "Odsłaniajcie kafelki! Kto pierwszy zgadnie, co jest na zdjęciu?", "Rozpoznajcie zniekształcony utwór!", "Zapamiętajcie szczegóły klipu, potem pytania!", "Słuchajcie i wybierzcie tytuł!", "Posłuchajcie i wskażcie wykonawcę!"}},
        {"de", {"Bringt die Antworten in die richtige Reihenfolge!", "Wahr oder falsch? Ihr entscheidet!", "Wählt das richtige Bild, um im Spiel zu bleiben!", "Wählt alle richtigen Antworten!", "Buzzert beim richtigen Bild und wählt einen Gegner!", "Antworte zuerst und wähle das nächste Reiseziel!", "Hol dir mit der richtigen Antwort den Jackpot!", "Erkenne das Bild, bevor du Punkte verlierst!", "Decke die Felder auf und errate das Bild!", "Erkennt ihr den verzerrten Song?", "Merkt euch den Clip für die Fragen!", "Hört zu und wählt den Titel!", "Hört zu und wählt den Interpreten!"}},
        {"fr", {"Classez les réponses dans le bon ordre !", "Vrai ou faux ? À vous de choisir !", "Choisissez la bonne image pour rester en jeu !", "Sélectionnez toutes les bonnes réponses !", "Buzzez sur la bonne image puis choisissez un adversaire !", "Réponds en premier et choisis la prochaine destination !", "Réponds juste pour gagner la cagnotte !", "Reconnais l’image avant de perdre tes points !", "Dévoile les cases et devine l’image !", "Reconnaissez la chanson déformée !", "Observez le clip avant les questions !", "Écoutez et trouvez le titre !", "Écoutez et trouvez l’artiste !"}},
        {"es", {"¡Ordenad las respuestas!", "¿Verdadero o falso? ¡Vosotros decidís!", "¡Elegid la imagen correcta para seguir jugando!", "¡Marcad todas las respuestas correctas!", "¡Pulsad al ver la imagen correcta y elegid a un rival!", "¡Responde primero y elige el próximo destino!", "¡Acierta y llévate el bote!", "¡Reconoce la imagen antes de perder tus puntos!", "¡Destapa las casillas y adivina la imagen!", "¡Reconoce la canción distorsionada!", "¡Mira el vídeo y luego responde!", "¡Escucha y elige el título!", "¡Escucha y elige al artista!"}},
        {"it", {"Mettete le risposte in ordine!", "Vero o falso? Decidete voi!", "Scegliete l’immagine giusta per restare in gioco!", "Selezionate tutte le risposte corrette!", "Premete il pulsante sull’immagine giusta e scegliete un rivale!", "Rispondi per primo e scegli la prossima meta!", "Rispondi bene e vinci il montepremi!", "Riconosci la foto prima di perdere punti!", "Scopri le tessere e indovina l’immagine!", "Riconosci il brano distorto!", "Guarda il video, poi rispondi!", "Ascolta e scegli il titolo!", "Ascolta e scegli l’artista!"}},
        {"pt", {"Ponham as respostas por ordem!", "Verdadeiro ou falso? A escolha é vossa!", "Escolham a imagem certa para continuar em jogo!", "Selecionem todas as respostas certas!", "Carreguem no botão quando virem a imagem certa e escolham um adversário!", "Responde primeiro e escolhe o próximo destino!", "Acerta e ganha o prémio acumulado!", "Identifica a imagem antes de perderes pontos!", "Revela as peças e adivinha a imagem!", "Descobre a música distorcida!", "Vê o vídeo e depois responde!", "Ouve e escolhe o título!", "Ouve e escolhe o artista!"}},
        {"pt-BR", {"Coloquem as respostas na ordem certa!", "Verdade ou mentira? Vocês decidem!", "Escolham a imagem certa para continuar no jogo!", "Marquem todas as respostas certas!", "Apertem o botão na imagem certa e escolham um rival!", "Responda primeiro e escolha o próximo destino!", "Acerte e leve o prêmio acumulado!", "Identifique a imagem antes de perder pontos!", "Revele as peças e adivinhe a imagem!", "Reconheça a música distorcida!", "Veja o vídeo e depois responda!", "Ouça e escolha o título!", "Ouça e escolha o artista!"}},
        {"nl", {"Zet de antwoorden in de juiste volgorde!", "Waar of niet waar? Jullie kiezen!", "Kies het juiste plaatje om in het spel te blijven!", "Kies alle juiste antwoorden!", "Druk bij het juiste plaatje en kies een tegenstander!", "Antwoord als eerste en kies de volgende bestemming!", "Geef het juiste antwoord en win de jackpot!", "Herken de foto voordat je punten verliest!", "Draai de tegels om en raad de foto!", "Herken jij het vervormde nummer?", "Bekijk de clip en beantwoord de vragen!", "Luister en kies de titel!", "Luister en kies de artiest!"}},
        {"sv", {"Lägg svaren i rätt ordning!", "Sant eller falskt? Ni bestämmer!", "Välj rätt bild för att vara kvar!", "Markera alla rätta svar!", "Tryck vid rätt bild och välj en motståndare!", "Svara först och välj nästa resmål!", "Svara rätt och vinn jackpotten!", "Känn igen bilden innan du förlorar poäng!", "Vänd på rutorna och gissa bilden!", "Känner du igen den förvrängda låten?", "Se videon och svara på frågorna!", "Lyssna och välj rätt titel!", "Lyssna och välj rätt artist!"}},
        {"da", {"Sæt svarene i den rigtige rækkefølge!", "Sandt eller falsk? I bestemmer!", "Vælg det rigtige billede for at blive i spillet!", "Vælg alle de rigtige svar!", "Tryk ved det rigtige billede, og vælg en modstander!", "Svar først og vælg næste rejsemål!", "Svar rigtigt og vind puljen!", "Genkend billedet, før du mister point!", "Vend felterne og gæt billedet!", "Kan du genkende den forvrængede sang?", "Se videoen og besvar spørgsmålene!", "Lyt og vælg den rigtige titel!", "Lyt og vælg den rigtige kunstner!"}},
        {"no", {"Sett svarene i riktig rekkefølge!", "Sant eller usant? Dere bestemmer!", "Velg riktig bilde for å bli med videre!", "Velg alle riktige svar!", "Trykk når du ser riktig bilde, og velg en motstander!", "Svar først og velg neste reisemål!", "Svar riktig og vinn hele potten!", "Kjenn igjen bildet før du mister poeng!", "Snu rutene og gjett bildet!", "Kjenner du igjen den forvrengte låten?", "Se videoen og svar på spørsmålene!", "Lytt og velg riktig tittel!", "Lytt og velg riktig artist!"}},
        {"fi", {"Laittakaa vastaukset oikeaan järjestykseen!", "Totta vai tarua? Te päätätte!", "Valitse oikea kuva, niin pysyt pelissä!", "Valitse kaikki oikeat vastaukset!", "Paina nappia oikean kuvan kohdalla ja valitse vastustaja!", "Vastaa ensin ja valitse seuraava kohde!", "Vastaa oikein ja voita koko potti!", "Tunnista kuva ennen kuin menetät pisteitä!", "Paljasta ruudut ja arvaa kuva!", "Tunnistatko vääristyneen kappaleen?", "Katso video ja vastaa kysymyksiin!", "Kuuntele ja valitse kappaleen nimi!", "Kuuntele ja valitse esittäjä!"}},
        {"cs", {"Seřaďte odpovědi ve správném pořadí!", "Pravda, nebo lež? Rozhodněte!", "Vyberte správný obrázek a zůstaňte ve hře!", "Označte všechny správné odpovědi!", "Stiskněte tlačítko u správného obrázku a vyberte soupeře!", "Odpověz první a vyber další cíl!", "Odpověz správně a vyhraj celý bank!", "Poznej obrázek, než přijdeš o body!", "Odkrývej políčka a uhodni obrázek!", "Poznáš zkreslenou skladbu?", "Sleduj klip a pak odpověz!", "Poslouchej a vyber název skladby!", "Poslouchej a vyber interpreta!"}},
        {"hr", {"Poredajte odgovore ispravnim redom!", "Istina ili laž? Vi odlučujete!", "Odaberite točnu sliku za ostanak u igri!", "Označite sve točne odgovore!", "Pritisnite tipku na točnoj slici i odaberite protivnika!", "Odgovori prvi i odaberi sljedeće odredište!", "Odgovori točno i osvoji cijeli iznos!", "Prepoznaj sliku prije nego što izgubiš bodove!", "Otkrij polja i pogodi što je na slici!", "Prepoznaj izobličenu pjesmu!", "Pogledaj spot pa odgovori na pitanja!", "Poslušaj i odaberi naslov!", "Poslušaj i odaberi izvođača!"}},
        {"hu", {"Tegyétek a válaszokat helyes sorrendbe!", "Igaz vagy hamis? Ti döntötök!", "Válaszd a helyes képet, hogy játékban maradj!", "Jelöld meg az összes helyes választ!", "Nyomd meg a gombot a jó képnél, és válassz ellenfelet!", "Válaszolj elsőként, és válaszd ki a következő úti célt!", "Válaszolj jól, és vidd el a nyereményt!", "Ismerd fel a képet, mielőtt pontokat veszítesz!", "Fedd fel a mezőket, és találd ki, mi van a képen!", "Felismered a torzított dalt?", "Nézd meg a klipet, majd válaszolj!", "Hallgasd meg, és válaszd ki a címet!", "Hallgasd meg, és válaszd ki az előadót!"}},
        {"el", {"Βάλτε τις απαντήσεις στη σωστή σειρά!", "Σωστό ή λάθος; Εσείς αποφασίζετε!", "Διάλεξε τη σωστή εικόνα για να μείνεις στο παιχνίδι!", "Επιλέξτε όλες τις σωστές απαντήσεις!", "Πάτησε το κουμπί στη σωστή εικόνα και διάλεξε αντίπαλο!", "Απάντησε πρώτος και διάλεξε τον επόμενο προορισμό!", "Απάντησε σωστά και κέρδισε το τζακ ποτ!", "Βρες την εικόνα πριν χάσεις βαθμούς!", "Άνοιξε τα πλακίδια και μάντεψε την εικόνα!", "Αναγνώρισε το αλλοιωμένο τραγούδι!", "Δες το βίντεο και μετά απάντησε!", "Άκου και διάλεξε τον τίτλο!", "Άκου και διάλεξε τον καλλιτέχνη!"}},
        {"ru", {"Расставьте ответы по порядку!", "Правда или вымысел? Решать вам!", "Выберите верную картинку, чтобы остаться в игре!", "Отметьте все верные ответы!", "Нажмите кнопку на верной картинке и выберите соперника!", "Ответь первым и выбери следующий пункт назначения!", "Ответь правильно и забери весь банк!", "Узнай картинку, пока не потерял очки!", "Открывай клетки и угадай картинку!", "Узнайте искажённую песню!", "Смотрите клип, потом будут вопросы!", "Слушайте и выберите название!", "Слушайте и выберите исполнителя!"}},
        {"uk", {"Розташуйте відповіді по порядку!", "Правда чи вигадка? Вирішувати вам!", "Оберіть правильну картинку, щоб залишитися в грі!", "Позначте всі правильні відповіді!", "Натисніть кнопку на правильній картинці й оберіть суперника!", "Відповідай першим і обери наступну зупинку!", "Дай правильну відповідь і забери весь банк!", "Упізнай зображення, поки не втратив бали!", "Відкривай клітинки й відгадай зображення!", "Впізнайте спотворену пісню!", "Дивіться кліп, а потім дайте відповіді!", "Слухайте й оберіть назву!", "Слухайте й оберіть виконавця!"}},
        {"tr", {"Cevapları doğru sıraya koyun!", "Doğru mu yanlış mı? Siz karar verin!", "Oyunda kalmak için doğru resmi seçin!", "Tüm doğru cevapları işaretleyin!", "Doğru resmi görünce düğmeye basın ve rakibinizi seçin!", "İlk sen cevapla ve sonraki durağı seç!", "Doğru cevapla ve büyük ödülü kazan!", "Puan kaybetmeden resmi tanı!", "Kareleri aç ve resmi tahmin et!", "Sesi değişen şarkıyı tanı!", "Klibi izle, sonra soruları yanıtla!", "Dinle ve şarkının adını seç!", "Dinle ve sanatçıyı seç!"}},
        {"ja", {"答えを正しい順に並べよう！", "本当かウソか、決めてね！", "正しい画像を選んで勝ち残ろう！", "正しい答えを全部選んでね！", "正しい画像が出たらボタンを押して、相手を選ぼう！", "一番に正解して次の目的地を選ぼう！", "正解してポイントを総取りしよう！", "ポイントを失う前に写真を当てよう！", "パネルを開けて写真を当てよう！", "音が変わった曲を当てよう！", "映像を見てから質問に答えよう！", "聴いて曲名を選ぼう！", "聴いてアーティストを選ぼう！"}},
        {"zh", {"请把答案按正确顺序排列！", "是真是假，由你来判断！", "选对图片才能留在场上！", "选出所有正确答案！", "看到正确图片就按下按钮，再选择对手！", "抢先答对，选择下一站！", "答对就能赢得全部积分！", "在失去分数之前猜出图片！", "翻开方格，猜猜图里是什么！", "听听变调的歌曲，猜猜是哪一首！", "看完视频再回答问题！", "听音乐，选出歌名！", "听音乐，选出歌手！"}},
        {"ko", {"정답을 순서대로 나열하세요!", "진실일까요, 거짓일까요?", "정답 사진을 골라야 살아남아요!", "정답을 모두 고르세요!", "정답 사진이 나오면 버튼을 누르고 상대를 고르세요!", "먼저 맞히고 다음 목적지를 고르세요!", "정답을 맞히고 점수를 모두 가져가세요!", "점수를 잃기 전에 사진을 맞히세요!", "칸을 열고 사진을 맞히세요!", "소리가 변한 노래를 맞혀 봐요!", "영상을 보고 질문에 답하세요!", "노래를 듣고 제목을 고르세요!", "노래를 듣고 가수를 고르세요!"}}
    };
    const auto code = languageCode(language);
    const auto line = lines.value(code, lines.value(code.section('-', 0, 0))).value(modes.indexOf(type));
    if (line.isEmpty())
        return {};
    auto title = classicTitle(type, code);
    if (code == "pl" && type == "FactOrFiction")
        title += "?";
    if (!title.endsWith('?') && !title.endsWith("？"))
        title += "!";
    return title + " " + line;
}

namespace {
// Draw into a movie-sized surface. Baking the motion at export time keeps
// the console's fixed 3D lettering and original theme resources untouched.
void drawDisc(QPainter &p, const QString &code, const QColor &tone, double t) {
    const double enter = std::pow(std::max(0., 1. - t / 1.35), 3);
    const double tilt = .75 + .08 * std::sin(1.7 * t) - .45 * enter;
    const double settle = std::clamp((t - 1.8) / 1.1, 0., 1.);
    p.translate(320 + 18 * std::sin(t * .83), 174 + 7 * std::cos(t) - 46 * settle);
    p.rotate(-17 + 6 * std::sin(t * .67));
    p.scale(1.22 + 1.6 * enter, 1.22 + 1.6 * enter);
    p.setPen(Qt::NoPen);
    auto circle = [&](int r, const QBrush &brush) {
        p.setBrush(brush);
        p.drawEllipse(QPoint(), r, r);
    };
    for (int i = 0; i < 180; ++i) {
        const double a = i * 2.4 + t * .38;
        const double pulse = std::fmod(i * .743 + t * 1.33, 1.);
        const double r = 111 + 42 * pulse;
        const QPointF pos(r * std::cos(a), (r - 5) * std::sin(a) * tilt + 9);
        const double size = 5 * (1 - pulse);
        p.setBrush(QColor(255, 225, 182, 75));
        p.drawEllipse(pos, size * 2, size * 2);
        p.setBrush(Qt::white);
        p.drawEllipse(pos, size, size);
        if (i % 5 == 0) {
            p.setPen(QPen(Qt::white, .65));
            p.drawLine(pos - QPointF(size * 3, 0), pos + QPointF(size * 3, 0));
            p.drawLine(pos - QPointF(0, size * 3), pos + QPointF(0, size * 3));
            p.setPen(Qt::NoPen);
        }
    }
    p.scale(1, tilt);
    QConicalGradient metal(0, 0, t * 38);
    for (int i = 0; i <= 8; ++i)
        metal.setColorAt(i / 8., i % 2 ? QColor("#607394") : Qt::white);
    QLinearGradient rim(-109, 0, 109, 0);
    rim.setColorAt(0, QColor("#363847"));
    rim.setColorAt(.16, QColor("#070813"));
    rim.setColorAt(.48, QColor("#272c39"));
    rim.setColorAt(.85, QColor("#040511"));
    rim.setColorAt(1, QColor("#606780"));
    for (int y = 22; y > 0; --y) {
        p.translate(0, y);
        circle(109, rim);
        p.translate(0, -y);
    }
    p.rotate(-340 * enter + 7 * std::sin(t * 1.3));
    circle(109, metal);
    circle(104, QColor("#0b0c15"));
    QRadialGradient enamel(0, 48, 148);
    enamel.setColorAt(0, tone.lighter(145));
    enamel.setColorAt(.5, tone);
    enamel.setColorAt(1, tone.darker(500));
    circle(99, enamel);
    p.setBrush(QColor(0, 0, 20, 90));
    for (int y = -96; y <= 96; y += 4)
        for (int x = -96; x <= 96; x += 4)
            if (x * x + y * y < 9500)
                p.drawEllipse(QPoint(x, y), 1, 1);
    p.scale(1.25, 1.25);
    QPainterPath symbol;
    if (code == "PP") {
        for (int i = 0; i < 12; ++i)
            symbol.addRoundedRect(i%4*29-56, i/4*29-42, 25, 25, 3, 3);
    } else if (code == "GT") {
        QPainterPath globe;
        globe.addEllipse(QPointF(), 51, 51);
        globe.addEllipse(QPointF(), 25, 51);
        globe.addEllipse(QPointF(), 51, 19);
        QPainterPathStroker pen;
        pen.setWidth(6);
        symbol = pen.createStroke(globe);
    } else if (code == "RO") {
        for (int i = 0; i < 4; ++i)
            symbol.addRoundedRect(-43, -30+i*20, 86, 15, 7, 7);
        symbol.addEllipse(QPointF(0,-43), 38, 9);
    } else if (code == "VI") {
        symbol.addEllipse(QPointF(0,-11), 44, 37);
        symbol.addEllipse(QPointF(-18,-12), 10, 10);
        symbol.addEllipse(QPointF(18,-12), 10, 10);
        for (int i = -1; i <= 1; ++i)
            symbol.addRoundedRect(i*17-7, 27, 14, 17, 3, 3);
    } else if (code == "TR") {
        for (int i = -1; i <= 1; ++i) {
            const int h = i == 0 ? 72 : 40 - i * 10;
            symbol.addRoundedRect(i * 35 - 15, 36 - h, 30, h, 4, 4);
        }
    } else if (code == "WSO") {
        for (int side : {-1, 1}) {
            QPolygonF arrow{{0, -50}, {27, -16}, {11, -16}, {11, 42}, {-11, 42}, {-11, -16}, {-27, -16}};
            QTransform tr;
            tr.translate(-side * 30, 0);
            tr.scale(1, side);
            symbol.addPolygon(tr.map(arrow));
        }
    } else {
        QPainterPath strokes;
        strokes.moveTo(-62, -3);
        strokes.lineTo(-42, 19);
        strokes.lineTo(-12, -24);
        for (int side : {-1, 1}) {
            strokes.moveTo(36 - 20 * side, -21);
            strokes.lineTo(36 + 20 * side, 21);
        }
        QPainterPathStroker pen;
        pen.setWidth(13);
        pen.setJoinStyle(Qt::RoundJoin);
        symbol = pen.createStroke(strokes);
    }
    p.fillPath(symbol.translated(0, 5), QColor(0, 0, 50, 160));
    p.fillPath(symbol, Qt::white);
    p.setBrush(QColor(255, 255, 255, 48));
    p.drawEllipse(QRectF(-65, -78, 130, 62));
}

void frames(const QString &path, const QString &code, const QString &name, double length,
            const std::atomic_bool *cancel) {
    QFile raw(path);
    if (!raw.open(QIODevice::WriteOnly))
        fail(raw.errorString());
    const QColor tone(code == "GT" ? "#009cad" : code == "RO" ? "#ef9415" :
                      code == "VI" ? "#b12033" : code == "PP" ? "#7245bf" : code == "TR" ? "#1476ff" : code == "WSO" ? "#00ba79" : "#b449ef");
    QFont font("DejaVu Sans");
    font.setPixelSize(57);
    font.setWeight(QFont::Black);
    font.setItalic(true);
    QPainterPath title;
    title.addText(0, 0, font, name);
    const auto box = title.boundingRect();
    const double width = std::min(1., 552. / box.width());
    QImage frame(640, 368, QImage::Format_RGB32);
    QRadialGradient bg(320, 133, 375);
    bg.setColorAt(0, tone.darker(110));
    bg.setColorAt(.52, tone.darker(410));
    bg.setColorAt(1, QColor("#060a26"));
    for (int i = 0; i < length * 25; ++i) {
        checkCancelled(cancel);
        const double t = i / 25.;
        QPainter p(&frame);
        p.setRenderHint(QPainter::Antialiasing);
        p.fillRect(frame.rect(), bg);
        // Tiers of stage LEDs moving in parallax behind the spinning disc.
        p.setPen(Qt::NoPen);
        for (int row = 0; row < 7; ++row) {
            const int y = row * 57 + 8;
            const double shift = 25 * std::sin(.6 * t + row * .13);
            for (int x = -48; x < 685; x += 12) {
                const double v = std::sin(x * .037 + row * 1.7 - t * 2);
                p.setBrush(tone.darker(int(310 - 120 * v)));
                p.drawRoundedRect(QRectF(x + shift, y, 9, 4), 2, 2);
                if (row == 0 || row == 6) {
                    p.setBrush(tone.lighter(int(130 + 60 * v)));
                    p.drawRoundedRect(QRectF(x + shift, y + 6, 9, 5), 1, 1);
                }
            }
        }
        p.save();
        drawDisc(p, code, tone, t);
        p.restore();
        const double sweep = std::pow(std::clamp(2.2 - 1.65 * t, 0., 1.), 3);
        const double settle = std::clamp((t - 1.8) / 1.1, 0., 1.);
        p.translate(320 - sweep * 780, 190 + 96 * settle);
        p.rotate(-14 + 11 * settle);
        p.scale(width, 1);
        p.translate(-box.center());
        p.setPen(QPen(QColor("#040712"), 8, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        for (int y = 8; y >= 0; y -= 2)
            p.drawPath(title.translated(-y * .35, y));
        QLinearGradient shine(0, box.top(), 0, box.bottom());
        shine.setColorAt(0, Qt::white);
        shine.setColorAt(.55, QColor("#fafaff"));
        shine.setColorAt(.57, QColor("#a4c4ef"));
        shine.setColorAt(1, Qt::white);
        p.fillPath(title, shine);
        p.end();
        if (raw.write(reinterpret_cast<const char *>(frame.constBits()), frame.sizeInBytes()) !=
            frame.sizeInBytes())
            fail(raw.errorString());
    }
}
struct Assets {
    QString film, music, voice;
    QMap<QString, QString> speech;
};

QString writeAsset(const QString &path, const QByteArray &data) {
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly) || f.write(data) != data.size() || !f.flush())
        fail(f.errorString());
    return path;
}

Assets fromDisc(const QVector<Question> &questions, const QString &path, const QString &sku,
                const QString &code, const QString &language, const QString &ffmpeg, const QTemporaryDir &dir,
                const std::atomic_bool *cancel, bool explanationsOnly) {
    Assets a;
    std::unique_ptr<DiscImage> disc;
    if (DiscImage::isDiscImage(path))
        disc = std::make_unique<DiscImage>(path);
    if (disc && disc->contains("PSP_GAME/PARAM.SFO")) {
        if (explanationsOnly) return a;
        const QString bumper = code == "TR" ? "TRC" : code == "VI" ? "V" :
                               code == "PP" ? "S" : code == "RO" ? "R" : "";
        if (bumper.isEmpty()) return {};
        const int introduction = code == "TR" ? 150 : code == "VI" ? 210 : code == "PP" ? 180 : 200;
        // A numbered SKU can represent different languages on different discs.
        // Match its descriptor, or the importer-selected SKU on older discs.
        QString movie, commentary, music;
        int best = 0;
        for (auto it = disc->files().cbegin(); it != disc->files().cend(); ++it) {
            if (!it.key().endsWith("/BUMPER_" + bumper + ".PMF"))
                continue;
            const auto root = it.key().section('/', 0, 2) + '/';
            if (root != "PSP_GAME/USRDIR/DATA/" && root != "PSP_GAME/USRDIR/DATA2/")
                continue;
            const auto folder = it.key().section('/', 3, 3);
            const auto lang = it.key().section('/', 4, 4);
            QString candidate, bank;
            if (folder == "FMV") {
                candidate = legacyLanguageCode(lang);
                bank = root + "COMMENTARY/" + lang;
            } else if (folder.startsWith("SKU_LOCALE") && lang == "FMV") {
                const auto descriptor = root + folder + "/LOCALE.TXT";
                if (disc->contains(descriptor))
                    candidate = legacyLanguageCode(QString::fromUtf8(disc->read(descriptor, 1024)).trimmed());
                else if (folder == sku)
                    candidate = language;
                bank = root + folder + "/COMMENTARY";
            }
            const int rank = mediaLanguageRank(language, candidate);
            if (rank > best) {
                best = rank;
                movie = it.key();
                commentary = bank;
                music = root + "MUSIC/BPSP_BL_" + (code == "PP" ? QString("SS") : bumper) + ".VAG";
            }
        }
        if (!movie.isEmpty()) {
            Question q;
            q.extra["source_media"] =
                QJsonArray{QJsonObject{{"type", "psp-video"}, {"archive", path}, {"entry", movie}}};
            const auto decoded = decodeSourceQuestionMedia(q, ffmpeg, cancel);
            if (!decoded.error.isEmpty())
                fail(decoded.error);
            a.film = decoded.video;
            if (disc->contains(music))
                a.music = writeAsset(dir.filePath(code + ".wav"), decodeRoundLoop(disc->read(music, 16000000)));
            // COMMENTARY.LUA uses 90, a six-digit cue and a three-digit take.
            QList<int> cues{introduction};
            if (code == "TR") cues << 750 << 760 << 1140 << 1150 << 1160 << 1170 << 1180 << 1200 << 1210 << 1230 << 1240 << 1250;
            for (int cue : cues) {
                for (int take = 0; take < 10; ++take) {
                    const auto id =
                        QStringLiteral("90%1%2").arg(cue, 6, 10, QChar('0')).arg(take, 3, 10, QChar('0'));
                    const auto file = commentary + "/" + id + ".VAG";
                    if (!disc->contains(file))
                        continue;
                    a.speech[id] = writeAsset(dir.filePath(id + ".vag"), disc->read(file, 4000000));
                    if (cue == introduction && a.voice.isEmpty())
                        a.voice = a.speech[id];
                }
            }
        }
        return a;
    }
    if (code == "VI" || code == "PP" || code == "RO") return {};
    const auto exists = [&](const QString &file) {
        return disc ? disc->contains(file) : !ps2DiscFile(path, file).isEmpty();
    };
    auto locales = mediaLanguageFolders(language);
    if (languageCode(language).startsWith("en"))
        locales << "UK";
    for (QString game : {"BG2", "MEGAUSA", "BHW", "BCN"}) {
        QString pack, locale;
        for (const auto &folder : locales) {
            const auto file = game + "/SK_" + folder + "/V_" + folder + ".PAK";
            if (exists(file)) {
                locale = folder;
                pack = file;
                break;
            }
        }
        if (pack.isEmpty())
            continue;
        const QString prefix = game == "BHW" ? "BHW" : "BQ2";
        const bool interlude = code == "FOF" && (game == "BG2" || game == "MEGAUSA");
        const auto base = game == "BCN" && code == "FOF" ? QString("BZL-RB_") : prefix + "_RB_";
        const auto movie = "Videos/" + base + (code == "GT" ? "LOOP_" + code : code) + "_" + locale + ".rsv";
        if (!explanationsOnly && !interlude && openPs2Archive(path, pack)->entries.contains(movie)) {
            Question q;
            q.extra["source_archive"] = path;
            q.extra["source_media"] =
                QJsonArray{QJsonObject{{"type", "ps2-video"}, {"container", pack + ":" + movie}}};
            const auto decoded = decodePs2Media(q, ffmpeg, cancel);
            if (!decoded.error.isEmpty())
                fail(decoded.error);
            a.film = decoded.video;
        }
        const auto loop = "Sound/" + prefix + "-BL_" + (interlude ? "MR" : code) + ".vgp";
        if (!explanationsOnly && exists("STREAMED.PAK")) {
            const auto sounds = openPs2Archive(path, "STREAMED.PAK");
            if (sounds->entries.contains(loop))
                a.music = ps2RoundAudio(*sounds, loop);
        }
        // Original RoundStart scripts request Buzz's intro followed by Rose's rules.
        QStringList ids = code == "TR"    ? QStringList{"351700", "352700"}
                          : code == "WSO" ? QStringList{"351600", "352300"}
                          : code == "GT"  ? QStringList{"352100", "352600"}
                          : game == "BHW" ? QStringList{"390600", "394700"}
                                          : QStringList{"352000", "390500"};
        // RoundComments_HigherLower and the FactOrFiction round/interlude.
        if (code == "WSO")
            ids << "364000" << "364100" << "364200" << "364300" << "375700" << "381600"
                << "378300" << "378400" << "390200";
        if (code == "FOF")
            ids << "369300" << "369500" << "369600" << "369800" << "369900" << "370300" << "370400";
        const auto bank = locale + "/" + locale + "SPEAK.PAK";
        if (!exists(bank))
            return a;
        auto voices = openPs2Archive(path, bank);
        if (explanationsOnly) ids.clear();
        if (interlude)
            ids.removeAll("390500");
        for (const auto &id : ids) {
            const auto prefixId = "Sound/902" + id + "_";
            for (auto it = voices->entries.lowerBound(prefixId);
                 it != voices->entries.cend() && it.key().startsWith(prefixId); ++it) {
                checkCancelled(cancel);
                const auto key = QFileInfo(it.key()).completeBaseName();
                if (!it.key().endsWith(".vgp") || key.size() != 13 || !key.right(3).toInt())
                    continue;
                a.speech[key] = ps2RoundAudio(*voices, it.key());
                if (id == ids.first() && a.voice.isEmpty())
                    a.voice = a.speech[key];
            }
        }
        // Fact explanations use the question's speech number in bank 7.
        if (code == "FOF") {
            for (const auto &q : questions) {
                if (q.classicRound() != "FactOrFiction" || q.extra["source_archive"].toString() != path)
                    continue;
                checkCancelled(cancel);
                const auto ref = q.localized()["source_speech"].toObject();
                auto entry = ref["entry"].toString();
                if (!entry.startsWith("Sound/6") || !entry.endsWith(".vgp") || entry.size() != 20 ||
                    !entry.mid(6, 10).toLongLong())
                    continue;
                entry[6] = '7';
                if (voices->entries.contains(entry))
                    a.speech[entry.mid(6, 10)] = ps2RoundAudio(*voices, entry);
            }
        }
        break;
    }
    return a;
}
} // namespace

ClassicMedia exportClassicMedia(ArchiveWriter &writer, const QVector<Question> &questions,
                                const QString &type, const QString &language, const QString &contentCode,
                                const QByteArray &model,
                                const QString &ffmpeg, const std::atomic_bool *cancel, const QString &introVoice) {
    const QString code = type == "AllThatApply" ? "ATA" : type == "PointStealer" ? "PS" :
                         type == "Globetrotter" ? "GT" : type == "Rollover" ? "RO" :
                         type == "TuneWarp" ? "TW" :
                         type == "WatchIt" ? "WI" :
                         type == "NameThatTune" ? "NT" :
                         type == "NameThatArtist" ? "NA" :
                         type == "Virus" ? "VI" : type == "PicturePerfect" ? "PP" :
                         type == "TopRank" ? "TR" : type == "HigherLower" ? "WSO" : "FOF";
    QTemporaryDir temp;
    if (!temp.isValid())
        fail(temp.errorString());
    QStringList sources;
    QMap<QString, QString> skuFolders;
    if (isMusicRound(type) && introVoice.isEmpty()) return {};
    for (const auto &q : questions) {
        const auto path = q.extra["source_archive"].toString();
        if (q.classicRound() != type && !(type == "Rollover" && q.extra["shared_rollover"].toBool()))
            continue;
        // Brain of the World numbers its regional folders independently on
        // each disc. Reuse the locale selected by the importer for this take.
        const auto ref = q.localized()["source_speech"].toObject();
        const auto folder = ref["entry"].toString().section('/', -3, -3);
        if (folder.startsWith("SKU_LOCALE") && folder.size() == 11 && folder.back().isDigit())
            skuFolders[path] = folder;
        if (!path.isEmpty() && !sources.contains(path) &&
            (QFileInfo(path).isDir() || (DiscImage::isDiscImage(path) && QFileInfo(path).isFile())))
            sources << path;
    }
    Assets selected;
    if (!introVoice.isEmpty()) {
        if (code != "FOF") sources.clear();
        selected.voice = introVoice;
    }
    int count = 0;
    for (const auto &source : sources) {
        checkCancelled(cancel);
        QTemporaryDir sourceDir(temp.filePath("disc-XXXXXX"));
        if (!sourceDir.isValid())
            fail(sourceDir.errorString());
        sourceDir.setAutoRemove(false); // The outer directory owns all takes through the mix.
        auto a =
            fromDisc(questions, source, skuFolders.value(source), code, contentCode, ffmpeg, sourceDir, cancel, !introVoice.isEmpty());
        const auto folder = language + "/CLASSIC/" + code + "/" + QString::number(++count) + "/";
        if (!a.music.isEmpty() && sources.size() > 1)
            writer.add(folder + "music.rsf", encodeMusic(a.music, ffmpeg, cancel));
        if (!a.film.isEmpty())
            writer.add(folder + "intro.sdi", encodeMovie(model, a.film, ffmpeg, cancel));
        for (auto it = a.speech.cbegin(); it != a.speech.cend(); ++it)
            writer.add(folder + it.key() + ".rsf", encodeSpeech(it.value(), ffmpeg, 0., cancel));
        // Preserve the dedicated bumper preference over a Mega interlude,
        // keeping a matching take when the preferred source lacks one.
        const bool prefer = selected.film.isEmpty() && !a.film.isEmpty();
        if (prefer)
            selected.film = a.film;
        if ((prefer || selected.voice.isEmpty()) && !a.voice.isEmpty())
            selected.voice = a.voice;
        if ((prefer || selected.music.isEmpty()) && !a.music.isEmpty())
            selected.music = a.music;
    }
    ClassicMedia result;
    if (!selected.music.isEmpty()) {
        result.loop = "BCL-BL_" + code;
        writer.add("Global/AUDIO/MUSIC/STREAMED/" + result.loop + ".rsf",
                   encodeMusic(selected.music, ffmpeg, cancel));
    }
    if (selected.voice.isEmpty() && (code == "GT" || code == "RO" || code == "VI" || code == "PP" || isMusicRound(type)))
        return result; // Keep built-in narration when the source has no matching take.
    const auto raw = temp.filePath("frames.bgra"), clip = temp.filePath("intro.mkv");
    const auto voice = selected.voice;
    const auto music = selected.music;
    double duration = 4;
    if (!voice.isEmpty()) {
        // Decode first to size the animation to the actual localized take.
        const auto pcm = temp.filePath("host.pcm");
        runMedia(ffmpeg, {"-v", "error", "-i", voice, "-ac", "1", "-ar", "24000", "-f", "s16le", pcm}, cancel,
                 pcm);
        duration = std::max(duration, 1.15 + QFileInfo(pcm).size() / 48000.);
    }
    if (duration > 29.96)
        fail(QStringLiteral("Classic round introduction exceeds the 30 second movie limit: ") + type);
    frames(raw, code, classicTitle(type, contentCode), duration, cancel);
    QStringList args{
        "-v",         "error", "-f", "rawvideo", "-pixel_format", "bgra", "-video_size", "640x368",
        "-framerate", "25",    "-i", raw};
    if (!music.isEmpty())
        args << "-stream_loop" << "-1" << "-i" << music;
    if (!voice.isEmpty())
        args << "-i" << voice;
    if (!voice.isEmpty() && !music.isEmpty())
        args << "-filter_complex"
             << "[1:a]volume=0.19[bed];[2:a]adelay=550:all=1[v];[bed][v]amix=inputs=2:normalize=0";
    else if (!voice.isEmpty())
        args << "-af" << "adelay=550:all=1,apad";
    args << "-t" << QString::number(duration) << "-c:v" << "ffv1" << "-c:a" << "pcm_s16le" << clip;
    // The movie is bounded by the frame count and -t above. The PCM byte
    // limit passed to runMedia for the voice would truncate longer FFV1 clips.
    runMedia(ffmpeg, args, cancel);
    result.movie = "BCL-MX_" + code + ".sdi";
    writer.add(language + "/VIDEO/" + result.movie, encodeMovie(model, clip, ffmpeg, cancel));
    return result;
}
} // namespace studio::pack
