#ifndef _FINDSCREEN_H_
#define	_FINDSCREEN_H_

#include <QWidget>
#include <QMap>
#include <QSet>
#include <QIcon>

class QStandardItemModel;
class QCompleter;
class VariantPrefixProxy;
class QTimer;

class QLineEdit;
class QPushButton;
class QToolButton;
class QShowEvent;
class QHBoxLayout;
class QVBoxLayout;
class QGridLayout;
class QLabel;
class QFrame;
class QCheckBox;
class QProgressDialog;

class KnowTreeModel;
class TreeItem;

class FindTableWidget;

class MtComboBox;

class SemanticIndexDialog;

// Виджет поиска по базе


class FindScreen : public QWidget
{
    Q_OBJECT

public:

    // Режим поиска: Авто = слова, при нуле — смысловой фолбэк по всей базе.
    // "Плоско/FTS5" отдельными режимами не выведены осознанно: FTS внутри
    // лишь предфильтр кандидатов, результат побитово тот же (см. matchWords)
    enum class SearchMethod { Auto=0, ByWords=1, ByMeaning=2 };

    FindScreen(QWidget *parent=nullptr);
    virtual ~FindScreen(void);

    // Предустановка режима извне (пункт меню "Semantic search...")
    void setSearchMethod(SearchMethod method);

public slots:

    void widgetShow(void);
    void widgetHide(void);
    void findClicked(void);
    void setFindText(QString text);

    // Поиск кликнутого тега только в поле тегов: остальные галки
    // на время поиска снимаются и возвращаются обратно, иначе клик
    // ищет слово везде (заголовок, текст...), что неожиданно
    void setFindTag(QString tag);

    // Разбить поле тегов записи на отдельные теги: разделители запятая
    // и точка с запятой, пробелы по краям отбрасываются
    static QStringList splitRecordTags(const QString &tagsField);

    // Точное совпадение тега без выделения списка: проход по полю
    // без аллокаций QStringList на каждую запись
    static bool recordHasTag(const QString &tagsField, const QString &exactTag);

    // Слова запроса текущего поиска: нужны мосту в редактор
    // для прыжка к первому совпадению
    QStringList getSearchWordList(void) const;

    // Применение галки автокомплита из глобальных настроек:
    // выключили — подсказки прячутся и словарь выгружается,
    // включили — пересоберется лениво при следующей паузе.
    // Дергается страницей настроек, сам поиск галку только читает
    void applyAutocompleteSetting(void);

    // Галка прыжка в текст заметки и зависимая галка прыжка только
    // по первому слову: нужны мосту в редактор в selectCell
    bool isJumpToNoteEnabled(void) const;
    bool isJumpFirstWordOnly(void) const;

    // Рекурсивный сбор значений полей ветки и всех подветок в словари.
    // Ключи словарей совпадают с именами полей поиска. Зашифрованные
    // ветки без пароля пропускаются как и в самом поиске.
    // Собираются только поля из fields: таблицы аттачей и разбор
    // меток каждой записи дороги, а фильтр по галкам раньше применялся
    // уже после полного прохода. Пустой набор значит все поля
    // (совместимость и сбор только тегов в InfoFieldEnter наоборот:
    // туда передается явный набор из одного поля).
    // Счетчик прокачанных записей для processEvents во время долгой
    // сборки (чтобы показался прогресс). Ссылкой сквозь рекурсию:
    // метод статический, член класса недоступен. Виджет-владелец
    // нужен гейту прокачки: pumping разрешен только когда главное
    // окно уже показано, иначе на старте падает дерево (см. 500).
    // Прогресс и сворачивание — через owner (FindScreen): сбор тегов
    // в InfoFieldEnter идет с owner=null, без прогресса как раньше
    static void collectBranchValues(const TreeItem *curritem,
                                    QMap<QString, QStringList> &dictionaries,
                                    QSet<QString> &seen,
                                    int &pumpCounter,
                                    QWidget *pumpWidget,
                                    FindScreen *owner=nullptr,
                                    const QSet<QString> &fields=QSet<QString>());

    // Добавить слово в словарь поля. Пустые значения отбрасываются,
    // повторы без учета регистра тоже: пишется первое встречное
    // написание. Дедуп в пределах поля: одно и то же слово из разных
    // полей показывается с каждой своей меткой типа
    static void addDictionaryWord(QMap<QString, QStringList> &dictionaries,
                                   QSet<QString> &seen,
                                   const QString &field,
                                   const QString &word);

    // Иконка типа значения для выпадашки. Рисуется из ресурсов,
    // от шрифтов системы не зависит
    static QIcon completionTypeIcon(const QString &field);

    // Обновить прямые тексты новым языком. Вызывается из
    // MainWindow::retranslateUi
    void retranslateUi(void);


private slots:

    void changedSearchMethod(int pos);

    void enableFindButton(const QString &text);
    void toolsExpandClicked(void);

    void changedWordRegard(int pos);
    void changedHowExtract(int pos);
    void changedTreeSearchArea(int pos);

    void changedFindInName(int state);
    void changedFindInAuthor(int state);
    void changedFindInUrl(int state);
    void changedFindInTags(int state);
    void changedFindInText(int state);
    void changedFindInNameItem(int state);
    void changedFindInAttach(int state);

    void changedJumpToNote(int state);
    void changedJumpFirstWord(int state);

    void onFindTextEdited(const QString &text);
    void onCompleterPause(void);
    void onFieldCompletion(const QString &completion);
    void refreshFieldCompleter(void);

    // Метаданные дерева изменились: отложить пересборку словаря подсказок
    void onTreeMetadataSaved(void);

signals:

    // Сигнал вырабатывается, когда обнаружено что в слоте setFindText()
    // был изменен текст для поиска
    void textChangedFromAnother(const QString&);

    void findClickedAfterAnotherTextChanged(void);

private:

    QHBoxLayout *toolsAreaFindTextAndButton;
    QLineEdit *findText;
    QPushButton *findStartButton;
    QToolButton *toolsExpand;

    QVBoxLayout *toolsAreaCloseButton;
    QPushButton *closeButton;

    QHBoxLayout *toolsAreaComboOption;
    MtComboBox *wordRegard;
    MtComboBox *howExtract;
    MtComboBox *treeSearchArea;

    // Режим поиска (Авто/По словам/По смыслу) + кнопка диалога индекса.
    // В памяти, без сохранения в конфиг: новый ключ EditorConfig тянет
    // версионирование get_parameter_table_N (прототип, feat/280)
    MtComboBox *searchMethod;
    QToolButton *semanticIndexButton;
    // Немодальный диалог индекса (feat/304): один на виджет, повторный
    // клик — поднять существующий (два воркера на один sqlite нельзя)
    SemanticIndexDialog *semanticIndexDlg=nullptr;
    SearchMethod searchMethodValue=SearchMethod::Auto;

    QHBoxLayout *whereFindLine;
    QLabel *whereFindLabel;
    QCheckBox *findInName;
    QCheckBox *findInAuthor;
    QCheckBox *findInUrl;
    QCheckBox *findInTags;
    QCheckBox *findInText;
    QCheckBox *findInNameItem;
    QCheckBox *findInAttach;
    QFrame *jumpSeparator;
    QCheckBox *jumpToNote;
    QCheckBox *jumpFirstWord;

    QHBoxLayout *toolsLine;
    QGridLayout *toolsGrid;

    QVBoxLayout *centralDesktopLayout;

    FindTableWidget *findTable;

    QProgressDialog *progress;

    // Автодополнение строки запроса словами из отмеченных полей.
    // Модель с иконками типов, привод ручной: QLineEdit ищет совпадение
    // всей строки и подсказка после пробела не появилась бы.
    // Отбор строк делает variantPrefixProxy (варианты раскладки
    // и транслита), completer только витрина с пустым префиксом:
    // его собственный contains-фильтр иначе выкинул бы варианты
    QStandardItemModel *fieldCompleterModel=nullptr;
    QCompleter *fieldCompleter=nullptr;
    VariantPrefixProxy *variantPrefixProxy=nullptr;
    bool fieldCompleterEnabled=false;

    // Словарь собирается один раз и дальше только по грязи:
    // пересборка на каждый показ стоила секунд на 100k+ базе.
    // Грязь выставляет onTreeMetadataSaved, чистка в ensureCompleter
    bool completerBuilt=false;
    bool completerDirty=true;

    // Флаг идущей сборки: сборка качает события, повторный вход
    // (таймер паузы, метаданные, showEvent) ждет конца текущей.
    // Иначе выход из программы посреди сборки роняет недособранную
    // модель (см. 500)
    bool completerBuilding=false;

    // Детерминированный прогресс долгой сборки: всего записей,
    // готовых и запрос отмены. Члены а не локалы: collectBranchValues
    // статическая и рекурсивная, счетчики сквозные через нее.
    // Диалог немодальный: ввод не замирает, пользователь видит долю
    QProgressDialog *completerProgress=nullptr;
    int completerProgressDone=0;
    int completerProgressTotal=0;
    bool completerCancelRequested=false;

    // Счетчик прокачанных записей для processEvents во время
    // долгой сборки словаря (чтобы показался прогресс).
    // Локальный для сборки: collectBranchValues статический,
    // счетчик передается ссылкой сквозь рекурсию
    // (сбрасывается перед обходом в refreshFieldCompleter)

    // Пауза в наборе перед подсказкой: дополнять на каждую букву
    // на 100k+ базе значит вешать ввод, подсказка только если
    // пользователь остановился на 1000мс
    QTimer *completerPauseTimer=nullptr;

    bool treeMetadataConnected=false;

    void ensureCompleter(void);
    void doComplete(const QString &text);

    // Прокачка событий во время долгой сборки (см. реализацию).
    // Вызывается из точек долгой сборки вместо голого processEvents
    void pumpWhileBuilding(void);

    void setupFieldCompleter(void);

    void setupFindTextAndButton(void);
    void assemblyFindTextAndButton(void);

    void setupComboOption(void);
    void assemblyComboOption(void);

    void setupCloseButton(void);
    void assemblyCloseButton(void);
    void fixCloseButtonSize(void);

    void setupWhereFindLine(void);
    void assemblyWhereFindLine(void);

    void setupUI(void);
    void assembly(void);

    void setupSignals(void);

    void changedFindInField(QString fieldname, int state);

    void findStart(void);
    void findRecurse(const TreeItem* curritem);

    // Смысловой поиск по векторному индексу (сайдкар + Dense + косинус).
    // Игнорирует галки полей и область ветки: ищется по всей базе
    void findSemantic(void);
    bool findInTextProcess(const QString& text);

    // FTS5-индекс текстов: подготовка кандидатного множества перед поиском.
    // Возвращает true если кандидаты активны (текст проверяется вхождением
    // во множество без чтения файлов). Пустой индекс, короткие слова или
    // шифрованные записи в области поиска дают false: идет линейный поиск
    bool setupFtsSearch(KnowTreeModel *searchModel, const TreeItem *startItem);

    // Пересборка FTS-индекса с отменяемым диалогом. false при отмене:
    // поиск идет линейно
    bool rebuildFtsWithProgress(KnowTreeModel *searchModel);

    // Снапшот записи для параллельной оценки в потоках (П2 503).
    // Только плоские данные: никаких указателей в модель, писатели
    // (автосейв, MCP) во время поиска снапшот не трогают
    struct RecSnap
    {
        QString id;
        QString name;
        QString tags;
        QString author;
        QString url;
        QString attachNames;
        QString plain;
        QString branchName;
        QStringList branchPath;
        int branchSeq=-1;
        bool inCandidates=false;
    };

    struct HitSnap
    {
        int branchSeq=-1;
        QString id;
        QString name;
        QString tags;
    };

    // Ветка для упорядоченного мержа: совпавшая печатается перед
    // первой своей записью, даже если хитов в ней нет
    struct SnapBranch
    {
        QString name;
        QStringList path;
        QString branchId;
        bool matched=false;
        int firstSnap=-1;
    };

    // Чистая проверка текста по группам вариантов слов запроса.
    // Группа совпала если совпал любой ее вариант (раскладка, транслит).
    // Общее ядро для линейного пути и потоков: поведение одно,
    // дублирования нет.
    // Сырой проход без схлопываний, побайтово честно
    static bool matchWordsRaw(const QString &text,
                              const QList<QStringList> &groups,
                              bool wholeWord,
                              bool matchAll);

    // Проверка со вторым шансом: если сырой проход не совпал,
    // повторяется по схлопнутому тексту и группам (ё->е, ь/ъ
    // выброшены). Поэтому мед находит мёд и наоборот, кон — конь.
    // Вызывается везде вместо прямого matchWordsRaw
    static bool matchWords(const QString &text,
                           const QList<QStringList> &groups,
                           bool wholeWord,
                           bool matchAll);

    // Проверка записи из снапшота в потоке: только чтение своих полей
    static bool matchSnapRecord(const RecSnap &snap,
                                const QList<QStringList> &groups,
                                bool wholeWord,
                                bool matchAll,
                                bool checkName,
                                bool checkAuthor,
                                bool checkUrl,
                                bool checkTags,
                                bool checkAttach,
                                bool checkText);

    // Параллельный путь поиска при активном FTS: снапшот области,
    // оценка чанками в пуле потоков, хиты в таблицу по порядку.
    // Прогресс и отмена как в линейном пути
    void findParallel(const TreeItem *startItem);

    // Снапшот поддерева в плоский вектор в порядке линейного обхода
    void collectSnaps(const TreeItem *curritem,
                      QVector<RecSnap> &snaps,
                      QVector<SnapBranch> &branches,
                      const QHash<QString, QString> &plains,
                      const QSet<QString> &candidates,
                      int &branchSeq);

    void switchToolsExpand(bool flag);

    // Разбить строку на слова: разделители пробел, пунктуация и кавычки.
    // Кавычки группируют фразу с пробелами в одно слово.
    // Статический: то же разбиение нужно потокам проверки (см. matchWords)
    static QStringList textDelimiterDecompose(QString text);


    // Поля, где нужно искать (Заголовок, текст, теги...)
    QMap<QString, bool> searchArea;

    // Список слов, которые нужно искать
    QStringList searchWordList;

    // Пословные группы вариантов (раскладка, транслит): строятся
    // из searchWordList в findClicked, ядро matchWords проверяет OR
    // внутри группы. Плоский список для моста в редактор отдает
    // getSearchWordList
    QList<QStringList> searchWordGroups;

    // Кандидаты FTS5-индекса текстов для текущего поиска.
    // Активны только когда текст ищется через индекс: проверка
    // вхождения идет множеством без чтения файлов, совпадение
    // подтверждается обычной проверкой для точной семантики
    QSet<QString> ftsCandidates;
    bool ftsActive=false;

    // Разовый режим строгого совпадения тега (клик по тегу):
    // ищется тег целиком без учета регистра, подстроки не катят
    bool exactTagMode;
    QString exactTag;

    int totalProgressCounter;

    int cancelFlag;

    bool isUnsearchCryptBranchPresent; // Флаг, определяющий, были ли непросмотренные ветки при поиске (зашированные ветки, но пароль небыл введен)

protected:
    void showEvent(QShowEvent *event) override;
};

#endif	/* _FINDSCREEN_H_ */

