#include <QButtonGroup>
#include <QDialogButtonBox>
#include <QEvent>
#include <QFont>
#include <QGridLayout>
#include <QLabel>
#include <QPainter>
#include <QPainterPath>
#include <QPaintEvent>
#include <QPushButton>
#include <QVBoxLayout>

#include "ThemeChooseDialog.h"


ThemePreviewButton::ThemePreviewButton(const QString &themeName,
                                       const QString &title,
                                       const Colors &colors,
                                       QWidget *parent)
    : QAbstractButton(parent),
      m_themeName(themeName),
      m_title(title),
      m_colors(colors)
{
    setCheckable(true);
    setText(title);
    setToolTip(title);
    setCursor(Qt::PointingHandCursor);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    setFixedHeight(150);
    setMinimumWidth(210);
}


QSize ThemePreviewButton::sizeHint(void) const
{
    return QSize(220, 150);
}


QString ThemePreviewButton::themeName(void) const
{
    return m_themeName;
}


void ThemePreviewButton::changeEvent(QEvent *event)
{
    QAbstractButton::changeEvent(event);

    if(event->type()==QEvent::EnabledChange ||
       event->type()==QEvent::FontChange ||
       event->type()==QEvent::PaletteChange ||
       event->type()==QEvent::StyleChange)
    {
        update();
    }
}


void ThemePreviewButton::paintEvent(QPaintEvent *event)
{
    Q_UNUSED(event)

    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);

    const QRectF outer=QRectF(rect()).adjusted(1.5, 1.5, -1.5, -1.5);
    QColor cardBackground=palette().color(QPalette::Button);
    QColor cardText=palette().color(QPalette::ButtonText);
    QColor border=palette().color(QPalette::Mid);

    if(underMouse())
        border=palette().color(QPalette::Highlight);
    if(isChecked())
        border=palette().color(QPalette::Highlight);

    p.setPen(QPen(border, isChecked() ? 2.0 : 1.0));
    p.setBrush(cardBackground);
    p.drawRoundedRect(outer, 10, 10);

    // Мини-превью окна в цветах выбранной темы
    const QRectF preview(12, 12, width()-24, height()-52);

    p.setPen(QPen(m_colors.line, 1.0));
    p.setBrush(m_colors.window);
    p.drawRoundedRect(preview, 6, 6);

    p.save();
    QPainterPath clip;
    clip.addRoundedRect(preview.adjusted(1, 1, -1, -1), 5, 5);
    p.setClipPath(clip);

    // Верхняя панель инструментов с цветными кнопками
    const QRectF toolbar(preview.left(), preview.top(),
                         preview.width(), 15);
    p.fillRect(toolbar, m_colors.panel);
    p.setPen(QPen(m_colors.line, 1.0));
    p.drawLine(toolbar.bottomLeft(), toolbar.bottomRight());

    const QColor toolColors[]={m_colors.folder, m_colors.accent,
                               m_colors.green, m_colors.red};
    for(int i=0; i<4; ++i)
    {
        p.setPen(Qt::NoPen);
        p.setBrush(toolColors[i]);
        p.drawRoundedRect(QRectF(toolbar.left()+6+i*11,
                                 toolbar.top()+4.5, 7, 6), 1.5, 1.5);
    }
    p.setPen(QPen(m_colors.line, 1.2, Qt::SolidLine, Qt::RoundCap));
    for(int i=0; i<3; ++i)
        p.drawLine(QPointF(toolbar.right()-42+i*10, toolbar.top()+7.5),
                   QPointF(toolbar.right()-37+i*10, toolbar.top()+7.5));

    // Левая панель дерева веток
    const QRectF sidebar(preview.left(), toolbar.bottom()+1,
                         preview.width()*0.30,
                         preview.height()-toolbar.height()-1);
    p.fillRect(sidebar, m_colors.panel);
    p.setPen(QPen(m_colors.line, 1.0));
    p.drawLine(sidebar.topRight(), sidebar.bottomRight());

    // Папка и строки дерева
    p.setPen(QPen(m_colors.text, 1.0));
    p.setBrush(m_colors.folder);
    p.drawRoundedRect(QRectF(sidebar.left()+5, sidebar.top()+6, 12, 8), 2, 2);

    p.setPen(QPen(m_colors.line, 1.5, Qt::SolidLine, Qt::RoundCap));
    for(int i=0; i<3; ++i)
    {
        const qreal y=sidebar.top()+24+i*9;
        p.drawLine(QPointF(sidebar.left()+6, y),
                   QPointF(sidebar.left()+sidebar.width()-9-(i==1 ? 9 : 0), y));
    }

    // Список записей справа: выделенная строка и ещё одна запись
    const QRectF content(sidebar.right()+1, toolbar.bottom()+1,
                         preview.width()-sidebar.width()-1,
                         preview.height()-toolbar.height()-1);
    p.setPen(Qt::NoPen);
    p.setBrush(m_colors.accent);
    p.drawRoundedRect(QRectF(content.left()+6, content.top()+6,
                             content.width()-12, 8), 2, 2);
    p.setPen(QPen(m_colors.text, 1.4, Qt::SolidLine, Qt::RoundCap));
    p.drawLine(QPointF(content.left()+8, content.top()+22),
               QPointF(content.right()-24, content.top()+22));
    p.setPen(QPen(m_colors.line, 1.4, Qt::SolidLine, Qt::RoundCap));
    p.drawLine(QPointF(content.left()+8, content.top()+30),
               QPointF(content.right()-36, content.top()+30));

    // Область заметки ниже списка: текст и ссылка акцентом
    const QRectF note(content.left()+6, content.top()+36,
                      content.width()-12, content.height()-42);
    p.setPen(QPen(m_colors.line, 1.0));
    p.setBrush(m_colors.panel);
    p.drawRoundedRect(note, 4, 4);

    p.setPen(QPen(m_colors.text, 1.7, Qt::SolidLine, Qt::RoundCap));
    p.drawLine(QPointF(note.left()+6, note.top()+8),
               QPointF(note.right()-14, note.top()+8));
    p.drawLine(QPointF(note.left()+6, note.top()+15),
               QPointF(note.left()+note.width()*0.55, note.top()+15));
    p.setPen(QPen(m_colors.accent, 1.7, Qt::SolidLine, Qt::RoundCap));
    p.drawLine(QPointF(note.left()+6, note.top()+22),
               QPointF(note.left()+note.width()*0.42, note.top()+22));

    p.restore();

    // Название темы
    QFont titleFont=font();
    titleFont.setBold(isChecked());
    p.setFont(titleFont);
    p.setPen(cardText);
    const QRectF titleRect(8, preview.bottom()+7,
                           width()-16, height()-preview.bottom()-14);
    p.drawText(titleRect, Qt::AlignHCenter | Qt::AlignVCenter, m_title);
}

ThemeChooseDialog::ThemeChooseDialog(const QString &currentTheme,
                                     QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(tr("Choose interface theme"));
    setModal(true);
    setSizeGripEnabled(false);

    QVBoxLayout *rootLayout=new QVBoxLayout(this);
    rootLayout->setContentsMargins(20, 18, 20, 16);
    rootLayout->setSpacing(10);

    m_titleLabel=new QLabel(tr("Choose interface theme"), this);
    QFont titleFont=m_titleLabel->font();
    titleFont.setBold(true);
    titleFont.setPointSize(titleFont.pointSize()+4);
    m_titleLabel->setFont(titleFont);
    rootLayout->addWidget(m_titleLabel);

    m_hintLabel=new QLabel(
        tr("Click a theme to apply it instantly. You can change it later in View → Themes."),
        this);
    m_hintLabel->setWordWrap(true);
    rootLayout->addWidget(m_hintLabel);

    m_group=new QButtonGroup(this);
    m_group->setExclusive(true);

    ThemePreviewButton::Colors defaultColors;
    defaultColors.window=QColor("#f3f5f8");
    defaultColors.panel=QColor("#ffffff");
    defaultColors.text=QColor("#1e232d");
    defaultColors.accent=QColor("#2563eb");
    defaultColors.line=QColor("#c5cddb");
    defaultColors.folder=QColor("#facc15");
    defaultColors.green=QColor("#16a34a");
    defaultColors.red=QColor("#dc2626");

    ThemePreviewButton::Colors darkColors;
    darkColors.window=QColor("#19232d");
    darkColors.panel=QColor("#232731");
    darkColors.text=QColor("#dfe1e2");
    darkColors.accent=QColor("#346792");
    darkColors.line=QColor("#455364");
    darkColors.folder=QColor("#87aade");
    darkColors.green=QColor("#16a34a");
    darkColors.red=QColor("#dc2626");

    ThemePreviewButton::Colors juicyColors;
    juicyColors.window=QColor("#f3f5f8");
    juicyColors.panel=QColor("#ffffff");
    juicyColors.text=QColor("#1e232d");
    juicyColors.accent=QColor("#2563eb");
    juicyColors.line=QColor("#dce1eb");
    juicyColors.folder=QColor("#facc15");
    juicyColors.green=QColor("#16a34a");
    juicyColors.red=QColor("#dc2626");

    ThemePreviewButton::Colors juicyDarkColors;
    juicyDarkColors.window=QColor("#1b1e26");
    juicyDarkColors.panel=QColor("#232731");
    juicyDarkColors.text=QColor("#e6e9ef");
    juicyDarkColors.accent=QColor("#3b82f6");
    juicyDarkColors.line=QColor("#323846");
    juicyDarkColors.folder=QColor("#facc15");
    juicyDarkColors.green=QColor("#4ade80");
    juicyDarkColors.red=QColor("#f87171");

    QGridLayout *grid=new QGridLayout();
    grid->setHorizontalSpacing(12);
    grid->setVerticalSpacing(12);

    auto addCard=[&](int row, int col,
                     const QString &themeName,
                     const QString &title,
                     const ThemePreviewButton::Colors &colors)
    {
        ThemePreviewButton *card=new ThemePreviewButton(themeName, title, colors, this);
        m_group->addButton(card);
        grid->addWidget(card, row, col);

        if(themeName==currentTheme)
        {
            card->setChecked(true);
            m_selectedTheme=themeName;
        }

        connect(card, &QAbstractButton::clicked,
                this, &ThemeChooseDialog::onThemeClicked);
    };

    addCard(0, 0, QStringLiteral("default"),
            tr("Default"), defaultColors);
    addCard(0, 1, QStringLiteral("dark"),
            tr("Dark"), darkColors);
    addCard(1, 0, QStringLiteral("juicy"),
            tr("Juicy Duotone"), juicyColors);
    addCard(1, 1, QStringLiteral("juicy_dark"),
            tr("Juicy Duotone Dark"), juicyDarkColors);

    rootLayout->addLayout(grid);

    if(m_selectedTheme.isEmpty())
    {
        m_selectedTheme=QStringLiteral("default");

        const QList<QAbstractButton *> buttons=m_group->buttons();
        for(QAbstractButton *button : buttons)
        {
            if(ThemePreviewButton *card=qobject_cast<ThemePreviewButton *>(button))
                if(card->themeName()==m_selectedTheme)
                    card->setChecked(true);
        }
    }

    QDialogButtonBox *buttonBox=new QDialogButtonBox(QDialogButtonBox::Ok, this);
    connect(buttonBox, &QDialogButtonBox::accepted,
            this, &QDialog::accept);
    rootLayout->addWidget(buttonBox);

    if(QPushButton *okButton=buttonBox->button(QDialogButtonBox::Ok))
    {
        okButton->setDefault(true);
        okButton->setAutoDefault(true);
    }

    setMinimumWidth(500);
}


QString ThemeChooseDialog::selectedTheme(void) const
{
    return m_selectedTheme;
}


void ThemeChooseDialog::onThemeClicked(void)
{
    ThemePreviewButton *card=qobject_cast<ThemePreviewButton *>(sender());

    if(card==nullptr)
        return;

    m_selectedTheme=card->themeName();
    emit themeSelected(m_selectedTheme);
}
