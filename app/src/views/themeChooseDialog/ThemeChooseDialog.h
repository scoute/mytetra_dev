#ifndef THEMECHOOSEDIALOG_H
#define THEMECHOOSEDIALOG_H

#include <QAbstractButton>
#include <QColor>
#include <QDialog>
#include <QString>

class QButtonGroup;
class QGridLayout;
class QLabel;
class QPushButton;
class QEvent;
class QPaintEvent;


// Карточка выбора темы: мини-превью интерфейса и название.
// Рисуется сама, чтобы превью не зависело от текущей темы
class ThemePreviewButton : public QAbstractButton
{
    Q_OBJECT

public:
    struct Colors
    {
        QColor window;
        QColor panel;
        QColor text;
        QColor accent;
        QColor line;
        QColor folder;
        QColor green;
        QColor red;
    };

    ThemePreviewButton(const QString &themeName,
                       const QString &title,
                       const Colors &colors,
                       QWidget *parent=nullptr);

    QSize sizeHint(void) const override;

    QString themeName(void) const;

protected:
    void paintEvent(QPaintEvent *event) override;
    void changeEvent(QEvent *event) override;

private:
    QString m_themeName;
    QString m_title;
    Colors m_colors;
};


// Первый запуск: выбор одной из четырёх тем оформления.
// Модальное окно; клик по карточке сразу применяет тему,
// кнопка ОК просто закрывает окно
class ThemeChooseDialog : public QDialog
{
    Q_OBJECT

public:
    explicit ThemeChooseDialog(const QString &currentTheme,
                               QWidget *parent=nullptr);

    QString selectedTheme(void) const;

signals:
    void themeSelected(const QString &themeName);

private slots:
    void onThemeClicked(void);

private:
    QButtonGroup *m_group=nullptr;
    QLabel *m_titleLabel=nullptr;
    QLabel *m_hintLabel=nullptr;
    QString m_selectedTheme;
};

#endif // THEMECHOOSEDIALOG_H
