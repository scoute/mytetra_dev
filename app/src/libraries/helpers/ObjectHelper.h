#ifndef OBJECTHELPER_H
#define OBJECTHELPER_H

#include <QObject>
#include <QGuiApplication>
#include <cstdio>

#include "libraries/AppContext.h"
#include "libraries/GlobalParameters.h"

#include "libraries/helpers/DebugHelper.h"

// Функции для работы с объектами QObject


// Headless-контекст (sync-CLI, MCP/offscreen): отказ find_object —
// nullptr для вызывающего, а не exit(1) посреди протокола (fix/356)
inline bool findObjectHeadless(void)
{
    if(AppContext::instance().globalParameters()!=nullptr
       && AppContext::instance().globalParameters()->getSyncHeadlessMode())
        return true;

    return qApp!=nullptr && QGuiApplication::platformName()==QStringLiteral("offscreen");
}


// Поиск объекта от корня по имени
template <class X> inline X *find_object(QString objectName)
{
    // P3: корень из AppContext вместо файлового extern-глобала.
    // До setMainWindow (пробы без GUI) root null - как и раньше
    QObject *findObj;
    QObject *root=reinterpret_cast<QObject *>(AppContext::instance().mainWindow());

    // Если в момент обращения основного окна еще нет
    if (!root)
    {
        return nullptr;
    }

    // Если запрошен сам корень
    if(objectName=="mainwindow")
    {
        QObject *mvp=qobject_cast<X *>(root);

        if(mvp->metaObject()->className()!=root->metaObject()->className())
        {
            // Если запрошенный класс объекта не является классом главного окна
            fprintf(stderr, "find_object(): Can't find mainwindow object. Check <type> in function call\n");
            if(findObjectHeadless())
                return nullptr;
            exit(1);
        }
        else
            return qobject_cast<X *>(root);
    }

    // Запрошен обычный объект, надо его найти
    // findObj=qFindChild<X *>(root, objectName);
    findObj=root->findChild<X *>(objectName);

    if(!findObj)
    {
        // Если объекта с указанным именем не найдено
        // print_object_tree();
        fprintf(stderr, "find_object(): Can't find object with name %s\n",qPrintable(objectName));

        if(findObjectHeadless())
            return nullptr;

        printObjectTree();

        /*
        QList<QWidget *> widgets = root->findChildren<QWidget *>();
        foreach (QWidget* b, widgets)
            printf("Obj: %s\n", qPrintable( b->objectName() ) );
        */

        exit(1);
    }
    else
    {
        // Объект был найден, и нужно преобразовать указатель на него
        // к указателю c заданным в шаблоне типом
        X *obj=qobject_cast<X *>(findObj);

        if(obj==0)
        {
            // Если найденный объект не может быть преобразован к заданному в шаблоне типу
            fprintf(stderr, "find_object(): Object %s find, but can't convert type. Check <type> in function call\n",qPrintable(objectName));
            if(findObjectHeadless())
                return nullptr;
            exit(1);
        }
        else
            return obj; // Объект найден нормально
    }

    return nullptr;
}


//class ObjectHelper
//{
//public:
//    ObjectHelper();
//};

#endif // OBJECTHELPER_H
