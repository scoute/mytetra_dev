#ifndef ICONHELPER_H
#define ICONHELPER_H

#include <QIcon>
#include <QPixmap>
#include <QString>
#include <functional>

class QObject;

// Подменяет иконки интерфейса для тем с собственным набором
// (Juicy Duotone и Juicy Duotone Dark). Обычные темы возвращают исходные ресурсы
class IconHelper
{
public:
    // Включает набор иконок по имени темы ("juicy", "juicy_dark" или пусто - стандартные)
    // и обновляет уже созданные действия и кнопки
    static void setIconTheme(const QString &themeName);
    static QString currentIconTheme(void);

    // Возвращает путь к иконке с учётом активного набора иконок
    static QString resolve(const QString &path);

    // Создает QIcon/QPixmap с запоминанием исходного пути для обновления
    static QIcon icon(const QString &path);
    static QPixmap pixmap(const QString &path);

    // Перекрашивает/подменяет иконки уже созданных виджетов и действий
    static void refreshIcons(void);

    // Колбэк для составных иконок (например, цвет текста поверх иконки):
    // вызывается после смены набора иконок, пока owner существует
    static void addThemeChangeCallback(QObject *owner,
                                       std::function<void()> callback);

private:
    static QString juicyKeyForFile(const QString &baseName);

    static QString s_iconTheme;
};

#endif // ICONHELPER_H
