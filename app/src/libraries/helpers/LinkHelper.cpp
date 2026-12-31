#include <QUrl>
#include <QCoreApplication>
#include <QString>
#include <QStringList>
#include <QFileInfo>
#include <QDir>
#include <QDesktopServices>
#include <QRegularExpression>
#include <QDebug>

#include "LinkHelper.h"

#include "views/mainWindow/MainWindow.h"
#include "views/tree/KnowTreeView.h"
#include "views/tree/TreeScreen.h"
#include "models/tree/TreeItem.h"
#include "models/tree/KnowTreeModel.h"
#include "libraries/FixedParameters.h"
#include "libraries/helpers/ObjectHelper.h"


LinkHelper::LinkHelper()
{

}


void LinkHelper::gotoReference(QString href)
{
    if(href.length()==0)
        return;

    // Ссылка на ветку: переход к ветке дерева
    if(isHrefBranch(href))
    {
        const QString branchId=getIdFromBranchHref(href);
        KnowTreeView *treeView=find_object<KnowTreeView>("knowTreeView");
        MainWindow *mainWindow=find_object<MainWindow>("mainwindow");

        if(treeView==nullptr || mainWindow==nullptr)
            return;

        KnowTreeModel *treeModel=static_cast<KnowTreeModel*>(treeView->model());
        TreeItem *branchItem=treeModel->getItemById(branchId);

        if(branchItem==nullptr)
            return;

        const QStringList pathToBranch=branchItem->getPathAsField(QStringLiteral("id"));

        if(TreeScreen *treeScreen=find_object<TreeScreen>("treeScreen"))
            treeScreen->ensurePathVisible(pathToBranch);

        mainWindow->setTreePosition(pathToBranch);
        return;
    }

    // Если клик по обычной ссылке
    if(!isHrefInternal(href))
    {
        openLinkWithDesktopServices( href );
    }
    else
    {
        // Иначе клик по "внутренней" ссылке с протоколом "mytetra:"

        // Пролучение ID из ссылки
        QString recordId=getIdFromInternalHref(href);

        // todo: вынести следующий код в отдельный метод главного окна

        KnowTreeView *treeView=find_object<KnowTreeView>("knowTreeView");
        MainWindow *mainWindow=find_object<MainWindow>("mainwindow");

        if(treeView==nullptr || mainWindow==nullptr || treeView->model()==nullptr)
            return;

        // Нахождение ветки, в которой лежит данная запись
        QStringList pathToRecord=static_cast<KnowTreeModel*>(treeView->model())->getRecordPath(recordId);

        // Мёртвая ссылка не умирает молча: пользователю видна причина
        if(pathToRecord.isEmpty())
        {
            qWarning() << "gotoReference: record not found" << recordId;
            if(mainWindow->statusBar!=nullptr)
                mainWindow->statusBar->showMessage(QCoreApplication::translate("MainWindow", "Record not found"));
            return;
        }

        mainWindow->setTreeAndRecordtablePositions(pathToRecord, recordId);
    }
}


bool LinkHelper::openLinkWithDesktopServices(const QString &link)
{
    // Если передан существующий локальный путь, он открывается системным
    // обработчиком напрямую через file:// URL, без вызова shell. Раньше сырая
    // строка уходила в "cmd /C start" (Windows) без кавычек, и метасимволы
    // в пути выполнялись командным интерпретатором как отдельные команды
    QFileInfo directFileInfo(link);
    if(directFileInfo.exists())
        return QDesktopServices::openUrl(QUrl::fromLocalFile(directFileInfo.absoluteFilePath()));

    QUrl url = QUrl(link);

    if(!url.isValid())
        return false;

    QString scheme=url.scheme().toLower();

    // Опасные схемы никогда не открываются
    if(scheme=="javascript" || scheme=="data" || scheme=="vbscript")
        return false;

    // Использовать метод QUrl::isLocalFile() нельзя, так как он просто
    // возвращает true если схема "file" и все.
    // Вместо этого написана специальная функция определения, внешняя это
    // или внутренняя ссылка
    if ( isExternal( url ) || scheme=="mailto" )
    {
        // Для внешних ссылок используется QDesktopServices
        return QDesktopServices::openUrl(url);
    }

    // Локальный file:// URL открывается только если файл существует
    if(scheme=="file")
    {
        QFileInfo fileInfo(url.toLocalFile());
        if(fileInfo.exists())
            return QDesktopServices::openUrl(QUrl::fromLocalFile(fileInfo.absoluteFilePath()));

        return false;
    }

    return false; // Неизвестная схема, ничего не открываем
}


QString LinkHelper::resolveRelativeLink(const QString &workDir,
                                            const QString &href)
{
  if(workDir.isEmpty() || href.isEmpty() ||
     href.contains(QStringLiteral("://")) ||
     href.startsWith(QLatin1Char('#')) ||
     href.startsWith(QStringLiteral("mytetra:")))
    return QString();

  const QString cleanWorkDir=QDir::cleanPath(QDir(workDir).absolutePath());
  const QString absolutePath=QDir::cleanPath(QDir(workDir).absoluteFilePath(href));

  // Только внутрь каталога записи, без выхода наверх
  if(!absolutePath.startsWith(cleanWorkDir+QLatin1Char('/')))
    return QString();

  if(!QFileInfo(absolutePath).isFile())
    return QString();

  return absolutePath;
}


bool LinkHelper::isExternal(const QUrl &url)
{
    // Проверка схемы URL
    QString scheme = url.scheme().toLower();

    QStringList external = QStringList() << "http"
                                         << "https"
                                         << "ftp"
                                         << "sftp";

    return external.contains( scheme );
}


// Прекомпилированные регулярки внутренних ссылок: вызовы идут
// с каждой перекраски якорей и каждого открытия меню (fix/357)
static const QRegularExpression &noteHrefRe(void)
{
    static const QRegularExpression re(QStringLiteral("^")
        + QRegExp::escape(FixedParameters::appTextId)
        + QStringLiteral("://note/(\\w+)$"));
    return re;
}


static const QRegularExpression &branchHrefRe(void)
{
    static const QRegularExpression re(QStringLiteral("^")
        + QRegExp::escape(FixedParameters::appTextId)
        + QStringLiteral("://branch/(\\w+)$"));
    return re;
}


bool LinkHelper::isHrefInternal(QString href)
{
    return noteHrefRe().match(href).hasMatch();
}


QString LinkHelper::getIdFromInternalHref(QString href)
{
    const QRegularExpressionMatch match=noteHrefRe().match(href);

    return match.hasMatch() ? match.captured(1) : QString();
}


bool LinkHelper::isHrefBranch(QString href)
{
    return branchHrefRe().match(href).hasMatch();
}


QString LinkHelper::getIdFromBranchHref(QString href)
{
    const QRegularExpressionMatch match=branchHrefRe().match(href);

    return match.hasMatch() ? match.captured(1) : QString();
}


bool LinkHelper::isHrefTocGo(QString href)
{
    if(href.startsWith(FixedParameters::appTextId+QStringLiteral("://toc-go/")))
        return true;
    else
        return false;
}
