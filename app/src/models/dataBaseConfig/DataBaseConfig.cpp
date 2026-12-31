#include <QFile>
#include <QDebug>
#include <QTextCodec>
#include <QSettings>

#include "DataBaseConfig.h"

#include "models/appConfig/AppConfig.h"
#include "libraries/GlobalParameters.h"
#include "libraries/helpers/DebugHelper.h"
#include "libraries/AppContext.h"
#include "models/appConfig/AppConfigStorage.h"

// Объект для работы с конфигурацией (с настройками) базы данных
// Конфигурация базы данных хранится в файле database.ini

// Под базой данных понимается совокупность файлов - корневой mytetra.xml 
// и все директории и файлы с записями

// Конструктор объекта настройки БД
DataBaseConfig::DataBaseConfig(QObject *pobj)
{
 Q_UNUSED(pobj);

 conf=nullptr;
 is_init_flag=false;
}

// Деструктор объекта настройки БД
DataBaseConfig::~DataBaseConfig()
{
 // Гарда conf: см. AppConfig::~AppConfig (fix/537)
 if(is_init_flag && conf!=nullptr)
  {
   qDebug() << "Save database config file";
   conf->sync();
  }
}

void DataBaseConfig::init(void)
{
 // Создается имя файла конфигурации
 // QString configFileName=AppContext::instance().globalParameters()->getWorkDirectory()+"/"+AppContext::instance().appConfig()->storageSection()->get_tetradir()+"/database.ini";
 QString configFileName=AppContext::instance().appConfig()->storageSection()->get_tetradir()+"/database.ini";

 // Проверяется, есть ли файл конфигурации
 QFile confFile(configFileName);
 if(!confFile.exists())
  {
   // Если файла нет, создается конфигфайл с начальным содержимым
   QSettings tempConf(configFileName, QSettings::IniFormat);
   tempConf.setIniCodec( QTextCodec::codecForName("UTF-8") );

   tempConf.setValue("version", 1);
   tempConf.setValue("crypt_mode", 0);
   tempConf.setValue("crypt_check_salt", "");
   tempConf.setValue("crypt_check_hash", "");
   tempConf.setValue("middle_hash_check_data", "");

   tempConf.sync();

  }

 // database.ini содержит соль и проверочный хеш пароля: это материал
 // для офлайн-перебора, файл не должен быть доступен другим пользователям.
 // Права выставляются и для существующего файла (fix/352): скопированная
 // база или умолчание umask иначе оставят его читаемым для всех
 QFile::setPermissions(configFileName,
                       QFile::ReadUser | QFile::WriteUser);

 // Создается указатель на объект хранилища конфигурации
 conf=new QSettings(configFileName, QSettings::IniFormat, this);
 conf->setIniCodec( QTextCodec::codecForName("UTF-8") );

 conf->sync();

 is_init_flag=true;
}

bool DataBaseConfig::is_init(void)
{
 return is_init_flag;
}

// Получение параметра по имени в виде строки с проверкой его существования
QString DataBaseConfig::get_parameter(QString name)
{
 if(conf==nullptr)
  criticalError("DataBaseConfig is not initialized");

 QString t=conf->value(name).toString();

 if(t.length()==0)
  criticalError("In database config not found parameter " + name);

 return t;
}

int DataBaseConfig::get_crypt_mode(void)
{
 if(conf==nullptr)
  return 0;

 return conf->value("crypt_mode", 0).toInt();
}

void DataBaseConfig::set_crypt_mode(int mode)
{
 if(conf==nullptr)
  return;

 conf->setValue("crypt_mode", mode);
}

QString DataBaseConfig::get_crypt_check_salt(void)
{
 if(conf==nullptr)
  return QString();

 // Nullable-ключ (fix/548): пусто пока пароль не задан. Читать через
 // conf->value напрямую: get_parameter() роняет программу criticalError
 // на пустом значении (тот же паттерн что EditorConfig, см. AGENTS.md)
 return conf->value("crypt_check_salt", "").toString();
}

void DataBaseConfig::set_crypt_check_salt(QString salt)
{
 if(conf==nullptr)
  return;

 conf->setValue("crypt_check_salt", salt);
}

QString DataBaseConfig::get_crypt_check_hash(void)
{
 if(conf==nullptr)
  return QString();

 // Nullable-ключ (fix/548): см. get_crypt_check_salt
 return conf->value("crypt_check_hash", "").toString();
}

void DataBaseConfig::set_crypt_check_hash(QString hash)
{
 if(conf==nullptr)
  return;

 conf->setValue("crypt_check_hash", hash);
}

QString DataBaseConfig::get_middle_hash_check_data(void)
{
 if(conf==nullptr)
  return QString();

 // Nullable-ключ (fix/548): пусто пока не включено сохранение пароля
 // или база старая. Падение здесь роняло перешифровку (reencryptAll)
 // и проверку сохраненного пароля (checkMiddleHash)
 return conf->value("middle_hash_check_data", "").toString();
}

void DataBaseConfig::set_middle_hash_check_data(QString hash)
{
 if(conf==nullptr)
  return;

 conf->setValue("middle_hash_check_data", hash);
}

QString DataBaseConfig::get_cryptSalt(void)
{
 // Гард на неинициализированный конфиг (fix/437): XChaCha-путь по
 // умолчанию читает соль при первом шифровании, а без init() (проба,
 // ранний старт) это был segfault вместо понятного отказа
 if(conf==nullptr)
  return QString();

 return conf->value("cryptSalt", "").toString();
}

void DataBaseConfig::set_cryptSalt(QString salt)
{
 if(conf==nullptr)
  return;

 conf->setValue("cryptSalt", salt);
 conf->sync();
}

void DataBaseConfig::sync(void)
{
 if(conf==nullptr)
  return;

 conf->sync();
}

// --------------------
// Номер версии конфига
// --------------------

int DataBaseConfig::get_config_version(void)
{
 if(conf==nullptr)
  return 0;

 if(conf->contains("version"))
  return conf->value("version").toInt();
 else
  return 0;
}

void DataBaseConfig::set_config_version(int i)
{
 if(conf==nullptr)
  return;

 conf->setValue("version", i);
}
