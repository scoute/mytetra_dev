#include <QDebug>
#include <QObject>
#include <QMessageBox>
#include <QGuiApplication>
#include <QString>
#include <QDomNode>
#include <QTime>
#include <QTextCodec>

#include <iostream>

#include "DebugHelper.h"
#include "views/mainWindow/MainWindow.h"
#include "libraries/ActionLogger.h"
#include "libraries/GlobalParameters.h"
#include "models/appConfig/AppConfig.h"

#include "libraries/AppContext.h"
#include "models/appConfig/AppConfigGeneral.h"

using namespace std;

void logPrint(char *lpszText, ...)
{
  va_list argList;
  FILE *pFile;

  // открываем лог-файл для добавления данных
  if((pFile = fopen("mytetralog.txt", "a+")) == nullptr)
  {
    printf("\nLog file not writable\n");
    return;
  }

  // инициализируем список аргументов
  va_start(argList, lpszText);

  // пишем текст в файл
  vfprintf(pFile, lpszText, argList);
  // putc('\n', pFile);

  // пишем текст на экран
  vprintf(lpszText, argList);

  // закрываем файл
  fclose(pFile);
  va_end(argList);

  // успешное завершение
  return;
}

void criticalError(QString message)
{
  QMap<QString, QString> data;
  data["errorMessage"]=message;

  if(AppContext::instance().actionLogger()!=nullptr)
    AppContext::instance().actionLogger()->addAction("criticalError", data);

  qDebug() << " ";
  qDebug() << "---------------";
  qDebug() << "Critical error!";
  qDebug() << "---------------";
  qDebug() << message;
  qDebug() << "---------------";
  qDebug() << " ";

  // Headless-режимы (sync-CLI, MCP, offscreen, нет главного окна):
  // модалка с parent=nullptr вешает процесс навсегда. Пишем в stderr
  // и завершаемся сразу (fix/355)
  const bool headless=AppContext::instance().globalParameters()!=nullptr
      && AppContext::instance().globalParameters()->getSyncHeadlessMode();
  const bool offscreen=qApp!=nullptr
      && QGuiApplication::platformName()==QStringLiteral("offscreen");
  const bool noWindow=AppContext::instance().mainWindow()==nullptr;

  if(headless || offscreen || noWindow)
  {
    fprintf(stderr, "Critical error! %s\nProgram was closed.\n", qPrintable(message));
    fflush(stderr);
    exit(1);
  }

  QMessageBox::critical(AppContext::instance().mainWindow(), "Critical error",
                        message+"\n\nProgramm was closed.",
                        QMessageBox::Ok);

  exit(1);
}

void smartPrintDebugMessage(QString msg)
{
    if(AppContext::instance().globalParameters()->getTargetOs()=="any" ||
       AppContext::instance().globalParameters()->getTargetOs()=="meego")
    {
        QTime currTime = QTime::currentTime();
        QString timeText=currTime.toString("hh:mm:ss");
        msg=timeText+" "+msg;

        // unsigned int messageLen=msg.toLocal8Bit().size();
        // fwrite(msg.toLocal8Bit().data(), sizeof(char), messageLen, stderr);

        // Установка кодека для нормальной работы консоли
        if(AppContext::instance().globalParameters()->getConsoleCodepage()!=AppContext::instance().globalParameters()->getSystemCodepage() &&
           AppContext::instance().globalParameters()->getConsoleCodepage().size()>0) {
            QTextCodec::setCodecForLocale(QTextCodec::codecForName( AppContext::instance().globalParameters()->getConsoleCodepage().toLatin1() ));
        }

        cout << msg.toLocal8Bit().data();

        // Установка кодека для дальнейшей нормальной работы файловых инструкций
        if(AppContext::instance().globalParameters()->getConsoleCodepage()!=AppContext::instance().globalParameters()->getSystemCodepage() &&
           AppContext::instance().globalParameters()->getSystemCodepage().size()>0) {
            QTextCodec::setCodecForLocale(QTextCodec::codecForName( AppContext::instance().globalParameters()->getSystemCodepage().toLatin1() ));
        }

    }

    // В Android пока неясно, как смотреть поток ошибок, для андроида qDebug() не переопределяется
}

// Обработчик (хендлер) вызовов qDebug()
// Внутри этого обработчика нельзя использовать вызовы qDebug(), т. к. получится рекурсия
#if QT_VERSION < 0x050000
void myMessageOutput(QtMsgType type, const char *msg)
#else
void myMessageOutput(QtMsgType type, const QMessageLogContext &context, const QString &msgText)
#endif
{
    QString additionInfo;

 #if QT_VERSION >= 0x050000
    Q_UNUSED(context)

    // Получаем имя файла без пути
    QByteArray file = context.file ? QByteArray(context.file) : QByteArray();
    if (file.contains('/')) {
        file = file.mid(file.lastIndexOf('/') + 1);
    }

    // Получаем имя функции
    QByteArray function = context.function ? QByteArray(context.function) : QByteArray("unknown");

    additionInfo = QString(" File:%1:%2 Func:%3").
                   arg(QString(file)).
                   arg(context.line).
                   arg(QString(function));
 #endif

 #if QT_VERSION < 0x050000
    QString msgText( QString::fromUtf8(msg) );
 #endif

 // Пока идет инициализация конфигурации программы
 if(!AppContext::instance().appConfig()->is_init())
 {
  smartPrintDebugMessage("[INI] "+msgText+"\n");
  return;
 }

 // Если в конфигурации запрещен вывод отладочных сообщений
 if(!AppContext::instance().appConfig()->generalSection()->get_printdebugmessages())
  return;

 QString printText = msgText + additionInfo; // msgText + additionInfo

 switch (type) {
   case QtDebugMsg:
       smartPrintDebugMessage("[DBG] "+printText+"\n");
       break;
   case QtWarningMsg:
       smartPrintDebugMessage("[WRN] "+printText+"\n");
       break;
   case QtCriticalMsg:
       smartPrintDebugMessage("[CRERR] "+printText+"\n");
       break;
   case QtFatalMsg:
       smartPrintDebugMessage("[FTERR] "+printText+"\n");
       abort();
#if (QT_VERSION >= QT_VERSION_CHECK(5, 5, 0))
   case QtInfoMsg:
       smartPrintDebugMessage("[INF] "+printText+"\n");
       break;
#endif
 }

 // #endif
}

void setDebugMessageHandler()
{

 // Для десктопных операционок можно переустановить обработчик qDebug()
 // Для Андроида переустановка qDebug() приводит к невозможности получения отладочных сообщений в удаленном отладчике
 if(AppContext::instance().globalParameters()->getTargetOs()=="any" ||
    AppContext::instance().globalParameters()->getTargetOs()=="meego")
  {

   #if QT_VERSION < 0x050000
    qInstallMsgHandler(myMessageOutput);
   #else
    qInstallMessageHandler(myMessageOutput);
   #endif
  }

}

// Функция-помощник при отладке генерации XML-кода. Преобразует узел DOM в строку
QString xmlNodeToString(QDomNode xmlData)
{
  // Если узел представляет собой полностью документ
  if(xmlData.isDocument())
  {
    // Значит этот узел можно напрямую преобразовать
    // в документ, а потом в XML строку
    return xmlData.toDocument().toString();
  }
  else
  {
    // Иначе узел не является документом, и его нужно обрабатывать по-другому

    // Строка, где будет размещен XML код
    QString xmlcode;

    // Поток, связаный со строкой, в который будет направляться XML код узла
    QTextStream stream(&xmlcode, QIODevice::WriteOnly);

    // XML документ записывается в поток, после чего автоматом окажется в строке xmlcode
    xmlData.save(stream, 1);

    return xmlcode;
  }
}

// Рекурсивная печать дерева объектов, т.к. dumpObjectInfo() и dumpObjectTree() не работают
void printObjectTreeRecurse(QObject *pobj)
{
  static int indent=0;

  QObjectList olist;

  olist=pobj->children();

  for(int i=0;i<olist.size();++i)
  {
    QObject *currobj;
    currobj=olist.at(i);

    QString indentline=".";
    for(int j=0;j<indent;j++)indentline=indentline+".";

    if((currobj->objectName()).length()==0)
      qDebug("%s%s", indentline.toLocal8Bit().data(),
                     currobj->metaObject()->className() );
    else
      qDebug("%s%s, NAME %s", indentline.toLocal8Bit().data(),
                              currobj->metaObject()->className(),
                              (currobj->objectName()).toLocal8Bit().data() );

    indent++;
    printObjectTreeRecurse(currobj);
    indent--;
  }
}

// Печать дерева объектов, основная функция
void printObjectTree(void)
{
  qDebug() << "Object tree";

  printObjectTreeRecurse(AppContext::instance().mainWindow());
}

//DebugHelper::DebugHelper()
//{

//}
