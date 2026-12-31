#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QMessageBox>
#include <QProgressDialog>
#include <QInputDialog>
#include <QLineEdit>
#include <QRegularExpression>
#include <QTextCursor>
#include <QTextDocument>
#include <QTextBlock>
#include <QFileInfo>
#include <QFile>
#include <QSaveFile>
#include <QDir>
#include <QDesktopServices>
#include <QUrl>
#include <QTimer>
#include <QAudioDeviceInfo>

#include "libraries/OpusPlayer.h"

#include "AudioFormatter.h"

#include "../Editor.h"
#include "../EditorTextArea.h"
#include "../EditorCursorPositionDetector.h"
#include "views/voiceNote/VoiceRecorderDialog.h"
#include "views/voiceNote/TranscribeEngineDialog.h"
#include "views/voiceNote/AudioTagDialog.h"
#include "libraries/sync/SyncSidecar.h"
#include "libraries/VoiceNoteHelper.h"
#include "libraries/VoiceTranscript.h"
#include "libraries/VoiceTranscriptRunner.h"
#include "libraries/TinyTranscriptRunner.h"
#include "libraries/helpers/DiskHelper.h"
#include "libraries/helpers/ObjectHelper.h"
#include "libraries/wyedit/formatters/SecretFormatter.h"
#include "libraries/GlobalParameters.h"
#include "models/appConfig/AppConfig.h"
#include "models/recordTable/Record.h"
#include "models/tree/KnowTreeModel.h"
#include "views/notePicker/NotePickerDialog.h"
#include "views/tree/KnowTreeView.h"
#include "libraries/AppContext.h"
#include "models/appConfig/AppConfigServices.h"
#include "models/appConfig/AppConfigStorage.h"

// Закрасить диапазон как секрет, не трогая явные ссылки html
// (TOC и файл в стабе расшифровки): у них свой anchorHref,
// затирать его секретом нельзя
void AudioFormatter::hideRangeAsSecret(QTextDocument *doc, int from, int to)
{
  if(doc==nullptr || to<=from)
    return;

  QTextCursor cursor(doc);

  for(QTextBlock block=doc->findBlock(from); block.isValid() && block.position()<to;
      block=block.next())
    for(QTextBlock::iterator it=block.begin(); !it.atEnd(); ++it)
    {
      const QTextFragment frag=it.fragment();

      if(!frag.isValid())
        continue;

      const int start=qMax(frag.position(), from);
      const int end=qMin(frag.position()+frag.length(), to);

      if(end<=start)
        continue;

      // Живая ссылка html — пропуск, иначе TOC перестанет мотать
      const QTextCharFormat fragFormat=frag.charFormat();
      if(fragFormat.isAnchor() && !fragFormat.anchorHref().isEmpty() &&
         fragFormat.anchorHref()!=SecretFormatter::secretHref())
        continue;

      QTextCharFormat hide;
      hide.setAnchor(true);
      hide.setAnchorHref(SecretFormatter::secretHref());
      hide.setForeground(SecretFormatter::secretColor());
      hide.setBackground(SecretFormatter::secretColor());
      hide.setFontUnderline(false);

      cursor.setPosition(start);
      cursor.setPosition(end, QTextCursor::KeepAnchor);
      cursor.mergeCharFormat(hide);
    }

  cursor.clearSelection();
}


AudioFormatter::AudioFormatter()
{
  bubbleObject=new VoiceBubbleObject(this);
}

VoiceBubbleObject *AudioFormatter::bubbleHandler(void)
{
  return bubbleObject;
}

void AudioFormatter::bubblePlaybackState(const QString &href, bool &playing,
                                         qint64 &posMs, qint64 &totalMs)
{
  playing=false;

  if(voicePlayer!=nullptr && activeHref==href)
  {
    // .opus играет свой декодер, остальное бэкенд.
    // Фрагмент #t=... отрезается: иначе расширение не опознается
    const bool opus=VoiceNoteHelper::stripRange(activeHref).endsWith(QStringLiteral(".opus"), Qt::CaseInsensitive);

    if(opus && opusVoicePlayer!=nullptr)
    {
      if(opusVoicePlayer->isPlaying())
      {
        playing=true;
        posMs=opusVoicePlayer->positionMs();
      }

      const qint64 duration=opusVoicePlayer->durationMs();

      if(duration>0)
        totalMs=duration;
    }
    else
    {
      if(voicePlayer->state()==QMediaPlayer::PlayingState)
      {
        playing=true;
        posMs=voicePlayer->position();
      }

      const qint64 duration=voicePlayer->duration();

      if(duration>0)
        totalMs=duration;
    }

    // Отрезок #t=start,end: прогресс и полоса едут по отрезку,
    // а не по файлу (бабл хранит длину отрезка длительностью)
    if(activeRangeHas && totalMs>0)
    {
      posMs=qBound(activeRangeStartMs, posMs, activeRangeEndMs)-activeRangeStartMs;
      totalMs=activeRangeEndMs-activeRangeStartMs;
    }
  }
}

void AudioFormatter::insertBubble(const QString &href, qint64 durationMs,
                                  const QString &fileName)
{
  QTextDocument *doc=textArea->document();
  QTextCursor cursor=textArea->textCursor();
  const int at=cursor.position();

  // Формат для текста вокруг: из символа перед вставкой,
  // без бабловых свойств. Иначе печатаемый следом текст
  // наследует формат бабла: setPlainText и ввод берут текущий
  QTextCharFormat base;

  if(at>0)
  {
    QTextCursor probe(doc);
    probe.setPosition(at);
    base=probe.charFormat();
    base.setObjectType(QTextFormat::NoObject);
    base.clearProperty(VoiceNoteHelper::BubblePropHref);
    base.clearProperty(VoiceNoteHelper::BubblePropDurationMs);
    base.clearProperty(VoiceNoteHelper::BubblePropFileName);
  }

  cursor.insertText(QString(QChar::ObjectReplacementCharacter),
                    VoiceNoteHelper::bubbleCharFormat(href, durationMs, fileName));
  cursor.insertText(QStringLiteral(" "), base);
  cursor.setCharFormat(base);
}

void AudioFormatter::onMicRecordClicked(void)
{
  // Без микрофона записывать нечего
  if(QAudioDeviceInfo::availableDevices(QAudio::AudioInput).isEmpty())
  {
    QMessageBox::information(editor,
                             tr("Voice note"),
                             tr("Microphone not found"));
    return;
  }

  // Каталог записи: файл ложится рядом с картинками заметки.
  // Пусто пока запись не сохранена в базу
  const QString workDir=editor->getWorkDirectory();

  if(workDir.isEmpty())
  {
    QMessageBox::information(editor,
                             tr("Voice note"),
                             tr("Save the note first"));
    return;
  }

  VoiceRecorderDialog recorder(workDir, editor);

  if(recorder.exec()!=QDialog::Accepted)
    return;

  const QString filePath=recorder.recordedFilePath();

  if(!QFileInfo(filePath).isFile())
    return;

  // В текст вставляется бабл, в файле он хранится ссылкой.
  // Старые ссылки тоже материализуются при загрузке
  const QString fileName=QFileInfo(filePath).fileName();
  const QString href=VoiceNoteHelper::makeHref(fileName);

  insertBubble(href, recorder.recordedDurationMs(), fileName);

  // Авто-транскрипция из окна записи: сразу headless-режим
  // с мини-прогрессом, без повторного диалога тега.
  // Движок — микрофонный (feat/311): ручная расшифровка выбирает
  // отдельно и микрофонный не трогает
  if(recorder.autoTranscribe())
    transcribeWholeAndInsert(href, recorder.recordedDurationMs(),
                             recorder.hideTranscriptSecret(),
                             AppContext::instance().appConfig()->servicesSection()
                             ->get_voiceNoteTranscribeEngine());
}

void AudioFormatter::materializeBubbles(void)
{
  QTextDocument *doc=textArea->document();

  if(!VoiceNoteHelper::hasVoiceLinks(doc))
    return;

  // Одна операция отмены на все, как repaintSecrets
  QTextCursor cursor(doc);
  cursor.beginEditBlock();
  VoiceNoteHelper::materializeVoiceLinks(doc);
  cursor.endEditBlock();
}

QString AudioFormatter::exportHtml(void)
{
  QTextDocument *live=textArea->document();

  if(!documentHasBubbles())
    return live->toHtml("UTF-8");

  // Подмена делается на копии: живой документ, курсор
  // и undo пользователя не трогаются
  QTextDocument *copy=live->clone();
  copy->setMetaInformation(QTextDocument::DocumentUrl,
                           live->metaInformation(QTextDocument::DocumentUrl));

  VoiceNoteHelper::dematerializeBubbles(copy);

  const QString html=copy->toHtml("UTF-8");
  delete copy;

  return html;
}

AudioFormatter::BubbleClickAction AudioFormatter::bubbleClickAction(qreal bubbleWidth,
                                                                     qreal offsetX,
                                                                     qreal &seekFraction)
{
  seekFraction=0.0;

  // Нет геометрии (меню, ошибка раскладки): безопасный toggle
  if(bubbleWidth<=0.0 || offsetX<VoiceBubbleObject::toggleZoneWidth())
    return BubbleClickToggle;

  // Доля от полосы прогресса, а не от нуля бабла: иначе клик
  // в начало полосы давал смещение на ширину кружка (~0.9 с)
  qreal trackLeft, trackWidth;
  VoiceBubbleObject::progressTrack(bubbleWidth, trackLeft, trackWidth);

  seekFraction=qBound(0.0, (offsetX-trackLeft)/trackWidth, 1.0);

  return BubbleClickSeek;
}

void AudioFormatter::onBubbleClicked(const QString &href, const QPointF &docPoint)
{
  if(href.isEmpty())
    return;

  const QString filePath=VoiceNoteHelper::resolveFilePath(editor->getWorkDirectory(), href);

  if(!QFileInfo(filePath).isFile())
  {
    if(AppContext::instance().globalParameters()->getStatusBar()!=nullptr)
      AppContext::instance().globalParameters()->getStatusBar()->showMessage(tr("Voice file not found"), 3000);

    return;
  }

  // Подлинность оригинала (h из ссылки): несовпадение —
  // предупреждение с выбором, отказ — не играть
  if(!VoiceNoteHelper::confirmAudioHash(filePath,
                                        VoiceNoteHelper::rangeFromHref(href).audioHash,
                                        textArea))
    return;

  // .opus играет свой декодер: бэкенд Qt его вне Linux не умеет
  const bool useOpus=filePath.endsWith(QStringLiteral(".opus"), Qt::CaseInsensitive);

  if(voicePlayer==nullptr)
  {
    voicePlayer=new QMediaPlayer(this);

    connect(voicePlayer, QOverload<QMediaPlayer::State>::of(&QMediaPlayer::stateChanged),
            this,          &AudioFormatter::onVoiceStateChanged);

    voiceTick=new QTimer(this);
    voiceTick->setInterval(300);

    connect(voiceTick, &QTimer::timeout,
            this,        &AudioFormatter::onVoiceTick);

    voiceTick->start();
  }

  if(useOpus && opusVoicePlayer==nullptr)
  {
    opusVoicePlayer=new OpusPlayer(this);

    connect(opusVoicePlayer, &OpusPlayer::finished,
            this,            &AudioFormatter::onOpusVoiceFinished);
  }

  // Клик правее кружка мотает: доля позиции клика в ширине бабла
  bool seekClicked=false;
  qreal seekFraction=0.0;

  const int bubblePos=findBubblePos(href);

  if(bubblePos>=0)
  {
    const qreal leftEdge=VoiceBubbleObject::bubbleLeftEdge(textArea->document(), bubblePos);

    if(leftEdge>=0.0)
    {
      // Ширина берется у рисовальщика по формату символа
      QTextCursor probe(textArea->document());
      probe.setPosition(bubblePos+1);
      const qreal width=bubbleObject->intrinsicSize(
          textArea->document(), bubblePos, probe.charFormat()).width();

      if(bubbleClickAction(width, docPoint.x()-leftEdge, seekFraction)==
         BubbleClickSeek)
        seekClicked=true;
    }
  }

  // Повторный клик по кружку играющего ставит на паузу,
  // по стоявшему на паузе продолжает
  if(!seekClicked)
  {
    const bool playingNow=useOpus ? (opusVoicePlayer!=nullptr && opusVoicePlayer->isPlaying())
                                  : voicePlayer->state()==QMediaPlayer::PlayingState;

    if(activeHref==href && playingNow)
    {
      if(useOpus)
        opusVoicePlayer->pause();
      else
        voicePlayer->pause();

      return;
    }
  }

  if(activeHref!=href)
  {
    voicePlayer->stop();

    if(opusVoicePlayer!=nullptr)
      opusVoicePlayer->stop();

    if(useOpus)
    {
      if(!opusVoicePlayer->setFile(QFileInfo(filePath).absoluteFilePath()))
      {
        if(AppContext::instance().globalParameters()->getStatusBar()!=nullptr)
          AppContext::instance().globalParameters()->getStatusBar()->showMessage(tr("Voice file not found"), 3000);

        return;
      }
    }
    else
      voicePlayer->setMedia(QUrl::fromLocalFile(QFileInfo(filePath).absoluteFilePath()));

    activeHref=href;

    // Отрезок #t=start,end: запоминается на время игры, чистится
    // вместе с activeHref. Без диапазона — весь файл, как раньше
    const VoiceNoteHelper::Range playRange=VoiceNoteHelper::rangeFromHref(href);
    activeRangeHas=playRange.has;
    activeRangeStartMs=playRange.startMs;
    activeRangeEndMs=playRange.endMs;

    // Старт отрезка — сразу на начало (медиа еще грузится,
    // setPosition до готовности Qt кладет в очередь)
    if(activeRangeHas)
    {
      if(useOpus)
        opusVoicePlayer->setPosition(activeRangeStartMs);
      else
        voicePlayer->setPosition(activeRangeStartMs);
    }
  }
  else if(useOpus)
  {
    // Доиграло до конца: повтор с начала (отрезка — с его начала)
    const qint64 restartMs=activeRangeHas ? activeRangeStartMs : 0;

    if(opusVoicePlayer->positionMs()>=opusVoicePlayer->durationMs()-200)
      opusVoicePlayer->setPosition(restartMs);
  }
  else if(voicePlayer->state()==QMediaPlayer::StoppedState)
  {
    // Доиграло до конца: повтор с начала (отрезка — с его начала)
    voicePlayer->setPosition(activeRangeHas ? activeRangeStartMs : 0);
  }

  // Мотание по клику: доля считается по отрезку, если он есть,
  // иначе по файлу. Длительность известна только после загрузки
  // медиа. Без длительности просто играет
  const qint64 totalDuration=useOpus ? opusVoicePlayer->durationMs()
                                    : voicePlayer->duration();

  if(seekClicked && totalDuration>0)
  {
    qint64 seekMs=static_cast<qint64>(seekFraction*totalDuration);

    if(activeRangeHas)
      seekMs=activeRangeStartMs+static_cast<qint64>(seekFraction*
             (activeRangeEndMs-activeRangeStartMs));

    if(useOpus)
      opusVoicePlayer->setPosition(seekMs);
    else
      voicePlayer->setPosition(seekMs);
  }

  // На паузе клик по полосе только двигает позицию
  const bool pausedNow=useOpus ? (opusVoicePlayer!=nullptr && opusVoicePlayer->isPaused())
                              : voicePlayer->state()==QMediaPlayer::PausedState;

  if(seekClicked && pausedNow)
  {
    if(totalDuration>0)
      textArea->document()->markContentsDirty(bubblePos, 1);

    return;
  }

  if(useOpus)
    opusVoicePlayer->play();
  else
    voicePlayer->play();
}

void AudioFormatter::onOpusVoiceFinished(void)
{
  // Доиграло до конца: то же, что ветка StoppedState выше
  wasPlaying=false;

  const int pos=findBubblePos(activeHref);

  activeHref.clear();
  activeRangeHas=false;
  activeRangeStartMs=0;
  activeRangeEndMs=0;

  if(pos>=0)
    textArea->document()->markContentsDirty(pos, 1);
}

void AudioFormatter::onVoiceTick(void)
{
  if((voicePlayer==nullptr && opusVoicePlayer==nullptr) || activeHref.isEmpty())
    return;

  // Бабл удалили из текста во время игры: стоп
  const int pos=findBubblePos(activeHref);

  if(pos<0)
  {
    stopVoicePlayback();
    return;
  }

  // Отрезок #t=start,end доигран: стоп как в конце файла
  // (300 мс тик — точность остановки заведомо лучше секунды,
  // для минутных отрезков люфт незаметен)
  if(activeRangeHas)
  {
    const bool useOpus=VoiceNoteHelper::stripRange(activeHref).endsWith(QStringLiteral(".opus"), Qt::CaseInsensitive);
    const qint64 nowMs=useOpus ? (opusVoicePlayer!=nullptr ? opusVoicePlayer->positionMs() : 0)
                               : (voicePlayer!=nullptr ? voicePlayer->position() : 0);

    if(nowMs>=activeRangeEndMs)
    {
      stopVoicePlayback();
      return;
    }
  }

  textArea->document()->markContentsDirty(pos, 1);
}

void AudioFormatter::onVoiceStateChanged(QMediaPlayer::State state)
{
  if(state==QMediaPlayer::PlayingState)
    wasPlaying=true;
  else if(wasPlaying && state==QMediaPlayer::StoppedState)
  {
    // Доиграло до конца: кнопка снова play, время сбрасывается
    wasPlaying=false;

    const int pos=findBubblePos(activeHref);

    activeHref.clear();
    activeRangeHas=false;
    activeRangeStartMs=0;
    activeRangeEndMs=0;

    if(pos>=0)
      textArea->document()->markContentsDirty(pos, 1);
  }
  else if(state==QMediaPlayer::PausedState)
  {
    const int pos=findBubblePos(activeHref);

    if(pos>=0)
      textArea->document()->markContentsDirty(pos, 1);
  }
}

int AudioFormatter::findBubblePos(const QString &href) const
{
  if(href.isEmpty())
    return -1;

  QTextDocument *doc=textArea->document();

  for(QTextBlock block=doc->firstBlock(); block.isValid(); block=block.next())
    for(QTextBlock::iterator it=block.begin(); !it.atEnd(); ++it)
    {
      const QTextFragment fragment=it.fragment();

      if(!fragment.isValid())
        continue;

      const QTextCharFormat format=fragment.charFormat();

      if(VoiceNoteHelper::isBubbleFormat(format) &&
         format.property(VoiceNoteHelper::BubblePropHref).toString()==href)
        return fragment.position();
    }

  return -1;
}

bool AudioFormatter::documentHasBubbles(void) const
{
  QTextDocument *doc=textArea->document();

  for(QTextBlock block=doc->firstBlock(); block.isValid(); block=block.next())
    for(QTextBlock::iterator it=block.begin(); !it.atEnd(); ++it)
    {
      const QTextFragment fragment=it.fragment();

      if(fragment.isValid() && VoiceNoteHelper::isBubbleFormat(fragment.charFormat()))
        return true;
    }

  return false;
}

void AudioFormatter::stopVoicePlayback(void)
{
  if(voicePlayer!=nullptr)
    voicePlayer->stop();

  if(opusVoicePlayer!=nullptr)
    opusVoicePlayer->stop();

  wasPlaying=false;

  const int pos=findBubblePos(activeHref);

  activeHref.clear();
  activeRangeHas=false;
  activeRangeStartMs=0;
  activeRangeEndMs=0;

  if(pos>=0 && textArea!=nullptr && textArea->document()!=nullptr)
    textArea->document()->markContentsDirty(pos, 1);
}

QString AudioFormatter::voiceHrefUnderCursor(void) const
{
  if(editor->cursorPositionDetector->isCursorOnReference())
  {
    const QString href=editor->cursorPositionDetector->referenceHref();

    if(VoiceNoteHelper::isVoiceHref(href))
      return href;
  }

  // Бабл не ссылка: смотрится формат символа у курсора
  QTextCursor cursor=textArea->textCursor();

  return VoiceNoteHelper::bubbleHrefAt(textArea->document(), cursor.position());
}

bool AudioFormatter::selectVoiceLinkRange(const QString &href)
{
  if(href.isEmpty())
    return false;

  QTextCursor probe=textArea->textCursor();
  const int pos=probe.position();
  QTextDocument *doc=textArea->document();

  // CharFormat смотрит на символ слева от курсора: принадлежность
  // символа i проверяется с позиции i+1
  auto charHasHref=[&](int index) {
    if(index<0 || index>=doc->characterCount()-1)
      return false;
    probe.setPosition(index+1);
    return probe.charFormat().anchorHref()==href;
  };

  if(!charHasHref(pos) && !charHasHref(pos-1))
    return false;

  int start=pos;
  while(charHasHref(start-1))
    --start;

  int end=pos;
  while(charHasHref(end))
    ++end;

  // Хвостовой пробел от вставки забирается тоже чтобы не мусорить
  if(end<doc->characterCount()-1 && doc->characterAt(end)==QLatin1Char(' '))
    ++end;

  QTextCursor select=textArea->textCursor();
  select.setPosition(start);
  select.setPosition(end, QTextCursor::KeepAnchor);
  textArea->setTextCursor(select);

  return select.hasSelection();
}

bool AudioFormatter::selectVoiceBubbleRange(const QString &href)
{
  if(href.isEmpty())
    return false;

  QTextDocument *doc=textArea->document();
  QTextCursor probe=textArea->textCursor();
  const int pos=probe.position();

  auto charIsBubble=[&](int index) {
    if(index<0 || index>=doc->characterCount()-1)
      return false;
    probe.setPosition(index+1);
    const QTextCharFormat format=probe.charFormat();
    return VoiceNoteHelper::isBubbleFormat(format) &&
           format.property(VoiceNoteHelper::BubblePropHref).toString()==href;
  };

  int target=-1;

  if(charIsBubble(pos))
    target=pos;
  else if(charIsBubble(pos-1))
    target=pos-1;

  if(target<0)
    return false;

  QTextCursor select=textArea->textCursor();
  select.setPosition(target);
  select.setPosition(target+1, QTextCursor::KeepAnchor);
  textArea->setTextCursor(select);

  return select.hasSelection();
}

QString AudioFormatter::renameVoiceFile(const QString &workDir,
                                                 const QString &oldHref,
                                                 const QString &stem,
                                                 QString *error)
{
    const QString done=QString();

    if(!VoiceNoteHelper::isVoiceHref(oldHref))
    {
        if(error!=nullptr)
            *error=tr("Not a voice link");

        return done;
    }

    const QString oldName=VoiceNoteHelper::fileNameFromHref(oldHref);
    const QString oldPath=VoiceNoteHelper::resolveFilePath(workDir, oldHref);

    if(oldName.isEmpty() || !QFileInfo(oldPath).isFile())
    {
        if(error!=nullptr)
            *error=tr("Voice file not found");

        return done;
    }

    // Без путей и запретных символов, как имя в диалоге записи.
    // Расширение всегда от старого файла: голос должен остаться
    // проигрываемым
    QString clean=QFileInfo(stem.trimmed()).fileName().trimmed();
    clean.remove(QRegularExpression(QStringLiteral("[\\\\/:*?\"<>|\\x00-\\x1f]")));
    clean=clean.trimmed();

    static const QRegularExpression knownExt(
        QStringLiteral("\\.(opus|mp3|wav|oga|ogg)$"),
        QRegularExpression::CaseInsensitiveOption);
    clean.remove(knownExt);
    clean=clean.trimmed().left(100);

    if(clean.isEmpty())
    {
        if(error!=nullptr)
            *error=tr("Empty file name");

        return done;
    }

    const QString newName=clean+QStringLiteral(".")+QFileInfo(oldName).suffix();

    // То же имя не отказ: переименовывать нечего
    if(newName==oldName)
        return VoiceNoteHelper::makeHref(oldName);

    const QString newPath=VoiceNoteHelper::resolveFilePath(
        workDir, VoiceNoteHelper::makeHref(newName));

    if(QFileInfo(newPath).exists())
    {
        if(error!=nullptr)
            *error=tr("File already exists: %1").arg(newName);

        return done;
    }

    if(!QFile::rename(oldPath, newPath))
    {
        if(error!=nullptr)
            *error=tr("Can not rename voice file: %1").arg(oldName);

        return done;
    }

    return VoiceNoteHelper::makeHref(newName);
}

void AudioFormatter::onRenameVoiceClicked(void)
{
    const QString href=voiceHrefUnderCursor();

    if(href.isEmpty())
        return;

    const QString oldName=VoiceNoteHelper::fileNameFromHref(href);

    bool ok=false;
    const QString stem=QInputDialog::getText(editor,
                                             tr("Rename voice note"),
                                             tr("New file name:"),
                                             QLineEdit::Normal,
                                             QFileInfo(oldName).completeBaseName(),
                                             &ok);

    if(!ok)
        return;

    QString error;
    const QString newHref=renameVoiceFile(editor->getWorkDirectory(),
                                          href, stem, &error);

    if(newHref.isEmpty())
    {
        QMessageBox::information(editor,
                                 tr("Rename voice note"),
                                 error);
        return;
    }

    if(newHref==href)
        return;

    // Играющий бабл перед переименованием останавливается:
    // медиа-источник сменил путь
    if(activeHref==href)
        stopVoicePlayback();

    // Текст обновляется: у бабла свойства, у сырой ссылки href.
    // Длительность и имя в бабле: имя тоже новое
    const QString newName=VoiceNoteHelper::fileNameFromHref(newHref);

    if(findBubblePos(href)>=0)
    {
        if(!selectVoiceBubbleRange(href))
            return;

        QTextCharFormat format;
        format.setProperty(VoiceNoteHelper::BubblePropHref, newHref);
        format.setProperty(VoiceNoteHelper::BubblePropFileName, newName);
        textArea->textCursor().mergeCharFormat(format);
    }
    else
    {
        if(!selectVoiceLinkRange(href))
            return;

        QTextCharFormat format;
        format.setAnchorHref(newHref);
        textArea->textCursor().mergeCharFormat(format);
    }

    if(AppContext::instance().globalParameters()->getStatusBar()!=nullptr)
        AppContext::instance().globalParameters()->getStatusBar()->showMessage(
            tr("Renamed to %1").arg(newName), 3000);
}

QString AudioFormatter::moveVoiceFileToDir(const QString &srcDir,
                                                  const QString &oldHref,
                                                  const QString &dstDir,
                                                  QString *error)
{
    const QString done=QString();

    if(!VoiceNoteHelper::isVoiceHref(oldHref))
    {
        if(error!=nullptr)
            *error=tr("Not a voice link");

        return done;
    }

    const QString fileName=VoiceNoteHelper::fileNameFromHref(oldHref);
    const QString srcPath=VoiceNoteHelper::resolveFilePath(srcDir, oldHref);

    if(fileName.isEmpty() || !QFileInfo(srcPath).isFile())
    {
        if(error!=nullptr)
            *error=tr("Voice file not found");

        return done;
    }

    if(dstDir.isEmpty() || !QDir(dstDir).exists())
    {
        if(error!=nullptr)
            *error=tr("Target note directory not found");

        return done;
    }

    // Тот же каталог: переносить нечего, ссылка прежняя
    if(QDir(srcDir).absolutePath()==QDir(dstDir).absolutePath())
        return oldHref;

    // Свободное имя в цели: занято значит суффикс -2, -3...
    QString finalName=fileName;

    if(QFileInfo(QDir(dstDir).absoluteFilePath(finalName)).exists())
    {
        const int dotPos=fileName.lastIndexOf(QLatin1Char('.'));
        const QString stem=(dotPos>0) ? fileName.left(dotPos) : fileName;
        const QString ext=(dotPos>0) ? fileName.mid(dotPos) : QString();
        finalName.clear();

        for(int attempt=2; attempt<1000; ++attempt)
        {
            const QString candidate=stem+QStringLiteral("-")+
                                    QString::number(attempt)+ext;

            if(!QFileInfo(QDir(dstDir).absoluteFilePath(candidate)).exists())
            {
                finalName=candidate;
                break;
            }
        }

        if(finalName.isEmpty())
        {
            if(error!=nullptr)
                *error=tr("No free file name in target note");

            return done;
        }
    }

    const QString dstPath=QDir(dstDir).absoluteFilePath(finalName);

    // Переезд одним переименованием; не вышло (разные ФС) значит
    // копия плюс удаление источника
    if(!QFile::rename(srcPath, dstPath))
    {
        if(!QFile::copy(srcPath, dstPath))
        {
            if(error!=nullptr)
                *error=tr("Can not move voice file: %1").arg(fileName);

            return done;
        }

        QFile::remove(srcPath);
    }

    return VoiceNoteHelper::makeHref(finalName);
}

bool AudioFormatter::appendVoiceLinkToTextFile(const QString &textFileName,
                                              const QString &noteId,
                                              const QString &href,
                                              qint64 durationMs,
                                              QString *error)
{
    if(!VoiceNoteHelper::isVoiceHref(href))
    {
        if(error!=nullptr)
            *error=tr("Not a voice link");

        return false;
    }

    if(textFileName.isEmpty())
    {
        if(error!=nullptr)
            *error=tr("Target note text file unknown");

        return false;
    }

    const QString paragraph=QStringLiteral("<p><a href=\"")+
        href.toHtmlEscaped()+QStringLiteral("\">")+
        VoiceNoteHelper::linkText(durationMs).toHtmlEscaped()+
        QStringLiteral("</a></p>");

    // Файла еще нет (новая заметка): минимальный каркас со ссылкой
    if(!QFileInfo(textFileName).isFile())
    {
        QSaveFile out(textFileName);

        if(!out.open(QIODevice::WriteOnly | QIODevice::Text))
        {
            if(error!=nullptr)
                *error=tr("Can not write target note: %1").arg(textFileName);

            return false;
        }

        // Байты — те же что на диск: сайдкар трогаем ими (fix/628),
        // иначе хеш в манифесте протухнет в момент дописки
        const QByteArray written=(QStringLiteral("<html><body>")+paragraph+
                   QStringLiteral("</body></html>")).toUtf8();

        // Атомарно и с проверкой (fix/399): Truncate+непроверенный
        // write при нехватке места оставлял пустой text.html
        if(out.write(written)!=written.size() || !out.commit())
        {
            if(error!=nullptr)
                *error=tr("Can not write target note: %1").arg(textFileName);

            return false;
        }

        SyncSidecar::touchNote(noteId, written);

        return true;
    }

    QFile in(textFileName);

    if(!in.open(QIODevice::ReadOnly))
    {
        if(error!=nullptr)
            *error=tr("Can not read target note: %1").arg(textFileName);

        return false;
    }

    QString html=QString::fromUtf8(in.readAll());
    in.close();
    html.remove(QChar('\0'));

    int pos=html.lastIndexOf(QStringLiteral("</body>"), -1, Qt::CaseInsensitive);

    if(pos<0)
        pos=html.lastIndexOf(QStringLiteral("</html>"), -1, Qt::CaseInsensitive);

    if(pos>=0)
        html.insert(pos, paragraph);
    else
        html+=paragraph;

    QSaveFile out(textFileName);

    if(!out.open(QIODevice::WriteOnly | QIODevice::Text))
    {
        if(error!=nullptr)
            *error=tr("Can not write target note: %1").arg(textFileName);

        return false;
    }

    const QByteArray written=html.toUtf8();

    if(out.write(written)!=written.size() || !out.commit())
    {
        if(error!=nullptr)
            *error=tr("Can not write target note: %1").arg(textFileName);

        return false;
    }

    SyncSidecar::touchNote(noteId, written);

    return true;
}

qint64 AudioFormatter::voiceDurationUnderCursor(const QString &href) const
{
    if(href.isEmpty())
        return 0;

    QTextDocument *doc=textArea->document();

    // Бабл: длительность лежит в свойствах формата
    const int bubblePos=findBubblePos(href);

    if(bubblePos>=0)
    {
        QTextCursor probe(doc);
        probe.setPosition(bubblePos+1);
        const qint64 duration=probe.charFormat().property(
            VoiceNoteHelper::BubblePropDurationMs).toLongLong();

        return qMax<qint64>(0, duration);
    }

    // Сырая ссылка: парсинг видимого текста [voice M:SS]
    for(QTextBlock block=doc->firstBlock(); block.isValid(); block=block.next())
        for(QTextBlock::iterator it=block.begin(); !it.atEnd(); ++it)
        {
            const QTextFragment fragment=it.fragment();

            if(!fragment.isValid())
                continue;

            if(fragment.charFormat().anchorHref()!=href)
                continue;

            const qint64 duration=VoiceNoteHelper::parseDuration(fragment.text());

            if(duration>=0)
                return duration;
        }

    return 0;
}

void AudioFormatter::onMoveVoiceClicked(void)
{
    const QString href=voiceHrefUnderCursor();

    if(href.isEmpty())
        return;

    const QString srcDir=editor->getWorkDirectory();
    const QString srcPath=VoiceNoteHelper::resolveFilePath(srcDir, href);

    if(!QFileInfo(srcPath).isFile())
    {
        QMessageBox::information(editor,
                                 tr("Move voice note"),
                                 tr("Voice file not found"));
        return;
    }

    const qint64 durationMs=voiceDurationUnderCursor(href);
    const QString currentId=editor->getMiscField(QStringLiteral("id"));

    // Своя запись из выдачи исключена самим пикером
    NotePickerDialog picker(editor, currentId);

    if(picker.exec()!=QDialog::Accepted)
        return;

    const QString pickedId=picker.selectedRecordId();

    if(pickedId.isEmpty())
        return;

    KnowTreeView *treeView=find_object<KnowTreeView>("knowTreeView");

    if(treeView==nullptr)
    {
        QMessageBox::information(editor,
                                 tr("Move voice note"),
                                 tr("Notes tree unavailable"));
        return;
    }

    Record *target=static_cast<KnowTreeModel *>(treeView->model())->getRecord(pickedId);

    if(target==nullptr)
    {
        QMessageBox::information(editor,
                                 tr("Move voice note"),
                                 tr("Target note not found"));
        return;
    }

    // Шифрованная цель правится только через редактор с ключом:
    // прямая дописка в файл сломала бы шифротекст
    if(target->getField(QStringLiteral("crypt"))==QStringLiteral("1"))
    {
        QMessageBox::information(editor,
                                 tr("Move voice note"),
                                 tr("Can not move into encrypted note"));
        return;
    }

    const QString targetName=target->getField(QStringLiteral("name"));
    const QString fileName=VoiceNoteHelper::fileNameFromHref(href);

    if(QMessageBox::question(editor,
                             tr("Move voice note"),
                             tr("Move voice note %1 to note \"%2\"? Link will be removed from current note.").arg(fileName).arg(targetName),
                             QMessageBox::Yes | QMessageBox::No,
                             QMessageBox::No)!=QMessageBox::Yes)
        return;

    // Пути собираются из полей как в RecordTableController:
    // прямые геттеры Record защищены
    if(target->getField(QStringLiteral("dir")).isEmpty() ||
       target->getField(QStringLiteral("file")).isEmpty())
    {
        QMessageBox::information(editor,
                                 tr("Move voice note"),
                                 tr("Target note text file unknown"));
        return;
    }

    const QString dstDir=AppContext::instance().appConfig()->storageSection()->get_tetradir()+
        QStringLiteral("/base/")+
        target->getField(QStringLiteral("dir"));
    const QString dstTextFile=dstDir+
        QStringLiteral("/")+target->getField(QStringLiteral("file"));

    QString error;
    const QString newHref=moveVoiceFileToDir(srcDir, href, dstDir, &error);

    if(newHref.isEmpty())
    {
        QMessageBox::information(editor,
                                 tr("Move voice note"),
                                 error);
        return;
    }

    // Ссылка дописывается в закрытую заметку напрямую.
    // Не влезла: файл возвращается назад, текст источника не тронут
    if(!appendVoiceLinkToTextFile(dstTextFile, pickedId,
                                  newHref, durationMs, &error))
    {
        QString backError;
        moveVoiceFileToDir(dstDir, newHref, srcDir, &backError);

        QMessageBox::information(editor,
                                 tr("Move voice note"),
                                 error);
        return;
    }

    // Играющий бабл перед вырезанием останавливается:
    // медиа-источник сменил каталог
    if(activeHref==href)
        stopVoicePlayback();

    if(findBubblePos(href)>=0)
        selectVoiceBubbleRange(href);
    else
        selectVoiceLinkRange(href);

    textArea->textCursor().removeSelectedText();

    if(AppContext::instance().globalParameters()->getStatusBar()!=nullptr)
        AppContext::instance().globalParameters()->getStatusBar()->showMessage(
            tr("Moved to \"%1\"").arg(targetName), 3000);
}

void AudioFormatter::onMakeRangeLinkClicked(void)
{
  QString href=voiceHrefUnderCursor();

  // Обычная file://-ссылка на аудио/видео: подхватываем напрямую
  // (voiceHrefUnderCursor их не отдает — там только голосовые).
  // Именно так отрезок делается из вставленного file:// mp3.
  // attach://-аудио/видео (вложение, feat/310, видео feat/313) —
  // так же напрямую (видео — по звуковой дорожке)
  if(href.isEmpty())
  {
    const QString ref=editor->cursorPositionDetector->referenceHref();

    if(VoiceNoteHelper::isAudioFileHref(ref) ||
       VoiceNoteHelper::isAttachAudioHref(ref))
      href=ref;
  }

  if(href.isEmpty())
    return;

  openAudioTagAndInsert(href);
}


// Единый диалог аудио-тега (вариант A) + вставка результата.
// Семантика отрезка — копия, а не правка: из целого файла новый
// бабл встает рядом (исходник цел), правится на месте только
// уже существующий отрезок. Файл целиком — новый целый бабл
// рядом (или вместо сырой ссылки). Ctrl+Z для возврата не нужен
bool AudioFormatter::openAudioTagAndInsert(const QString &href)
{
  if(href.isEmpty())
    return false;

  const QString workDir=editor->getWorkDirectory();

  if(workDir.isEmpty())
  {
    if(AppContext::instance().globalParameters()->getStatusBar()!=nullptr)
      AppContext::instance().globalParameters()->getStatusBar()->showMessage(tr("Save the note first"), 3000);

    return false;
  }

  // База для диалога — ссылка без фрагмента: voicenote://файл
  // из каталога записи или file:// для внешнего файла
  const QString baseHref=VoiceNoteHelper::stripRange(href);
  const VoiceNoteHelper::Range preset=VoiceNoteHelper::rangeFromHref(href);

  AudioTagDialog dialog(workDir, baseHref,
                        preset.has ? preset.startMs : -1,
                        preset.has ? preset.endMs : -1,
                        editor);
  dialog.setAllowInsert(true);

  // Запрет дубликата целого файла: источник уже целый бабл
  const bool wasRange=preset.has;
  const int bubblePos=findBubblePos(href);
  dialog.setAllowFileInsert(wasRange || bubblePos<0);

  const int result=dialog.exec();

  // Готовая расшифровка: вставляется блоком или вложением
  // с заглушкой (порог и вопрос — внутри), диалог отрезка
  // дальше не идет
  if(result==AudioTagDialog::ResultTranscript)
    return insertTranscript(dialog.transcribedHref(),
                            dialog.transcriptSegments(),
                            dialog.fileDurationMs());

  if(result!=QDialog::Accepted &&
     result!=AudioTagDialog::ResultInsertFile)
    return false;

  QTextDocument *doc=textArea->document();

  // Вставка файла целиком: новый целый бабл (исходник-отрезок
  // цел, сырая ссылка заменяется баблом как у отрезка)
  if(result==AudioTagDialog::ResultInsertFile)
  {
    QString outFileName=VoiceNoteHelper::fileNameFromHref(baseHref);

    if(outFileName.isEmpty())
      outFileName=QFileInfo(VoiceNoteHelper::localPathFromHref(baseHref)).fileName();

    if(outFileName.isEmpty())
      outFileName=VoiceNoteHelper::attachFileNameFromHref(baseHref);

    const qint64 totalMs=dialog.fileDurationMs()>0 ? dialog.fileDurationMs() : 0;

    // Целый файл встает с голым хэшем (#h=...): проверка
    // подлинности работает и без диапазона
    const QString wholeHref=dialog.hashHref();

    if(wasRange && bubblePos>=0)
    {
      // Свой отрезок: целый файл — отдельным баблом сразу за ним
      QTextCursor cursor(doc);
      cursor.setPosition(bubblePos+1);
      textArea->setTextCursor(cursor);

      insertBubble(wholeHref, totalMs, outFileName);
    }
    else if(wasRange)
    {
      // Свой отрезок сырой ссылкой: заменяется целым баблом
      if(!selectVoiceLinkRange(href))
        return false;

      textArea->textCursor().removeSelectedText();
      insertBubble(wholeHref, totalMs, outFileName);
    }
    else if(bubblePos>=0)
    {
      // Сюда не доходим (кнопка погашена), страховка
      return false;
    }
    else
    {
      // Целая сырая ссылка: остается как была, бабл — после нее
      if(!selectVoiceLinkRange(href))
        return false;

      QTextCursor cursor=textArea->textCursor();
      cursor.clearSelection();
      textArea->setTextCursor(cursor);

      insertBubble(wholeHref, totalMs, outFileName);
    }

    return true;
  }

  const QString newHref=dialog.rangeHref();

  if(newHref.isEmpty())
    return false;

  const qint64 rangeLen=dialog.endMs()-dialog.startMs();

  QString outFileName=VoiceNoteHelper::fileNameFromHref(newHref);

  if(outFileName.isEmpty())
    outFileName=QFileInfo(VoiceNoteHelper::localPathFromHref(newHref)).fileName();

  if(outFileName.isEmpty())
    outFileName=VoiceNoteHelper::attachFileNameFromHref(newHref);

  // Семантика отрезка — копия, а не правка: из целого файла новый
  // бабл встает рядом (исходник цел), правится на месте только
  // уже существующий отрезок. Ctrl+Z больше не нужен для возврата
  if(wasRange && bubblePos>=0)
  {
    // Свой отрезок: правим свойства бабла на месте
    QTextCursor cursor(doc);
    cursor.setPosition(bubblePos);
    cursor.setPosition(bubblePos+1, QTextCursor::KeepAnchor);

    QTextCharFormat format=cursor.charFormat();
    format.setProperty(VoiceNoteHelper::BubblePropHref, newHref);
    format.setProperty(VoiceNoteHelper::BubblePropDurationMs, rangeLen);
    cursor.setCharFormat(format);

    doc->markContentsDirty(bubblePos, 1);
  }
  else if(wasRange)
  {
    // Свой отрезок сырой ссылкой: заменяется баблом целиком
    if(!selectVoiceLinkRange(href))
      return false;

    textArea->textCursor().removeSelectedText();
    insertBubble(newHref, rangeLen, outFileName);
  }
  else if(bubblePos>=0)
  {
    // Целый бабл: новый отрезок — отдельным баблом сразу за ним
    QTextCursor cursor(doc);
    cursor.setPosition(bubblePos+1);
    textArea->setTextCursor(cursor);

    insertBubble(newHref, rangeLen, outFileName);
  }
  else
  {
    // Целая сырая ссылка: остается как была, отрезок — баблом после
    if(!selectVoiceLinkRange(href))
      return false;

    QTextCursor cursor=textArea->textCursor();
    cursor.clearSelection();
    textArea->setTextCursor(cursor);

    insertBubble(newHref, rangeLen, outFileName);
  }

  return true;
}

void AudioFormatter::onTranscribeVoiceClicked(void)
{
  QString href=voiceHrefUnderCursor();

  // Обычная file://-ссылка на аудио/видео подхватывается напрямую,
  // как у отрезка: транскрипция не только для голосовых баблов.
  // attach://-аудио/видео (вложение, feat/310, видео feat/313) —
  // так же напрямую (видео — по звуковой дорожке)
  if(href.isEmpty())
  {
    const QString ref=editor->cursorPositionDetector->referenceHref();

    if(VoiceNoteHelper::isAudioFileHref(ref) ||
       VoiceNoteHelper::isAttachAudioHref(ref))
      href=ref;
  }

  if(href.isEmpty())
    return;

  // Ручная расшифровка: движок выбирается в небольшом окне
  // (feat/311), позиция запоминается отдельно от микрофона.
  // Отмена — тихий выход, без прогона и без смены памяти
  const QString engine=TranscribeEngineDialog::askEngine(editor);

  if(engine.isEmpty())
    return;

  // Транскрипция по ПКМ — тоже headless: весь файл с мини-прогрессом,
  // окно с диапазоном не показывается
  transcribeWholeAndInsert(href, voiceDurationUnderCursor(href), false, engine);
}


// Расшифровка целого файла без диалога тега: мини-прогресс
// с отменой, по готовности — вставка (блок или вложение+заглушка).
// Диапазоны не режутся: транскрипт всегда по целому файлу
void AudioFormatter::transcribeWholeAndInsert(const QString &href,
                                              qint64 durationMs,
                                              bool hideSecret,
                                              const QString &engine)
{
  if((transcribeRunner!=nullptr && transcribeRunner->isRunning()) ||
     (transcribeTiny!=nullptr && transcribeTiny->isRunning()) ||
     transcribeReply!=nullptr)
  {
    if(AppContext::instance().globalParameters()->getStatusBar()!=nullptr)
      AppContext::instance().globalParameters()->getStatusBar()->showMessage(
        tr("Transcription already running"), 3000);
    return;
  }

  const QString workDir=editor->getWorkDirectory();

  if(workDir.isEmpty())
  {
    if(AppContext::instance().globalParameters()->getStatusBar()!=nullptr)
      AppContext::instance().globalParameters()->getStatusBar()->showMessage(
        tr("Save the note first"), 3000);
    return;
  }

  const QString baseHref=VoiceNoteHelper::stripRange(href);
  const QString audioPath=VoiceNoteHelper::resolveFilePath(workDir, baseHref);

  if(audioPath.isEmpty() || !QFileInfo::exists(audioPath))
  {
    if(AppContext::instance().globalParameters()->getStatusBar()!=nullptr)
      AppContext::instance().globalParameters()->getStatusBar()->showMessage(
        tr("Audio file not found, cannot transcribe"), 3000);
    return;
  }

  transcribeHref=baseHref;
  transcribeDurationMs=durationMs;
  transcribeHideSecret=hideSecret;
  transcribeEngine=QString::fromLatin1(VoiceTranscriptRunner::ENGINE);

  transcribeRunner=new VoiceTranscriptRunner(this);
  connect(transcribeRunner, &VoiceTranscriptRunner::progress,
          this, &AudioFormatter::onTranscribeProgress);
  connect(transcribeRunner, &VoiceTranscriptRunner::finished,
          this, &AudioFormatter::onTranscribeFinished);
  connect(transcribeRunner, &VoiceTranscriptRunner::failed,
          this, &AudioFormatter::onTranscribeFailed);

  transcribeProgress=new QProgressDialog(tr("Transcribing..."), tr("Cancel"),
                                         0, 0, editor);
  transcribeProgress->setWindowModality(Qt::WindowModal);
  transcribeProgress->setMinimumDuration(0);
  connect(transcribeProgress, &QProgressDialog::canceled,
          this, &AudioFormatter::onTranscribeCancelled);

  // HTTP-ветка (feat/300): GIGAAM_URL задан — POST аудио на
  // transcribe-server (один движок на всех, в т.ч. Wine).
  // Выбор движка (feat/311): вызывающая сторона уже решила
  // (микрофон — свой, ручная — окно выбора). fast — tinyasr
  // без чанкера, accurate — точный GigaAM. Выбранный недоступен —
  // молча едет второй (его отказ и так громкий, висяка нет)
  const QString serverUrl=qEnvironmentVariable("GIGAAM_URL");

  if(!serverUrl.isEmpty())
  {
    transcribeViaHttp(serverUrl, audioPath);
    return;
  }

  const bool wantAccurate=(engine==QStringLiteral("accurate"));
  const bool gigaOk=VoiceTranscriptRunner::isAvailable();
  const bool tinyOk=TinyTranscriptRunner::isAvailable();

  if(wantAccurate && gigaOk)
  {
    transcribeRunner->start(audioPath);
    return;
  }

  if(!wantAccurate && tinyOk)
  {
    transcribeViaTiny(audioPath);
    return;
  }

  if(tinyOk)
  {
    transcribeViaTiny(audioPath);
    return;
  }

  transcribeRunner->start(audioPath);
}


// Убрать окно и прибить прогон (finished/failed/cancel — один путь)
void AudioFormatter::finishTranscribeUi(void)
{
  if(transcribeProgress!=nullptr)
  {
    transcribeProgress->close();
    transcribeProgress->deleteLater();
    transcribeProgress=nullptr;
  }

  if(transcribeRunner!=nullptr)
  {
    transcribeRunner->deleteLater();
    transcribeRunner=nullptr;
  }

  if(transcribeTiny!=nullptr)
  {
    transcribeTiny->deleteLater();
    transcribeTiny=nullptr;
  }

  // HTTP-ветка: таймер стопаем, reply отцепляем от слотов и только
  // потом abort — иначе finished придет вложенно и будет двойная
  // чистка (тот же класс граблей, что в transcribe-server, feat/295)
  if(transcribeHttpTimeout!=nullptr)
  {
    transcribeHttpTimeout->stop();
    transcribeHttpTimeout->deleteLater();
    transcribeHttpTimeout=nullptr;
  }

  if(transcribeReply!=nullptr)
  {
    disconnect(transcribeReply, nullptr, this, nullptr);
    transcribeReply->abort();
    transcribeReply->deleteLater();
    transcribeReply=nullptr;
  }

  if(transcribeNet!=nullptr)
  {
    transcribeNet->deleteLater();
    transcribeNet=nullptr;
  }
}


void AudioFormatter::onTranscribeProgress(int done, int total)
{
  if(transcribeProgress==nullptr)
    return;

  if(total>0)
  {
    transcribeProgress->setMaximum(total);
    transcribeProgress->setValue(done);
  }
  else
  {
    // Нарезка по тишине: количество кусков еще неизвестно
    transcribeProgress->setMaximum(0);
    transcribeProgress->setValue(0);
  }
}


void AudioFormatter::onTranscribeFinished(const QList<VoiceTranscriptSegment> &segments)
{
  finishTranscribeUi();

  if(segments.isEmpty())
  {
    if(AppContext::instance().globalParameters()->getStatusBar()!=nullptr)
      AppContext::instance().globalParameters()->getStatusBar()->showMessage(
        tr("Transcription is empty (silence?)"), 3000);
    return;
  }

  insertTranscript(transcribeHref, segments,
                   transcribeDurationMs, transcribeHideSecret);
}


void AudioFormatter::onTranscribeFailed(const QString &message)
{
  finishTranscribeUi();

  if(AppContext::instance().globalParameters()->getStatusBar()!=nullptr)
    AppContext::instance().globalParameters()->getStatusBar()->showMessage(message, 8000);
}


void AudioFormatter::onTranscribeCancelled(void)
{
  if(transcribeRunner!=nullptr)
    transcribeRunner->cancel();

  if(transcribeTiny!=nullptr)
    transcribeTiny->cancel();

  finishTranscribeUi();

  if(AppContext::instance().globalParameters()->getStatusBar()!=nullptr)
    AppContext::instance().globalParameters()->getStatusBar()->showMessage(
      tr("Transcription cancelled"), 3000);
}


// Быстрый контур transcribeWholeAndInsert (feat/302): tinyasr-cli
// локально, без чанкера. Отказы/вставка — те же onTranscribeFailed/
// onTranscribeFinished, что у остальных движков
void AudioFormatter::transcribeViaTiny(const QString &audioPath)
{
  transcribeEngine=QString::fromLatin1(TinyTranscriptRunner::ENGINE);
  transcribeTiny=new TinyTranscriptRunner(this);
  connect(transcribeTiny, &TinyTranscriptRunner::progress,
          this, &AudioFormatter::onTranscribeProgress);
  connect(transcribeTiny, &TinyTranscriptRunner::finished,
          this, &AudioFormatter::onTranscribeFinished);
  connect(transcribeTiny, &TinyTranscriptRunner::failed,
          this, &AudioFormatter::onTranscribeFailed);

  transcribeTiny->start(audioPath);
}


// HTTP-ветка transcribeWholeAndInsert (feat/300): файл целиком
// в POST, ответ — JSON сегментов. Прогресс — busy (как фаза нарезки
// у раннера): сервер долго молчит, потом отдает все сразу
void AudioFormatter::transcribeViaHttp(const QString &serverUrl,
                                       const QString &audioPath)
{
  QFile file(audioPath);

  if(!file.open(QIODevice::ReadOnly))
  {
    onTranscribeFailed(tr("Audio file not found, cannot transcribe"));
    return;
  }

  const QByteArray audio=file.readAll();
  file.close();

  if(audio.isEmpty())
  {
    onTranscribeFailed(tr("Audio file not found, cannot transcribe"));
    return;
  }

  QString base=serverUrl;

  while(base.endsWith(QLatin1Char('/')))
    base.chop(1);

  const QUrl url(base+QStringLiteral("/transcribe?name=")+
                 QString::fromUtf8(QUrl::toPercentEncoding(
                     QFileInfo(audioPath).fileName())));

  QNetworkRequest req(url);
  req.setHeader(QNetworkRequest::ContentTypeHeader,
                QStringLiteral("application/octet-stream"));

  // Общий секрет с transcribe-server, если задан лаунчером (fix/367)
  const QString transcribeToken=qEnvironmentVariable("MYTETRA_TRANSCRIBE_TOKEN");

  if(!transcribeToken.isEmpty())
    req.setRawHeader("X-MyTetra-Token", transcribeToken.toUtf8());

  transcribeNet=new QNetworkAccessManager(this);
  transcribeReply=transcribeNet->post(req, audio);
  connect(transcribeReply, &QNetworkReply::finished,
          this, &AudioFormatter::onTranscribeHttpFinished);

  // Лимит волн — 30 мин: дольше файла не бывает, висяка не будет
  // (тот же класс граблей, что вечный «Расшифровка...», feat/294)
  transcribeHttpTimeout=new QTimer(this);
  transcribeHttpTimeout->setSingleShot(true);
  connect(transcribeHttpTimeout, &QTimer::timeout,
          this, &AudioFormatter::onTranscribeHttpTimeout);
  transcribeHttpTimeout->start(30*60*1000);
}


void AudioFormatter::onTranscribeHttpFinished(void)
{
  QNetworkReply *reply=qobject_cast<QNetworkReply*>(sender());

  if(reply==nullptr || reply!=transcribeReply)
    return;

  // Отмена уже прибрана в onTranscribeCancelled: молча выходим,
  // иначе cancel превратится в failed
  if(reply->error()==QNetworkReply::OperationCanceledError)
    return;

  const QString netError=reply->errorString();
  const QByteArray body=reply->readAll();

  if(reply->error()!=QNetworkReply::NoError)
  {
    onTranscribeFailed(tr("Transcription server is not reachable: %1").arg(netError));
    return;
  }

  const VoiceTranscript::ServerReply parsed=
      VoiceTranscript::parseServerReply(body);

  if(parsed.broken)
  {
    onTranscribeFailed(tr("Transcription server returned bad data"));
    return;
  }

  if(!parsed.serverError.isEmpty())
  {
    onTranscribeFailed(tr("Transcription server returned an error: %1")
                       .arg(parsed.serverError));
    return;
  }

  onTranscribeFinished(parsed.segments);
}


void AudioFormatter::onTranscribeHttpTimeout(void)
{
  // reply->abort() дернет finished(Canceled) — тот молча выйдет,
  // поэтому failed шлем сами: он и приберет UI через finishTranscribeUi
  onTranscribeFailed(tr("Transcription timed out"));
}


// Вставка готовой расшифровки: короткая — блоком в текст,
// длинная — на выбор (целиком / вложение+заглушка / отмена).
// Вложение — loose-файл <аудио>.transcript.txt в каталоге записи:
// синкается как dirFile (см. SyncNoteIo), в индекс читается
// пробой напрямую. Существующий файл молча не перетирается.
bool AudioFormatter::insertTranscript(const QString &href,
                                      const QList<VoiceTranscriptSegment> &segments,
                                      qint64 durationMs,
                                       bool hideSecret)
{
  QString fileName=VoiceNoteHelper::fileNameFromHref(href);

  if(fileName.isEmpty())
    fileName=QFileInfo(VoiceNoteHelper::localPathFromHref(href)).fileName();

  if(fileName.isEmpty() || segments.isEmpty())
    return false;

  const QString workDir=editor->getWorkDirectory();

  if(workDir.isEmpty())
  {
    if(AppContext::instance().globalParameters()->getStatusBar()!=nullptr)
      AppContext::instance().globalParameters()->getStatusBar()->showMessage(tr("Save the note first"), 3000);

    return false;
  }

  const QString full=VoiceTranscript::fullText(segments);
  bool asAttachment=(VoiceTranscript::decidePlace(durationMs, full.length())==
                     VoiceTranscript::PlaceAsk);

  // Метки времени (feat/303): галочка диалога записи, читается здесь —
  // оба пути вставки (блок и вложение) покрываются без смены сигнатур
  const bool withLabels=AppContext::instance().appConfig()->servicesSection()->get_voiceNoteTimeLabels();

  // Длинная: спрашиваем целиком или вложением. Без авто-режима:
  // простыня в текст молча не едет (см. decidePlace)
  if(asAttachment)
  {
    QMessageBox box(editor);
    box.setWindowTitle(tr("Long transcript"));
    box.setText(tr("Transcription of \"%1\" is long (%2 characters). Insert it whole or as an attachment with a short preview?")
                .arg(fileName).arg(full.length()));
    QPushButton *inlineButton=box.addButton(tr("Insert whole"), QMessageBox::AcceptRole);
    QPushButton *attachButton=box.addButton(tr("Attach + preview"), QMessageBox::ActionRole);
    box.addButton(QMessageBox::Cancel);
    box.setDefaultButton(attachButton);
    box.exec();

    if(box.clickedButton()==nullptr)
      return false;

    if(box.clickedButton()!=inlineButton && box.clickedButton()!=attachButton)
      return false;

    asAttachment=(box.clickedButton()==attachButton);
  }

  QTextCursor cursor=textArea->textCursor();
  cursor.clearSelection();
  cursor.movePosition(QTextCursor::EndOfBlock);

  if(!asAttachment)
  {
    const int from=cursor.position();
    cursor.insertHtml(QStringLiteral("<br/>")+VoiceTranscript::inlineHtml(fileName, segments, withLabels));

    if(hideSecret)
      hideRangeAsSecret(textArea->document(), from, cursor.position());

    if(AppContext::instance().globalParameters()->getStatusBar()!=nullptr)
      AppContext::instance().globalParameters()->getStatusBar()->showMessage(tr("Transcript inserted"), 3000);

    return true;
  }

  const QString transcriptFile=VoiceTranscript::transcriptFileName(fileName);
  const QString transcriptPath=QDir::cleanPath(
      QDir(workDir).absoluteFilePath(transcriptFile));

  // Имя из href недоверенно: запись транскрипта обязана остаться
  // внутри каталога записи (fix/398)
  if(!transcriptPath.startsWith(
         QDir::cleanPath(QDir(workDir).absolutePath())+QLatin1Char('/')))
  {
    QMessageBox::warning(editor,
                         tr("Cannot write transcript"),
                         tr("Unsafe transcript file name"));
    return false;
  }

  if(QFileInfo::exists(transcriptPath))
  {
    const QMessageBox::StandardButton overwrite=
      QMessageBox::question(editor,
                            tr("Transcript exists"),
                            tr("File \"%1\" already exists. Overwrite it?").arg(transcriptFile),
                            QMessageBox::Yes | QMessageBox::No,
                            QMessageBox::No);

    if(overwrite!=QMessageBox::Yes)
      return false;
  }

  QSaveFile out(transcriptPath);

  if(!out.open(QIODevice::WriteOnly | QIODevice::Text))
  {
    QMessageBox::warning(editor,
                         tr("Cannot write transcript"),
                         tr("Cannot write file \"%1\"").arg(transcriptPath));
    return false;
  }

  const QByteArray transcriptBytes=VoiceTranscript::attachmentText(
      fileName, transcribeEngine, segments, withLabels).toUtf8();

  if(out.write(transcriptBytes)!=transcriptBytes.size() || !out.commit())
  {
    QMessageBox::warning(editor,
                         tr("Cannot write transcript"),
                         tr("Cannot write file \"%1\"").arg(transcriptPath));
    return false;
  }

  // Заглушка держит схему исходника (feat/314): TOC-якоря
  // строятся от этой же ссылки, иначе клик по TOC вложения
  // играл opus из каталога записи
  const int stubFrom=cursor.position();
  cursor.insertHtml(QStringLiteral("<br/>")+VoiceTranscript::stubHtml(
      VoiceNoteHelper::stripRange(href), fileName, transcriptFile, segments, withLabels));

  if(hideSecret)
    hideRangeAsSecret(textArea->document(), stubFrom, cursor.position());

  if(AppContext::instance().globalParameters()->getStatusBar()!=nullptr)
    AppContext::instance().globalParameters()->getStatusBar()->showMessage(
      tr("Transcript saved to \"%1\"").arg(transcriptFile), 3000);

  return true;
}


void AudioFormatter::onShowOriginalBubbleClicked(void)
{
  const QString href=voiceHrefUnderCursor();

  if(href.isEmpty() || !VoiceNoteHelper::rangeFromHref(href).has)
    return;

  const QString baseHref=VoiceNoteHelper::stripRange(href);

  // Целый бабл того же файла — прыгаем к нему (первый мигает,
  // про дубли честно пишем в статус). Целого нет — открываем
  // папку с файлом в проводнике: это и сырая ссылка (бабла
  // может не быть вовсе), и отрезок без целого бабла.
  // Все целые баблы того же файла (без #t)
  int originalCount=0;
  QTextDocument *doc=textArea->document();

  for(QTextBlock block=doc->firstBlock(); block.isValid(); block=block.next())
    for(QTextBlock::iterator it=block.begin(); !it.atEnd(); ++it)
    {
      const QTextFragment fragment=it.fragment();

      if(!fragment.isValid())
        continue;

      const QTextCharFormat format=fragment.charFormat();

      if(!VoiceNoteHelper::isBubbleFormat(format))
        continue;

      const QString bubbleHref=format.property(VoiceNoteHelper::BubblePropHref).toString();

      if(VoiceNoteHelper::stripRange(bubbleHref)==baseHref &&
         !VoiceNoteHelper::rangeFromHref(bubbleHref).has)
        ++originalCount;
    }

  // Целого бабла нет — открываем папку с файлом. Файла нет
  // вообще — честно пишем в статус
  if(originalCount<=0)
  {
    const QString filePath=VoiceNoteHelper::resolveFilePath(editor->getWorkDirectory(), href);
    const QString dir=QFileInfo(filePath).absolutePath();

    if(!filePath.isEmpty() && QDir(dir).exists())
      QDesktopServices::openUrl(QUrl::fromLocalFile(dir));
    else if(AppContext::instance().globalParameters()->getStatusBar()!=nullptr)
      AppContext::instance().globalParameters()->getStatusBar()->showMessage(tr("File not found"), 3000);

    return;
  }

  // Курсор — прямо перед баблом, сам бабл мигает флешем
  // (постоянное выделение здесь только мешало бы)
  const int pos=findBubblePos(baseHref);

  if(pos>=0)
  {
    QTextCursor cursor(doc);
    cursor.setPosition(pos);
    textArea->setTextCursor(cursor);
    textArea->ensureCursorVisible();

    flashBubblePos=pos;
    doc->markContentsDirty(pos, 1);
    QTimer::singleShot(700, this, &AudioFormatter::onFlashTimeout);
  }

  if(originalCount>1 && AppContext::instance().globalParameters()->getStatusBar()!=nullptr)
    AppContext::instance().globalParameters()->getStatusBar()->showMessage(
      tr("Sources: %1").arg(originalCount), 3000);
}


void AudioFormatter::onFlashTimeout(void)
{
  if(flashBubblePos<0)
    return;

  const int pos=flashBubblePos;
  flashBubblePos=-1;

  if(textArea!=nullptr && textArea->document()!=nullptr)
    textArea->document()->markContentsDirty(pos, 1);
}


bool AudioFormatter::isBubbleFlashing(int pos) const
{
  return pos>=0 && pos==flashBubblePos;
}

void AudioFormatter::onPlayVoiceClicked(void)
{  const QString href=voiceHrefUnderCursor();

  if(href.isEmpty())
    return;

  // Бабл играет на месте, старая ссылка открывает единый диалог
  // (там же и нарезка: слушать → A/B → вставить, два окна слиты).
  // Из меню точки клика нет: передается пустая, клик считается по кружку
  if(findBubblePos(href)>=0)
    onBubbleClicked(href, QPointF(-1.0, -1.0));
  else
    openAudioTagAndInsert(href);
}

void AudioFormatter::onDeleteVoiceClicked(void)
{
  const QString href=voiceHrefUnderCursor();

  if(href.isEmpty())
    return;

  const VoiceNoteHelper::Range playRange=VoiceNoteHelper::rangeFromHref(href);

  // Отрезок — это просто ссылка: файл общий с исходником и другими
  // отрезками, трогать его нельзя. Удаляется только сама ссылка
  if(playRange.has)
  {
    if(QMessageBox::question(editor,
                             tr("Delete segment link"),
                             tr("Delete segment link %1? File will be kept.").arg(
                               VoiceNoteHelper::linkTextRange(playRange.startMs, playRange.endMs)),
                             QMessageBox::Yes | QMessageBox::No,
                             QMessageBox::No)!=QMessageBox::Yes)
      return;

    // Играющий отрезок перед удалением останавливается
    if(activeHref==href)
      stopVoicePlayback();

    if(findBubblePos(href)>=0)
      selectVoiceBubbleRange(href);
    else
      selectVoiceLinkRange(href);

    textArea->textCursor().removeSelectedText();
    return;
  }

  const QString fileName=VoiceNoteHelper::fileNameFromHref(href);
  const QString filePath=VoiceNoteHelper::resolveFilePath(editor->getWorkDirectory(), href);

  // Файл может использоваться отрезками: честно предупреждаем,
  // что они перестанут играть (N шт. — без склонений, для любых N)
  int rangeCount=0;
  QTextDocument *doc=textArea->document();
  const QString baseHref=VoiceNoteHelper::stripRange(href);

  for(QTextBlock block=doc->firstBlock(); block.isValid(); block=block.next())
    for(QTextBlock::iterator it=block.begin(); !it.atEnd(); ++it)
    {
      const QTextFragment fragment=it.fragment();

      if(!fragment.isValid())
        continue;

      const QTextCharFormat format=fragment.charFormat();
      QString bubbleHref;

      if(VoiceNoteHelper::isBubbleFormat(format))
        bubbleHref=format.property(VoiceNoteHelper::BubblePropHref).toString();
      else if(format.anchorHref().startsWith(QStringLiteral("voicenote://")))
        bubbleHref=format.anchorHref();
      else
        continue;

      if(VoiceNoteHelper::stripRange(bubbleHref)==baseHref &&
         VoiceNoteHelper::rangeFromHref(bubbleHref).has)
        ++rangeCount;
    }

  QString question=tr("Delete voice note %1? Link text will be removed, file moved to trash.").arg(fileName);

  if(rangeCount>0)
    question+=QStringLiteral(" ")+tr("File is also used by %1 segment(s): they will stop playing.").arg(rangeCount);

  if(QMessageBox::question(editor,
                           tr("Delete voice note"),
                           question,
                           QMessageBox::Yes | QMessageBox::No,
                           QMessageBox::No)!=QMessageBox::Yes)
    return;

  // Играющий бабл того же файла перед удалением останавливается:
  // отрезок играет общий файл, без него встанет с ошибкой
  if(!activeHref.isEmpty() &&
     VoiceNoteHelper::stripRange(activeHref)==baseHref)
    stopVoicePlayback();

  // Текст ссылки или бабл вырезается (возвращается через Ctrl+Z),
  // файл уезжает в корзину средствами помощника
  if(findBubblePos(href)>=0)
    selectVoiceBubbleRange(href);
  else
    selectVoiceLinkRange(href);

  textArea->textCursor().removeSelectedText();

  if(QFileInfo(filePath).isFile())
    DiskHelper::removeFileToTrash(filePath);
}
