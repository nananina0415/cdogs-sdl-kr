#include "audio.h"

#include <limits.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>

#include <SDL_endian.h>
#include <SDL_mutex.h>

#include "audio_bs6.h"
#include "audio_n3d.h"
#include "audio_sod.h"
#include "audio_wl1.h"
#include "audio_wl6.h"
#include "mame/fmopl.h"

static int volume = 20;
enum { EFFECT_OPL, MUSIC_OPL, OPL_CHIP_COUNT };
static SDL_mutex *oplMutex;
#define OPL_CHANNELS 9
#define MUSIC_RATE 700
#define SOUND_RATE 140 // Also affects PC Speaker sounds
#define SOUND_TICKS (MUSIC_RATE / SOUND_RATE)
#define SAMPLES_PER_MUSIC_TICK (MUSIC_SAMPLE_RATE / MUSIC_RATE)
enum { OPL_WAVEFORM_CONTROL = 0x01, OPL_ENABLE_WAVEFORM = 0x20 };

#pragma pack(push, 1)
typedef struct
{
	uint8_t mChar, cChar, mScale, cScale, mAttack, cAttack, mSus, cSus, mWave,
		cWave, nConn,

		// These are only for Muse - these bytes are really unused
		voice, mode;
	uint8_t unused[3];
} AlInstrument;

typedef struct
{
	uint32_t length;
	uint16_t priority;
	AlInstrument inst;
	uint8_t block;
	uint8_t data[1];
} AdLibSound;
#pragma pack(pop)

#define alOut(n, b) YM3812Write(EFFECT_OPL, n, b, &volume)

//      Register addresses
// Operator stuff
#define alChar 0x20
#define alScale 0x40
#define alAttack 0x60
#define alSus 0x80
#define alWave 0xe0
// Channel stuff
#define alFreqL 0xa0
#define alFreqH 0xb0
#define alFeedCon 0xc0
// Global stuff
#define alEffects 0xbd

static void AlSetChanInst(const AlInstrument *inst, unsigned int chan)
{
	static const uint8_t chanOps[OPL_CHANNELS] = {0,   1,	 2,	   8,	9,
												  0xA, 0x10, 0x11, 0x12};
	uint8_t c, m;

	m = chanOps[chan]; // modulator cell for channel
	c = m + 3;		   // carrier cell for channel
	alOut(m + alChar, inst->mChar);
	alOut(m + alScale, inst->mScale);
	alOut(m + alAttack, inst->mAttack);
	alOut(m + alSus, inst->mSus);
	alOut(m + alWave, inst->mWave);
	alOut(c + alChar, inst->cChar);
	alOut(c + alScale, inst->cScale);
	alOut(c + alAttack, inst->cAttack);
	alOut(c + alSus, inst->cSus);
	alOut(c + alWave, inst->cWave);

	alOut(chan + alFreqL, 0);
	alOut(chan + alFreqH, 0);
	alOut(chan + alFeedCon, 0);
}

bool CWAudioInit(void)
{
	oplMutex = SDL_CreateMutex();
	if (!oplMutex)
	{
		return false;
	}
	if (YM3812Init(OPL_CHIP_COUNT, 3579545, MUSIC_SAMPLE_RATE))
	{
		fprintf(stderr, "Unable to create virtual OPL\n");
		SDL_DestroyMutex(oplMutex);
		oplMutex = NULL;
		return false;
	}
	return true;
}
void CWAudioTerminate(void)
{
	YM3812Shutdown();
	SDL_DestroyMutex(oplMutex);
	oplMutex = NULL;
}

int CWAudioLoadHead(CWAudioHead *head, const char *path)
{
	int err = 0;
	CWAudioHead loaded = {0};
	FILE *f = fopen(path, "rb");
	if (!f)
	{
		err = -1;
		fprintf(stderr, "Failed to read %s\n", path);
		goto bail;
	}

	if (fseek(f, 0, SEEK_END) != 0)
	{
		err = -1;
		goto bail;
	}
	const long fsize = ftell(f);
	if (fsize < (long)(2 * sizeof(uint32_t)) || fsize % sizeof(uint32_t) != 0 ||
		fseek(f, 0, SEEK_SET) != 0)
	{
		err = -1;
		goto bail;
	}
	loaded.nOffsets = fsize / sizeof(uint32_t);
	loaded.offsets = malloc((size_t)fsize);
	if (!loaded.offsets ||
		fread(loaded.offsets, sizeof(uint32_t), loaded.nOffsets, f) != loaded.nOffsets)
	{
		err = -1;
		fprintf(stderr, "Failed to read audio head\n");
		goto bail;
	}
	for (size_t i = 0; i < loaded.nOffsets; i++)
	{
		loaded.offsets[i] = SDL_SwapLE32(loaded.offsets[i]);
	}
	CWAudioHeadFree(head);
	*head = loaded;
	loaded.offsets = NULL;

	if (oplMutex && SDL_LockMutex(oplMutex) == 0)
	{
		for (int i = 1; i < 0xf6; i++)
		{
			alOut(i, 0);
		}
		alOut(OPL_WAVEFORM_CONTROL, OPL_ENABLE_WAVEFORM);
		SDL_UnlockMutex(oplMutex);
	}

bail:
	free(loaded.offsets);
	if (f)
	{
		fclose(f);
	}
	return err;
}

void CWAudioHeadFree(CWAudioHead *head)
{
	free(head->offsets);
	head->offsets = NULL;
	head->nOffsets = 0;
}

int CWAudioLoadAudioT(CWAudio *audio, const CWMapType type, const char *path)
{
	int err = 0;
	char *data = NULL;
	FILE *f = fopen(path, "rb");
	if (!f)
	{
		err = -1;
		fprintf(stderr, "Failed to read %s\n", path);
		goto bail;
	}

	if (audio->head.nOffsets < 2 || fseek(f, 0, SEEK_END) != 0)
	{
		err = -1;
		goto bail;
	}
	const uint32_t len = audio->head.offsets[audio->head.nOffsets - 1];
	const long fsize = ftell(f);
	if (fsize < 0 || len == 0 || (unsigned long)fsize < len ||
		fseek(f, 0, SEEK_SET) != 0)
	{
		err = -1;
		goto bail;
	}
	data = malloc(len);
	if (!data || fread(data, 1, len, f) != len)
	{
		err = -1;
		fprintf(stderr, "Failed to read audio data\n");
		goto bail;
	}
	switch (type)
	{
	case CWMAPTYPE_WL1:
		CWAudioWL1LoadAudioT(audio);
		break;
	case CWMAPTYPE_WL6:
		CWAudioWL6LoadAudioT(audio);
		break;
	case CWMAPTYPE_SOD:
		CWAudioSODLoadAudioT(audio);
		break;
	case CWMAPTYPE_BS1:
	case CWMAPTYPE_BS6:
		CWAudioBS6LoadAudioT(audio);
		break;
	case CWMAPTYPE_N3D:
		CWAudioN3DLoadAudioT(audio);
		break;
	default:
		fprintf(stderr, "Unknown map type\n");
		err = -1;
		goto bail;
	}
	free(audio->data);
	audio->data = data;
	audio->dataLen = len;
	data = NULL;

bail:
	free(data);
	if (f)
	{
		fclose(f);
	}
	return err;
}

void CWAudioFree(CWAudio *audio)
{
	CWAudioHeadFree(&audio->head);
	free(audio->data);
	WAD_Close(audio->wad);
	memset(audio, 0, sizeof *audio);
}

static int GetAudioRange(
	const CWAudio *audio, const int first, const int count, const int i,
	const char **data, size_t *len)
{
	*data = NULL;
	*len = 0;
	if (i < 0 || i >= count || first < 0 || audio->head.nOffsets < 2 ||
		!audio->data)
	{
		return -1;
	}
	const size_t index = (size_t)first + (size_t)i;
	if (index >= audio->head.nOffsets - 1)
	{
		return -1;
	}
	const uint32_t start = audio->head.offsets[index];
	const uint32_t end = audio->head.offsets[index + 1];
	if (start >= end || end > audio->dataLen)
	{
		return -1;
	}
	*data = audio->data + start;
	*len = end - start;
	return 0;
}

int CWAudioGetAdlibSoundRaw(
	const CWAudio *audio, const int i, const char **data, size_t *len)
{
	return GetAudioRange(audio, audio->startAdlibSounds, audio->nSound, i, data, len);
}

int CWAudioGetAdlibSound(
	const CWAudio *audio, const int idx, char **data, size_t *len)
{
	*data = NULL;
	*len = 0;
	const char *rawData;
	size_t rawLen;
	int err = CWAudioGetAdlibSoundRaw(audio, idx, &rawData, &rawLen);
	if (err != 0)
	{
		return err;
	}

	const size_t headerLen = offsetof(AdLibSound, data);
	if (rawLen < headerLen)
	{
		return -1;
	}
	const AdLibSound *sound = (const AdLibSound *)rawData;
	const size_t soundLen = SDL_SwapLE32(sound->length);
	const size_t bytesPerStep = SAMPLES_PER_MUSIC_TICK * SOUND_TICKS *
		MUSIC_AUDIO_CHANNELS * sizeof(int16_t);
	if (soundLen > rawLen - headerLen || soundLen > UINT32_MAX / bytesPerStep)
	{
		return -1;
	}
	if (soundLen == 0)
	{
		return 0;
	}
	const size_t decodedLen = soundLen * bytesPerStep;
	*data = SDL_malloc(decodedLen);
	if (!*data)
	{
		return -1;
	}
	if (!oplMutex || SDL_LockMutex(oplMutex) != 0)
	{
		SDL_free(*data);
		*data = NULL;
		return -1;
	}
	*len = decodedLen;
	const uint8_t alBlock = ((sound->block & 7) << 2) | 0x20;
	AlSetChanInst(&sound->inst, 0);

	const uint8_t *alSound = sound->data;
	int16_t *stream16 = (int16_t *)*data;
	for (size_t alLengthLeft = soundLen; alLengthLeft > 0;
		 alLengthLeft--)
	{
		// THIS is the way the original Wolfenstein 3-D code handled it!
		if (*alSound)
		{
			alOut(alFreqL, *alSound);
			alOut(alFreqH, alBlock);
		}
		else
			alOut(alFreqH, 0);
		alSound++;

		for (int i = 0; i < SOUND_TICKS; i++)
		{
			YM3812UpdateOne(EFFECT_OPL, stream16, SAMPLES_PER_MUSIC_TICK);
			stream16 += SAMPLES_PER_MUSIC_TICK * MUSIC_AUDIO_CHANNELS;
		}
	}
	alOut(alFreqH, 0);
	SDL_UnlockMutex(oplMutex);

	return 0;
}

int CWAudioGetMusicRaw(
	const CWAudio *audio, const int i, const char **data, size_t *len)
{
	const int err = GetAudioRange(audio, audio->startMusic, audio->nMusic, i, data, len);
	if (err == 0 && *len == 88)
	{
		*len = 0;
		*data = NULL;
	}
	return err;
}

int CWAudioGetWadMusic(
	CWAudio *audio, const int idx, char **data, size_t *len)
{
	*data = NULL;
	*len = 0;
	wadentry_t *entry = WAD_GetEntry(audio->wad, idx);
	if (!entry || entry->length <= 0 || entry->length > INT_MAX)
	{
		return -1;
	}
	*data = malloc(entry->length);
	if (!*data)
	{
		return -1;
	}
	const int err = WAD_GetEntryData(audio->wad, entry, (unsigned char *)*data);
	if (err != 0)
	{
		free(*data);
		*data = NULL;
		return err;
	}
	*len = entry->length;
	return 0;
}

enum
{
	IMF_EVENT_BYTES = 4,
	SAMPLES_PER_TICK = SAMPLES_PER_MUSIC_TICK * MUSIC_AUDIO_CHANNELS
};

typedef struct
{
	char riff[4];
	Uint32 riffSize;
	char wave[4];
	char fmt[4];
	Uint32 fmtSize;
	Uint16 format;
	Uint16 channels;
	Uint32 sampleRate;
	Uint32 byteRate;
	Uint16 blockAlign;
	Uint16 bitsPerSample;
	char data[4];
	Uint32 dataSize;
} WaveHeader;
SDL_COMPILE_TIME_ASSERT(wave_header_size, sizeof(WaveHeader) == 44);

typedef struct
{
	WaveHeader header;
	Sint64 position;
	Uint32 dataSize;
	size_t sequenceLen;
	size_t nextEvent;
	Uint64 eventTick;
	Uint64 nextTick;
	int16_t samples[SAMPLES_PER_TICK];
	unsigned char sequence[];
} AdlibMusic;

static unsigned int IMFDelay(const unsigned char *event)
{
	return event[2] | (event[3] << 8);
}

static void AdlibMusicRenderTick(AdlibMusic *song)
{
	if (song->nextTick == 0)
	{
		YM3812ResetChip(MUSIC_OPL);
		YM3812Write(MUSIC_OPL, OPL_WAVEFORM_CONTROL, OPL_ENABLE_WAVEFORM, &volume);
		song->nextEvent = 0;
		song->eventTick = 0;
	}
	while (song->nextEvent < song->sequenceLen && song->eventTick <= song->nextTick)
	{
		const unsigned char *event = song->sequence + song->nextEvent;
		YM3812Write(MUSIC_OPL, event[0], event[1], &volume);
		song->eventTick = song->nextTick + IMFDelay(event);
		song->nextEvent += IMF_EVENT_BYTES;
	}
	YM3812UpdateOne(MUSIC_OPL, song->samples, SAMPLES_PER_MUSIC_TICK);
#if SDL_BYTEORDER == SDL_BIG_ENDIAN
	for (size_t i = 0; i < SAMPLES_PER_TICK; i++)
	{
		song->samples[i] = SDL_SwapLE16(song->samples[i]);
	}
#endif
	song->nextTick++;
}

static Sint64 SDLCALL AdlibMusicSize(SDL_RWops *rw)
{
	const AdlibMusic *song = rw->hidden.unknown.data1;
	return sizeof song->header + (Sint64)song->dataSize;
}

static Sint64 SDLCALL AdlibMusicSeek(SDL_RWops *rw, Sint64 offset, int whence)
{
	AdlibMusic *song = rw->hidden.unknown.data1;
	const Sint64 size = AdlibMusicSize(rw);
	Sint64 base;
	switch (whence)
	{
	case RW_SEEK_SET:
		base = 0;
		break;
	case RW_SEEK_CUR:
		base = song->position;
		break;
	case RW_SEEK_END:
		base = size;
		break;
	default:
		return -1;
	}
	if (offset < -base || offset > size - base)
	{
		return -1;
	}
	song->position = base + offset;
	return song->position;
}

static size_t SDLCALL AdlibMusicRead(
	SDL_RWops *rw, void *buffer, size_t size, size_t count)
{
	AdlibMusic *song = rw->hidden.unknown.data1;
	if (size == 0)
	{
		return 0;
	}
	const Uint64 available = AdlibMusicSize(rw) - song->position;
	if (count > available / size)
	{
		count = (size_t)(available / size);
	}
	size_t bytes = count * size;
	unsigned char *out = buffer;
	if (bytes > 0 && song->position < (Sint64)sizeof song->header)
	{
		const size_t headerLeft = sizeof song->header - (size_t)song->position;
		const size_t copied = bytes < headerLeft ? bytes : headerLeft;
		memcpy(out, (const unsigned char *)&song->header + song->position, copied);
		song->position += copied;
		out += copied;
		bytes -= copied;
	}
	if (bytes == 0)
	{
		return count;
	}

	// 에뮬레이터의 공유 상태를 오디오 콜백과 효과음 로더가 함께 사용한다.
	SDL_LockMutex(oplMutex);
	while (bytes > 0)
	{
		const Uint64 pcmOffset = song->position - (Sint64)sizeof song->header;
		const Uint64 tick = pcmOffset / sizeof song->samples;
		if (song->nextTick > tick + 1)
		{
			song->nextTick = 0;
		}
		while (song->nextTick <= tick)
		{
			AdlibMusicRenderTick(song);
		}
		const size_t offset = (size_t)(pcmOffset % sizeof song->samples);
		const size_t availableBytes = sizeof song->samples - offset;
		const size_t copied = bytes < availableBytes ? bytes : availableBytes;
		memcpy(out, (const unsigned char *)song->samples + offset, copied);
		song->position += copied;
		out += copied;
		bytes -= copied;
	}
	SDL_UnlockMutex(oplMutex);
	return count;
}

static int SDLCALL AdlibMusicClose(SDL_RWops *rw)
{
	free(rw->hidden.unknown.data1);
	SDL_FreeRW(rw);
	return 0;
}

SDL_RWops *CWAudioOpenAdlibMusic(const CWAudio *audio, const int idx)
{
	const char *rawData;
	size_t rawLen;
	if (!oplMutex || CWAudioGetMusicRaw(audio, idx, &rawData, &rawLen) != 0 ||
		rawLen < sizeof(uint16_t))
	{
		return NULL;
	}
	const unsigned char *sequence = (const unsigned char *)rawData;
	size_t sequenceLen = (uint16_t)(sequence[0] | (sequence[1] << 8));
	if (sequenceLen)
	{
		sequence += sizeof(uint16_t);
		rawLen -= sizeof(uint16_t);
	}
	else
	{
		sequenceLen = rawLen;
	}
	if (sequenceLen > rawLen || sequenceLen % IMF_EVENT_BYTES != 0)
	{
		return NULL;
	}

	// 믹서가 요청하는 PCM만 합성할 수 있도록 WAV 헤더에 전체 길이를 기록한다.
	Uint64 ticks = 1;
	for (size_t i = 0; i < sequenceLen - IMF_EVENT_BYTES; i += IMF_EVENT_BYTES)
	{
		ticks += IMFDelay(sequence + i);
	}
	const Uint16 blockAlign = MUSIC_AUDIO_CHANNELS * sizeof(int16_t);
	const Uint32 bytesPerTick = SAMPLES_PER_TICK * sizeof(int16_t);
	const Uint32 riffHeaderSize = sizeof(WaveHeader) - 8;
	if (ticks > (UINT32_MAX - riffHeaderSize) / bytesPerTick ||
		sequenceLen > SIZE_MAX - sizeof(AdlibMusic))
	{
		return NULL;
	}

	SDL_RWops *rw = SDL_AllocRW();
	if (!rw)
	{
		return NULL;
	}
	AdlibMusic *song = calloc(1, sizeof *song + sequenceLen);
	if (!song)
	{
		SDL_FreeRW(rw);
		return NULL;
	}
	song->dataSize = (Uint32)ticks * bytesPerTick;
	song->sequenceLen = sequenceLen;
	memcpy(song->sequence, sequence, sequenceLen);
	song->header = (WaveHeader){
		.riff = {'R', 'I', 'F', 'F'},
		.riffSize = SDL_SwapLE32(riffHeaderSize + song->dataSize),
		.wave = {'W', 'A', 'V', 'E'},
		.fmt = {'f', 'm', 't', ' '},
		.fmtSize = SDL_SwapLE32(16),
		.format = SDL_SwapLE16(1),
		.channels = SDL_SwapLE16(MUSIC_AUDIO_CHANNELS),
		.sampleRate = SDL_SwapLE32(MUSIC_SAMPLE_RATE),
		.byteRate = SDL_SwapLE32(MUSIC_SAMPLE_RATE * blockAlign),
		.blockAlign = SDL_SwapLE16(blockAlign),
		.bitsPerSample = SDL_SwapLE16(sizeof(int16_t) * CHAR_BIT),
		.data = {'d', 'a', 't', 'a'},
		.dataSize = SDL_SwapLE32(song->dataSize)
	};

	rw->size = AdlibMusicSize;
	rw->seek = AdlibMusicSeek;
	rw->read = AdlibMusicRead;
	rw->write = NULL;
	rw->close = AdlibMusicClose;
	rw->type = SDL_RWOPS_UNKNOWN;
	rw->hidden.unknown.data1 = song;
	return rw;
}

int CWAudioGetLevelMusic(const CWMapType type, const int level)
{
	switch (type)
	{
	case CWMAPTYPE_WL1:
	case CWMAPTYPE_WL6:
		return CWAudioWL6GetLevelMusic(level);
	case CWMAPTYPE_SOD:
		return CWAudioSODGetLevelMusic(level);
	case CWMAPTYPE_N3D:
		return CWAudioN3DGetLevelMusic(level);
	default:
		return -1;
	}
}

int CWAudioGetSong(const CWMapType type, const CWSongType song)
{
	switch (type)
	{
	case CWMAPTYPE_WL1:
	case CWMAPTYPE_WL6:
		return CWAudioWL6GetSong(song);
	case CWMAPTYPE_SOD:
		return CWAudioSODGetSong(song);
	case CWMAPTYPE_N3D:
		return CWAudioN3DGetSong(song);
	default:
		return -1;
	}
}
