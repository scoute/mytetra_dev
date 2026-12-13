// tinyasr-cli: тонкая обёртка над libtinyasr (dkaraush/tinyasr, GPL-3.0-or-later).
// Этот файл — тоже GPL-3.0-or-later: собранный бинарник линкует GPL-библиотеку.
// Отдельный процесс: copyleft границу процесса не пересекает (см. transcribe-server).
//
// Вход: model.tzf + silero_vad.onnx + аудио (.wav RIFF s16/f32 или .raw s16le
// mono 16kHz). Декодированием opus/m4a/mp3 занимается вызывающий (ffmpeg):
// сюда только готовый PCM. Частота обязана быть 16000 — иначе громкий отказ,
// а не тихая каша (правило fail-loud, feat/294).
// Выход: stdout — по одному JSON-массиву слов на строку (verbatim file_next:
// [{"text","start","end"}...], секунды); каждая строка — готовый сегмент.
// stderr — логи. Ненулевой exit + текст в stderr при любой проблеме.

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include "tinyasr.h"

static uint8_t *readAll(const char *path, size_t *len)
{
    FILE *f=fopen(path, "rb");

    if(!f)
    {
        fprintf(stderr, "tinyasr-cli: cannot open %s\n", path);
        return NULL;
    }

    fseek(f, 0, SEEK_END);
    long n=ftell(f);
    fseek(f, 0, SEEK_SET);

    if(n<=0)
    {
        fclose(f);
        fprintf(stderr, "tinyasr-cli: empty file %s\n", path);
        return NULL;
    }

    uint8_t *buf=(uint8_t*)malloc((size_t)n);

    if(fread(buf, 1, (size_t)n, f)!=(size_t)n)
    {
        fclose(f);
        free(buf);
        fprintf(stderr, "tinyasr-cli: read failed %s\n", path);
        return NULL;
    }

    fclose(f);
    *len=(size_t)n;
    return buf;
}

static uint16_t rdU16(const uint8_t *p)
{
    return (uint16_t)(p[0] | (p[1]<<8));
}

static uint32_t rdU32(const uint8_t *p)
{
    return (uint32_t)(p[0] | (p[1]<<8) | (p[2]<<16) | ((uint32_t)p[3]<<24));
}

// Минимум RIFF/WAVE: PCM s16 или IEEE float, любое число каналов (->mono).
// Возвращает float PCM 16kHz mono. Частота не 16000 — отказ (не ресемплим:
// ресемплингом владеет вызывающий через ffmpeg, двойная трактовка хуже).
static float *parseWav(const uint8_t *buf, size_t len, size_t *outN)
{
    if(len<12 || memcmp(buf, "RIFF", 4)!=0 || memcmp(buf+8, "WAVE", 4)!=0)
    {
        fprintf(stderr, "tinyasr-cli: not a RIFF/WAVE file\n");
        return NULL;
    }

    uint16_t audioFmt=0, channels=0, bits=0;
    uint32_t sampleRate=0;
    const uint8_t *data=NULL;
    size_t dataLen=0;
    size_t pos=12;

    while(pos+8<=len)
    {
        char id[5];
        memcpy(id, buf+pos, 4);
        id[4]='\0';
        uint32_t chunkLen=rdU32(buf+pos+4);

        if(pos+8+chunkLen>len)
            break;

        if(memcmp(id, "fmt ", 4)==0 && chunkLen>=16)
        {
            audioFmt=rdU16(buf+pos+8);
            channels=rdU16(buf+pos+10);
            sampleRate=rdU32(buf+pos+12);
            bits=rdU16(buf+pos+22);
        }
        else if(memcmp(id, "data", 4)==0)
        {
            data=buf+pos+8;
            dataLen=chunkLen;
        }

        pos+=8+chunkLen+(chunkLen&1);
    }

    if(!data)
    {
        fprintf(stderr, "tinyasr-cli: no data chunk\n");
        return NULL;
    }

    if(sampleRate!=16000)
    {
        fprintf(stderr, "tinyasr-cli: sample rate %u != 16000, "
                "decode to 16kHz first (ffmpeg -ar 16000)\n", sampleRate);
        return NULL;
    }

    if(channels==0)
    {
        fprintf(stderr, "tinyasr-cli: bad fmt chunk\n");
        return NULL;
    }

    size_t frameBytes=0;
    int isFloat=(audioFmt==3);

    if(audioFmt==1 && bits==16)
        frameBytes=channels*2;
    else if(isFloat && bits==32)
        frameBytes=channels*4;
    else
    {
        fprintf(stderr, "tinyasr-cli: unsupported format (fmt=%u bits=%u), "
                "need PCM s16 or float32\n", audioFmt, bits);
        return NULL;
    }

    size_t frames=dataLen/frameBytes;
    float *pcm=(float*)malloc(frames*sizeof(float));

    if(!pcm)
    {
        fprintf(stderr, "tinyasr-cli: out of memory\n");
        return NULL;
    }

    for(size_t i=0; i<frames; i++)
    {
        double acc=0.0;

        for(uint16_t ch=0; ch<channels; ch++)
        {
            const uint8_t *s=data+(i*channels+ch)*(isFloat?4:2);

            if(isFloat)
            {
                float v;
                memcpy(&v, s, 4);
                acc+=v;
            }
            else
            {
                int16_t v=(int16_t)(s[0] | (s[1]<<8));
                acc+=v/32768.0;
            }
        }

        pcm[i]=(float)(acc/channels);
    }

    *outN=frames;
    return pcm;
}

static int hasSuffix(const char *name, const char *suf)
{
    size_t n=strlen(name), s=strlen(suf);
    return n>=s && strcmp(name+n-s, suf)==0;
}

int main(int argc, char **argv)
{
    if(argc<5)
    {
        fprintf(stderr, "usage: %s model.tzf silero_vad.onnx input.wav|input.raw langs [beam] [threads]\n"
                "  langs: e.g. ru (empty: model default); beam 0 = default 4\n"
                "  stdout: one JSON word-array per line; stderr: logs\n", argv[0]);
        return 2;
    }

    const char *langs=argv[4];
    uint32_t beam=(argc>5) ? (uint32_t)atoi(argv[5]) : 0;
    uint32_t threads=(argc>6) ? (uint32_t)atoi(argv[6]) : 4;

    size_t asrLen=0, vadLen=0;
    uint8_t *asr=readAll(argv[1], &asrLen);
    uint8_t *vad=readAll(argv[2], &vadLen);

    if(!asr || !vad)
    {
        free(asr);
        free(vad);
        return 1;
    }

    float *pcm=NULL;
    size_t nSamples=0;

    if(hasSuffix(argv[3], ".raw"))
    {
        size_t rawLen=0;
        uint8_t *raw=readAll(argv[3], &rawLen);

        if(!raw)
        {
            free(asr);
            free(vad);
            return 1;
        }

        nSamples=rawLen/2;
        pcm=(float*)malloc(nSamples*sizeof(float));

        if(!pcm)
        {
            fprintf(stderr, "tinyasr-cli: out of memory\n");
            free(raw);
            free(asr);
            free(vad);
            return 1;
        }

        for(size_t i=0; i<nSamples; i++)
        {
            int16_t v=(int16_t)(raw[2*i] | (raw[2*i+1]<<8));
            pcm[i]=v/32768.0f;
        }

        free(raw);
    }
    else
    {
        size_t wavLen=0;
        uint8_t *wav=readAll(argv[3], &wavLen);

        if(!wav)
        {
            free(asr);
            free(vad);
            return 1;
        }

        pcm=parseWav(wav, wavLen, &nSamples);
        free(wav);

        if(!pcm)
        {
            free(asr);
            free(vad);
            return 1;
        }
    }

    if(nSamples==0)
    {
        fprintf(stderr, "tinyasr-cli: no audio samples\n");
        free(pcm);
        free(asr);
        free(vad);
        return 1;
    }

    char err[512];
    err[0]='\0';
    tinyasr_models *m=tinyasr_load(asr, asrLen, vad, vadLen, err, sizeof(err));
    free(asr);
    free(vad);

    if(!m)
    {
        fprintf(stderr, "tinyasr-cli: load failed: %s\n", err);
        free(pcm);
        return 1;
    }

    fprintf(stderr, "tinyasr-cli: version=%u chunk_ms=%u langs=",
            tinyasr_version(), tinyasr_chunk_ms(m));

    for(uint32_t i=0; i<tinyasr_lang_count(m); i++)
        fprintf(stderr, "%s%s", i?",":"", tinyasr_lang(m, i));

    fprintf(stderr, " threads=%u beam=%u samples=%lu\n",
            threads, beam, (unsigned long)nSamples);

    tinyasr_set_threads(m, threads);

    tinyasr_file *f=tinyasr_file_new(m, pcm, nSamples,
                                     (langs[0]=='\0') ? NULL : langs, beam);
    free(pcm);

    if(!f)
    {
        fprintf(stderr, "tinyasr-cli: file_new failed\n");
        tinyasr_free(m);
        return 1;
    }

    fprintf(stderr, "tinyasr-cli: lang=%s\n", tinyasr_file_lang(f));

    size_t pieces=0;
    const char *piece;

    while((piece=tinyasr_file_next(f))!=NULL)
    {
        printf("%s\n", piece);
        pieces++;
    }

    fprintf(stderr, "tinyasr-cli: done, pieces=%lu progress=%.2f\n",
            (unsigned long)pieces, tinyasr_file_progress(f));

    tinyasr_file_free(f);
    tinyasr_free(m);
    return 0;
}
