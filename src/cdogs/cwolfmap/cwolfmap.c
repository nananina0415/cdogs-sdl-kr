#include "cwolfmap.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <SDL_endian.h>
#ifdef _MSC_VER
#include <direct.h>
#include <io.h>
#define access _access
/* Values for the second argument to access.
   These may be OR'd together.  */
#define R_OK 4 /* Test for read permission.  */
#define W_OK 2 /* Test for write permission.  */
#define F_OK 0 /* Test for existence.  */
#else
#include <sys/time.h>
#include <unistd.h>
#endif

#include "audio_n3d.h"
#include "audiowl6.h"
#include "expand.h"
#include "n3d.h"

// TODO: use map header magic value
#define MAGIC 0xABCD

#ifndef PATH_MAX
#define PATH_MAX 4096
#endif

CWMapType CWGetType(
	const char *path, const char **ext, const char **ext1,
	const int spearMission)
{
	char pathBuf[PATH_MAX];
	if (strlen(path) > sizeof pathBuf - sizeof "/MAPHEAD.SD2147483647")
	{
		return CWMAPTYPE_UNKNOWN;
	}
	sprintf(pathBuf, "%s/MAPHEAD.WL1", path);
	if (access(pathBuf, F_OK) != -1)
	{
		if (ext && ext1)
			*ext = *ext1 = "WL1";
		return CWMAPTYPE_WL1;
	}
	sprintf(pathBuf, "%s/MAPHEAD.WL6", path);
	if (access(pathBuf, F_OK) != -1)
	{
		if (ext && ext1)
			*ext = *ext1 = "WL6";
		return CWMAPTYPE_WL6;
	}
	sprintf(pathBuf, "%s/MAPHEAD.SD%d", path, spearMission);
	if (access(pathBuf, F_OK) != -1)
	{
		if (ext && ext1)
		{
			// Steam keeps common files as .SOD extension,
			// but specific files as .SD1/.SD2/.SD3 extension
			switch (spearMission)
			{
			case 1:
				*ext = "SD1";
				break;
			case 2:
				*ext = "SD2";
				break;
			case 3:
				*ext = "SD3";
				break;
			}
			*ext1 = "SOD";
		}
		return CWMAPTYPE_SOD;
	}
	else
	{
		sprintf(pathBuf, "%s/MAPHEAD.SOD", path);
		if (access(pathBuf, F_OK) != -1)
		{
			if (ext && ext1)
				*ext = *ext1 = "SOD";
			return CWMAPTYPE_SOD;
		}
	}
	sprintf(pathBuf, "%s/MAPHEAD.BS6", path);
	if (access(pathBuf, F_OK) != -1)
	{
		if (ext && ext1)
			*ext = *ext1 = "BS6";
		return CWMAPTYPE_BS6;
	}
	sprintf(pathBuf, "%s/MAPHEAD.BS1", path);
	if (access(pathBuf, F_OK) != -1)
	{
		if (ext && ext1)
			*ext = *ext1 = "BS1";
		return CWMAPTYPE_BS1;
	}
	sprintf(pathBuf, "%s/maphead.n3d", path);
	if (access(pathBuf, F_OK) != -1)
	{
		if (ext && ext1)
			*ext = *ext1 = "n3d";
		return CWMAPTYPE_N3D;
	}
	return CWMAPTYPE_UNKNOWN;
}

static int LoadMapHead(CWolfMap *map, const char *path);
static void LevelsFree(CWolfMap *map);
static void LevelFree(CWLevel *level);
static int LoadLevel(
	const CWolfMap *map, CWLevel *level, const unsigned char *data,
	size_t dataSize, size_t offset);

typedef enum
{
	CW_READ_MAP_HEADER,
	CW_READ_MAP_FILE,
	CW_READ_LEVELS,
	CW_READ_AUDIO_HEADER,
	CW_READ_AUDIO,
	CW_READ_SWAP,
	CW_READ_N3D,
	CW_READ_COMPLETE,
	CW_READ_FAILED
} CWReadPhase;

struct CWReadTask
{
	CWolfMap *Map;
	char *Directory;
	const char *Extension;
	const char *Alternate;
	CWReadPhase Phase;
	bool ResourceFailed;
	bool RepeatingMapFile;
	unsigned char *MapData;
	size_t MapDataSize;
	int NextLevel;
};

static bool BuildWolfPath(
	char *buffer, const size_t size, const char *directory, const char *file,
	const char *extension)
{
	const int length = snprintf(buffer, size, "%s/%s.%s", directory, file, extension);
	return length >= 0 && (size_t)length < size;
}

CWReadTask *CWReadStart(CWolfMap *map, const char *path, const int spearMission)
{
	CWReadTask *task = calloc(1, sizeof *task);
	memset(map, 0, sizeof *map);
	if (task)
	{
		task->Map = map;
		task->Directory = malloc(strlen(path) + 1);
		if (!task->Directory)
		{
			free(task);
			return NULL;
		}
		strcpy(task->Directory, path);
		task->Extension = task->Alternate = "WL1";
		map->type = CWGetType(path, &task->Extension, &task->Alternate, spearMission);
		if (map->type == CWMAPTYPE_UNKNOWN)
		{
			task->Phase = CW_READ_FAILED;
		}
	}
	return task;
}

static int ReadLevelFile(CWReadTask *task, const char *path);
static int CWReadFile(CWReadTask *task, const char *file, const char *extension)
{
	char path[PATH_MAX];
	if (!BuildWolfPath(path, sizeof path, task->Directory, file, extension))
	{
		return -1;
	}
	CWolfMap *map = task->Map;
	switch (task->Phase)
	{
	case CW_READ_MAP_HEADER:
		return LoadMapHead(map, path);
	case CW_READ_MAP_FILE:
		return ReadLevelFile(task, path);
	case CW_READ_AUDIO_HEADER:
		return CWAudioLoadHead(&map->audio.head, path);
	case CW_READ_AUDIO:
		return CWAudioLoadAudioT(&map->audio, map->type, path);
	case CW_READ_SWAP:
		return CWVSwapLoad(&map->vswap, path);
	default:
		return -1;
	}
}

static int CWReadWithAlternate(CWReadTask *task, const char *file)
{
	int result = CWReadFile(task, file, task->Extension);
	if (result != 0 && strcmp(task->Extension, task->Alternate) != 0)
	{
		result = CWReadFile(task, file, task->Alternate);
		if (task->Phase == CW_READ_MAP_FILE)
		{
			task->RepeatingMapFile = true;
		}
	}
	return result;
}

static void CWReadN3D(CWReadTask *task)
{
	CWolfMap *map = task->Map;
	char path[PATH_MAX];
	if (!BuildWolfPath(path, sizeof path, task->Directory, "noah3d", "wad") ||
		CWAudioN3DLoadAudioWAD(&map->audio, path) != 0)
	{
		task->ResourceFailed = true;
	}
	if (BuildWolfPath(path, sizeof path, task->Directory, "noah3d", "pk3"))
	{
		char *language = CWN3DLoadLanguageEnu(path);
		for (int i = 0; i < map->nLevels; i++)
		{
			map->levels[i].description = CWLevelN3DLoadDescription(language, i);
		}
		CWN3DLoadQuizzes(map, language);
		free(language);
	}
}

static const char *WolfLevelFile(const CWolfMap *map)
{
	return map->type == CWMAPTYPE_BS1 || map->type == CWMAPTYPE_BS6 ?
		"MAPTEMP" : "GAMEMAPS";
}

LoadStepResult CWReadStep(CWReadTask *task)
{
	if (!task)
	{
		return LOAD_STEP_FAILED;
	}
	CWolfMap *map = task->Map;
	switch (task->Phase)
	{
	case CW_READ_MAP_HEADER:
		task->Phase = CWReadWithAlternate(task, "MAPHEAD") == 0 ?
			CW_READ_MAP_FILE : CW_READ_FAILED;
		break;
	case CW_READ_MAP_FILE:
		task->Phase = CWReadWithAlternate(task, WolfLevelFile(map)) == 0 ?
			CW_READ_LEVELS : CW_READ_FAILED;
		break;
	case CW_READ_LEVELS:
	{
		const int n = task->NextLevel;
		if (LoadLevel(map, &map->levels[n], task->MapData,
				task->MapDataSize, map->mapHead.ptr[n]) != 0)
		{
			LevelsFree(map);
			free(task->MapData);
			task->MapData = NULL;
			task->Phase = CW_READ_FAILED;
			if (!task->RepeatingMapFile &&
				strcmp(task->Extension, task->Alternate) != 0)
			{
				task->Phase = CW_READ_MAP_FILE;
				if (CWReadFile(task, WolfLevelFile(map), task->Alternate) == 0)
				{
					task->Phase = CW_READ_LEVELS;
				}
				else
				{
					task->Phase = CW_READ_FAILED;
				}
				task->RepeatingMapFile = true;
			}
			break;
		}
		if (++task->NextLevel == map->nLevels)
		{
			free(task->MapData);
			task->MapData = NULL;
			task->Phase = CW_READ_AUDIO_HEADER;
		}
		break;
	}
	case CW_READ_AUDIO_HEADER:
		task->ResourceFailed |= CWReadWithAlternate(task, "AUDIOHED") != 0;
		task->Phase = CW_READ_AUDIO;
		break;
	case CW_READ_AUDIO:
		task->ResourceFailed |= CWReadWithAlternate(task, "AUDIOT") != 0;
		task->Phase = CW_READ_SWAP;
		break;
	case CW_READ_SWAP:
		task->ResourceFailed |= CWReadWithAlternate(task, "VSWAP") != 0;
		task->Phase = map->type == CWMAPTYPE_N3D ? CW_READ_N3D : CW_READ_COMPLETE;
		break;
	case CW_READ_N3D:
		CWReadN3D(task);
		task->Phase = CW_READ_COMPLETE;
		break;
	case CW_READ_COMPLETE:
		return task->ResourceFailed ? LOAD_STEP_FAILED : LOAD_STEP_READY;
	case CW_READ_FAILED:
		return LOAD_STEP_FAILED;
	}
	return LOAD_STEP_PENDING;
}

void CWReadEnd(CWReadTask *task)
{
	if (task)
	{
		free(task->Directory);
		free(task->MapData);
		free(task);
	}
}

int CWLoad(CWolfMap *map, const char *path, const int spearMission)
{
	CWReadTask *task = CWReadStart(map, path, spearMission);
	LoadStepResult result;
	do
	{
		result = CWReadStep(task);
	} while (result == LOAD_STEP_PENDING);
	CWReadEnd(task);
	return result == LOAD_STEP_READY ? 0 : -1;
}
static int LoadMapHead(CWolfMap *map, const char *path)
{
	int err = 0;
	CWMapHead loaded;
	memset(&loaded, 0, sizeof loaded);
	FILE *f = fopen(path, "rb");
	if (!f)
	{
		err = -1;
		fprintf(stderr, "Failed to read %s\n", path);
		goto bail;
	}
	// Read as many maps as we can; some versions of the game (SOD MP) truncate
	// the headers
	const size_t count = fread(&loaded, 1, sizeof loaded, f);
	if (count < sizeof loaded.magic ||
		(count - sizeof loaded.magic) % sizeof *loaded.ptr != 0 ||
		ferror(f))
	{
		err = -1;
		goto bail;
	}
	loaded.magic = SDL_SwapLE16(loaded.magic);
	if (loaded.magic != MAGIC)
	{
		err = -1;
		fprintf(stderr, "Unexpected magic value: %x\n", loaded.magic);
		goto bail;
	}
	for (int i = 0; i < CW_LEVELS; i++)
	{
		loaded.ptr[i] = (int32_t)SDL_SwapLE32((uint32_t)loaded.ptr[i]);
	}
	map->mapHead = loaded;

bail:
	if (f)
	{
		fclose(f);
	}
	return err;
}

static int ReadLevelFile(CWReadTask *task, const char *path)
{
	CWolfMap *map = task->Map;
	int err = 0;
	unsigned char *buf = NULL;
	CWLevel *levels = NULL;
	int count = 0;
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
	if (fsize <= 0 || fseek(f, 0, SEEK_SET) != 0)
	{
		err = -1;
		goto bail;
	}
	buf = malloc(fsize);
	if (!buf || fread(buf, 1, fsize, f) != (size_t)fsize)
	{
		err = -1;
		fprintf(stderr, "Failed to read file\n");
		goto bail;
	}

	while (count < CW_LEVELS && map->mapHead.ptr[count] > 0)
	{
		count++;
	}
	if (count == 0)
	{
		err = -1;
		goto bail;
	}
	levels = calloc(count, sizeof *levels);
	if (!levels)
	{
		err = -1;
		goto bail;
	}
	map->levels = levels;
	map->nLevels = count;
	task->MapData = buf;
	task->MapDataSize = (size_t)fsize;
	task->NextLevel = 0;
	buf = NULL;

bail:
	if (f)
	{
		fclose(f);
	}
	free(buf);
	return err;
}
static int LoadPlane(
	CWPlane *plane, const unsigned char *data, size_t compressedLen,
	size_t cellCount, bool hasFinalLength);
// https://moddingwiki.shikadi.net/wiki/GameMaps_Format#Level_headers
static int LoadLevel(
	const CWolfMap *map, CWLevel *level, const unsigned char *data,
	const size_t dataSize, const size_t off)
{
	if (off > dataSize || sizeof level->header > dataSize - off)
	{
		return -1;
	}
	memcpy(&level->header, data + off, sizeof(level->header));
	level->header.width = SDL_SwapLE16(level->header.width);
	level->header.height = SDL_SwapLE16(level->header.height);
	if (level->header.width == 0 || level->header.height == 0 ||
		level->header.width > UINT16_MAX / sizeof(uint16_t) / level->header.height)
	{
		return -1;
	}
	const size_t cellCount = (size_t)level->header.width * level->header.height;
	const bool hasFinalLength =
		map->type != CWMAPTYPE_BS6 && map->type != CWMAPTYPE_BS1;
	const uint32_t offsets[] = {
		SDL_SwapLE32(level->header.offPlane0), SDL_SwapLE32(level->header.offPlane1),
		SDL_SwapLE32(level->header.offPlane2)};
	const uint16_t lengths[] = {
		SDL_SwapLE16(level->header.lenPlane0), SDL_SwapLE16(level->header.lenPlane1),
		SDL_SwapLE16(level->header.lenPlane2)};
	for (int i = 0; i < NUM_PLANES; i++)
	{
		const size_t poff = offsets[i];
		const size_t plen = lengths[i];
		if (plen == 0)
		{
			continue;
		}
		if (poff == 0 || poff > dataSize || plen > dataSize - poff ||
			LoadPlane(&level->planes[i], data + poff, plen, cellCount, hasFinalLength) != 0)
		{
			return -1;
		}
	}

	// Check if level has any player spawns
	level->hasPlayerSpawn = false;
	for (int y = 0; y < level->header.height && !level->hasPlayerSpawn; y++)
	{
		for (int x = 0; x < level->header.width && !level->hasPlayerSpawn; x++)
		{
			const uint16_t ch = CWLevelGetCh(level, 1, x, y);
			const CWEntity entity = CWChToEntity(ch);
			if (entity == CWENT_PLAYER_SPAWN_N ||
				entity == CWENT_PLAYER_SPAWN_E ||
				entity == CWENT_PLAYER_SPAWN_S ||
				entity == CWENT_PLAYER_SPAWN_W)
			{
				level->hasPlayerSpawn = true;
			}
		}
	}

	return 0;
}
static int LoadPlane(
	CWPlane *plane, const unsigned char *data, const size_t compressedLen,
	const size_t cellCount, const bool hasFinalLength)
{
	if (compressedLen < 2)
	{
		return -1;
	}
	const size_t intermediateLen = (uint16_t)(data[0] | (data[1] << 8));
	if (intermediateLen < 2)
	{
		return -1;
	}
	unsigned char *intermediate = malloc(intermediateLen);
	plane->plane = malloc(cellCount * sizeof *plane->plane);
	const bool success = intermediate && plane->plane &&
		ExpandCarmack(data, compressedLen, intermediate, intermediateLen) &&
		ExpandRLEW(intermediate, intermediateLen, plane->plane, cellCount,
			MAGIC, hasFinalLength);
	free(intermediate);
	if (!success)
	{
		free(plane->plane);
		plane->plane = NULL;
		return -1;
	}
	plane->len = (int)(cellCount * sizeof *plane->plane);
	return 0;
}

bool CWHasFallbackResources(const CWolfMap *fallback, const CWMapType type)
{
	return fallback && fallback->type == type && fallback->audio.data &&
		fallback->audio.head.offsets && fallback->vswap.data &&
		!fallback->audio.wad;
}

bool CWUseFallbackResources(CWolfMap *map, const CWolfMap *fallback)
{
	if (map->nLevels == 0 || !CWHasFallbackResources(fallback, map->type))
	{
		return false;
	}
	CWAudio audio = {0};
	CWVSwap vswap = {0};
	if (!map->audio.data || !map->audio.head.offsets)
	{
		audio = fallback->audio;
		const size_t headSize = audio.head.nOffsets * sizeof *audio.head.offsets;
		audio.head.offsets = malloc(headSize);
		audio.data = malloc(audio.dataLen);
		if (!audio.head.offsets || !audio.data)
		{
			goto fail;
		}
		memcpy(audio.head.offsets, fallback->audio.head.offsets, headSize);
		memcpy(audio.data, fallback->audio.data, audio.dataLen);
	}
	if (!map->vswap.data)
	{
		vswap = fallback->vswap;
		const size_t soundsSize = vswap.nSounds * sizeof *vswap.sounds;
		vswap.data = malloc(vswap.dataLen);
		vswap.sounds = soundsSize ? malloc(soundsSize) : NULL;
		if (!vswap.data || (soundsSize && !vswap.sounds))
		{
			goto fail;
		}
		memcpy(vswap.data, fallback->vswap.data, vswap.dataLen);
		if (soundsSize) memcpy(vswap.sounds, fallback->vswap.sounds, soundsSize);
	}
	if (audio.data)
	{
		CWAudioFree(&map->audio);
		map->audio = audio;
	}
	if (vswap.data)
	{
		CWVSwapFree(&map->vswap);
		map->vswap = vswap;
	}
	return true;

fail:
	CWAudioFree(&audio);
	CWVSwapFree(&vswap);
	return false;
}

void CWFree(CWolfMap *map)
{
	if (map == NULL)
	{
		return;
	}
	LevelsFree(map);
	CWAudioFree(&map->audio);
	CWVSwapFree(&map->vswap);
	for (int i = 0; i < map->nQuizzes; i++)
	{
		CWN3DQuizFree(&map->quizzes[i]);
	}
	free(map->quizzes);
	memset(map, 0, sizeof *map);
}
static void LevelsFree(CWolfMap *map)
{
	for (int i = 0; i < map->nLevels; i++)
	{
		LevelFree(&map->levels[i]);
	}
	free(map->levels);
	map->levels = NULL;
	map->nLevels = 0;
}
static void LevelFree(CWLevel *level)
{
	for (int i = 0; i < NUM_PLANES; i++)
	{
		free(level->planes[i].plane);
	}
	free(level->description);
}

void CWN3DLoadQuizzes(CWolfMap *map, const char *languageBuf)
{
	// May be reloading quizzes
	for (int i = 0; i < map->nQuizzes; i++)
	{
		CWN3DQuizFree(&map->quizzes[i]);
	}
	free(map->quizzes);
	map->quizzes = NULL;
	map->nQuizzes = 0;
	for (int q = 1;; q++)
	{
		char *question = CWLevelN3DLoadQuizQuestion(languageBuf, q);
		if (question == NULL)
		{
			break;
		}
		map->nQuizzes++;
		map->quizzes =
			realloc(map->quizzes, map->nQuizzes * sizeof(CWN3DQuiz));
		CWN3DQuiz *quiz = &map->quizzes[map->nQuizzes - 1];
		memset(quiz, 0, sizeof *quiz);
		quiz->question = question;
		for (char a = 'A';; a++)
		{
			bool correct = false;
			char *answer =
				CWLevelN3DLoadQuizAnswer(languageBuf, q, a, &correct);
			if (answer == NULL)
			{
				break;
			}
			quiz->nAnswers++;
			quiz->answers =
				realloc(quiz->answers, quiz->nAnswers * sizeof(char *));
			quiz->answers[quiz->nAnswers - 1] = answer;
			if (correct)
			{
				quiz->correctIdx = quiz->nAnswers - 1;
			}
		}
	}
}

int CWGetAudioSampleRate(const CWolfMap *map)
{
	switch (map->type)
	{
	case CWMAPTYPE_N3D:
		return 11025;
	default:
		return 7042;
	}
}

// http://gaarabis.free.fr/_sites/specs/wlspec_index.html

uint16_t CWLevelGetCh(
	const CWLevel *level, const int planeIndex, const int x, const int y)
{
	if ((unsigned int)planeIndex >= NUM_PLANES || (unsigned int)x >= level->header.width ||
		(unsigned int)y >= level->header.height)
	{
		return 0;
	}
	const CWPlane *plane = &level->planes[planeIndex];
	return plane->plane ? plane->plane[(size_t)y * level->header.width + x] : 0;
}

static const CWTile tileMap[] = {
	// 0-63
	CWTILE_WALL,
	CWTILE_WALL,
	CWTILE_WALL,
	CWTILE_WALL,
	CWTILE_WALL,
	CWTILE_WALL,
	CWTILE_WALL,
	CWTILE_WALL,
	CWTILE_WALL,
	CWTILE_WALL,
	CWTILE_WALL,
	CWTILE_WALL,
	CWTILE_WALL,
	CWTILE_WALL,
	CWTILE_WALL,
	CWTILE_WALL,
	CWTILE_WALL,
	CWTILE_WALL,
	CWTILE_WALL,
	CWTILE_WALL,
	CWTILE_WALL,
	CWTILE_WALL,
	CWTILE_WALL,
	CWTILE_WALL,
	CWTILE_WALL,
	CWTILE_WALL,
	CWTILE_WALL,
	CWTILE_WALL,
	CWTILE_WALL,
	CWTILE_WALL,
	CWTILE_WALL,
	CWTILE_WALL,
	CWTILE_WALL,
	CWTILE_WALL,
	CWTILE_WALL,
	CWTILE_WALL,
	CWTILE_WALL,
	CWTILE_WALL,
	CWTILE_WALL,
	CWTILE_WALL,
	CWTILE_WALL,
	CWTILE_WALL,
	CWTILE_WALL,
	CWTILE_WALL,
	CWTILE_WALL,
	CWTILE_WALL,
	CWTILE_WALL,
	CWTILE_WALL,
	CWTILE_WALL,
	CWTILE_WALL,
	CWTILE_WALL,
	CWTILE_WALL,
	CWTILE_WALL,
	CWTILE_WALL,
	CWTILE_WALL,
	CWTILE_WALL,
	CWTILE_WALL,
	CWTILE_WALL,
	CWTILE_WALL,
	CWTILE_WALL,
	CWTILE_WALL,
	CWTILE_WALL,
	CWTILE_WALL,
	CWTILE_WALL,
	// 64-79
	CWTILE_UNKNOWN,
	CWTILE_UNKNOWN,
	CWTILE_UNKNOWN,
	CWTILE_UNKNOWN,
	CWTILE_UNKNOWN,
	CWTILE_UNKNOWN,
	CWTILE_UNKNOWN,
	CWTILE_UNKNOWN,
	CWTILE_UNKNOWN,
	CWTILE_UNKNOWN,
	CWTILE_UNKNOWN,
	CWTILE_UNKNOWN,
	CWTILE_UNKNOWN,
	CWTILE_UNKNOWN,
	CWTILE_UNKNOWN,
	CWTILE_UNKNOWN,
	// 80
	CWTILE_UNKNOWN,
	CWTILE_UNKNOWN,
	CWTILE_UNKNOWN,
	CWTILE_UNKNOWN,
	CWTILE_UNKNOWN,
	CWTILE_AREA,
	CWTILE_UNKNOWN,
	CWTILE_UNKNOWN,
	CWTILE_UNKNOWN,
	CWTILE_BACKGROUND,
	// 90
	CWTILE_DOOR_V,
	CWTILE_DOOR_H,
	CWTILE_DOOR_GOLD_V,
	CWTILE_DOOR_GOLD_H,
	CWTILE_DOOR_SILVER_V,
	CWTILE_DOOR_SILVER_H,
	// 96-99
	CWTILE_DOOR_V, // Doors to stairs
	CWTILE_DOOR_H,
	CWTILE_UNKNOWN,
	CWTILE_UNKNOWN,
	// 100
	CWTILE_ELEVATOR_V,
	CWTILE_ELEVATOR_H,
	// 102-105
	CWTILE_UNKNOWN,
	CWTILE_UNKNOWN,
	CWTILE_UNKNOWN,
	CWTILE_UNKNOWN,
	// 106-143
	CWTILE_AREA,
	CWTILE_SECRET_EXIT,
	CWTILE_AREA,
	CWTILE_AREA,
	CWTILE_AREA,
	CWTILE_AREA,
	CWTILE_AREA,
	CWTILE_AREA,
	CWTILE_AREA,
	CWTILE_AREA,
	CWTILE_AREA,
	CWTILE_AREA,
	CWTILE_AREA,
	CWTILE_AREA,
	CWTILE_AREA,
	CWTILE_AREA,
	CWTILE_AREA,
	CWTILE_AREA,
	CWTILE_AREA,
	CWTILE_AREA,
	CWTILE_AREA,
	CWTILE_AREA,
	CWTILE_AREA,
	CWTILE_AREA,
	CWTILE_AREA,
	CWTILE_AREA,
	CWTILE_AREA,
	CWTILE_AREA,
	CWTILE_AREA,
	CWTILE_AREA,
	CWTILE_AREA,
	CWTILE_AREA,
	CWTILE_AREA,
	CWTILE_AREA,
	CWTILE_AREA,
	CWTILE_AREA,
	CWTILE_AREA,
	CWTILE_AREA,
};

CWTile CWChToTile(const uint16_t ch)
{
	if (ch < sizeof tileMap / sizeof tileMap[0])
	{
		return tileMap[ch];
	}
	return CWTILE_UNKNOWN;
}

static const CWWall wallMap[] = {
	CWWALL_UNKNOWN,
	CWWALL_GREY_BRICK_1,
	CWWALL_GREY_BRICK_2,
	CWWALL_GREY_BRICK_FLAG,
	CWWALL_GREY_BRICK_HITLER,
	CWWALL_CELL,
	CWWALL_GREY_BRICK_EAGLE,
	CWWALL_CELL_SKELETON,
	CWWALL_BLUE_BRICK_1,
	CWWALL_BLUE_BRICK_2,
	// 10
	CWWALL_WOOD_EAGLE,
	CWWALL_WOOD_HITLER,
	CWWALL_WOOD,
	CWWALL_ENTRANCE,
	CWWALL_STEEL_SIGN,
	CWWALL_STEEL,
	CWWALL_LANDSCAPE,
	CWWALL_RED_BRICK,
	CWWALL_RED_BRICK_SWASTIKA,
	CWWALL_PURPLE,
	// 20
	CWWALL_RED_BRICK_FLAG,
	CWWALL_ELEVATOR,
	CWWALL_DEAD_ELEVATOR,
	CWWALL_WOOD_IRON_CROSS,
	CWWALL_DIRTY_BRICK_1,
	CWWALL_PURPLE_BLOOD,
	CWWALL_DIRTY_BRICK_2,
	CWWALL_GREY_BRICK_3,
	CWWALL_GREY_BRICK_SIGN,
	CWWALL_BROWN_WEAVE,
	// 30
	CWWALL_BROWN_WEAVE_BLOOD_2,
	CWWALL_BROWN_WEAVE_BLOOD_3,
	CWWALL_BROWN_WEAVE_BLOOD_1,
	CWWALL_STAINED_GLASS,
	CWWALL_BLUE_WALL_SKULL,
	CWWALL_GREY_WALL_1,
	CWWALL_BLUE_WALL_SWASTIKA,
	CWWALL_GREY_WALL_VENT,
	CWWALL_MULTICOLOR_BRICK,
	CWWALL_GREY_WALL_2,
	// 40
	CWWALL_BLUE_WALL,
	CWWALL_BLUE_BRICK_SIGN,
	CWWALL_BROWN_MARBLE_1,
	CWWALL_GREY_WALL_MAP,
	CWWALL_BROWN_STONE_1,
	CWWALL_BROWN_STONE_2,
	CWWALL_BROWN_MARBLE_2,
	CWWALL_BROWN_MARBLE_FLAG,
	CWWALL_WOOD_PANEL,
	CWWALL_GREY_WALL_HITLER,
	// 50
	CWWALL_STONE_WALL_1,
	CWWALL_STONE_WALL_2,
	CWWALL_STONE_WALL_FLAG,
	CWWALL_STONE_WALL_WREATH,
	CWWALL_GREY_CONCRETE_LIGHT,
	CWWALL_GREY_CONCRETE_DARK,
	CWWALL_BLOOD_WALL,
	CWWALL_CONCRETE,
	CWWALL_RAMPART_STONE_1,
	CWWALL_RAMPART_STONE_2,
	// 60
	CWWALL_ELEVATOR_WALL,
	CWWALL_WHITE_PANEL,
	CWWALL_BROWN_CONCRETE,
	CWWALL_PURPLE_BRICK,
	CWWALL_UNKNOWN,
	CWWALL_UNKNOWN,
	CWWALL_UNKNOWN,
	CWWALL_UNKNOWN,
	CWWALL_UNKNOWN,
	CWWALL_UNKNOWN,
};

CWWall CWChToWall(const uint16_t ch)
{
	if (ch < sizeof wallMap / sizeof wallMap[0])
	{
		return wallMap[ch];
	}
	return CWWALL_UNKNOWN;
}

static const CWEntity entityMap[] = {
	CWENT_NONE,
	CWENT_UNKNOWN,
	CWENT_UNKNOWN,
	CWENT_UNKNOWN,
	CWENT_UNKNOWN,
	CWENT_UNKNOWN,
	CWENT_UNKNOWN,
	CWENT_UNKNOWN,
	CWENT_UNKNOWN,
	CWENT_UNKNOWN,
	CWENT_UNKNOWN,
	CWENT_UNKNOWN,
	CWENT_UNKNOWN,
	CWENT_UNKNOWN,
	CWENT_UNKNOWN,
	CWENT_UNKNOWN,
	CWENT_UNKNOWN,
	CWENT_UNKNOWN,
	CWENT_UNKNOWN,
	CWENT_PLAYER_SPAWN_N,
	// 20
	CWENT_PLAYER_SPAWN_E,
	CWENT_PLAYER_SPAWN_S,
	CWENT_PLAYER_SPAWN_W,
	CWENT_WATER,
	CWENT_OIL_DRUM,
	CWENT_TABLE_WITH_CHAIRS,
	CWENT_FLOOR_LAMP,
	CWENT_CHANDELIER,
	CWENT_HANGING_SKELETON,
	CWENT_DOG_FOOD,
	// 30
	CWENT_WHITE_COLUMN,
	CWENT_GREEN_PLANT,
	CWENT_SKELETON,
	CWENT_SINK_SKULLS_ON_STICK,
	CWENT_BROWN_PLANT,
	CWENT_VASE,
	CWENT_TABLE,
	CWENT_CEILING_LIGHT_GREEN,
	CWENT_UTENSILS_BROWN_CAGE_BLOODY_BONES,
	CWENT_ARMOR,
	// 40
	CWENT_CAGE,
	CWENT_CAGE_SKELETON,
	CWENT_BONES1,
	CWENT_KEY_GOLD,
	CWENT_KEY_SILVER,
	CWENT_BED_CAGE_SKULLS,
	CWENT_BASKET,
	CWENT_FOOD,
	CWENT_MEDKIT,
	CWENT_AMMO,
	// 50
	CWENT_MACHINE_GUN,
	CWENT_CHAIN_GUN,
	CWENT_CROSS,
	CWENT_CHALICE,
	CWENT_CHEST,
	CWENT_CROWN,
	CWENT_LIFE,
	CWENT_BONES_BLOOD,
	CWENT_BARREL,
	CWENT_WELL_WATER,
	// 60
	CWENT_WELL,
	CWENT_POOL_OF_BLOOD,
	CWENT_FLAG,
	CWENT_CEILING_LIGHT_RED_AARDWOLF,
	CWENT_BONES2,
	CWENT_BONES3,
	CWENT_BONES4,
	CWENT_UTENSILS_BLUE_COW_SKULL,
	CWENT_STOVE_WELL_BLOOD,
	CWENT_RACK_ANGEL_STATUE,
	// 70
	CWENT_VINES,
	CWENT_BROWN_COLUMN,
	CWENT_AMMO_BOX,
	CWENT_TRUCK_REAR,
	CWENT_SPEAR,
	CWENT_UNKNOWN,
	CWENT_UNKNOWN,
	CWENT_UNKNOWN,
	CWENT_UNKNOWN,
	CWENT_UNKNOWN,
	// 80
	CWENT_UNKNOWN,
	CWENT_UNKNOWN,
	CWENT_UNKNOWN,
	CWENT_UNKNOWN,
	CWENT_UNKNOWN,
	CWENT_UNKNOWN,
	CWENT_UNKNOWN,
	CWENT_UNKNOWN,
	CWENT_UNKNOWN,
	CWENT_UNKNOWN,
	// 90
	CWENT_TURN_E,
	CWENT_TURN_NE,
	CWENT_TURN_N,
	CWENT_TURN_NW,
	CWENT_TURN_W,
	CWENT_TURN_SW,
	CWENT_TURN_S,
	CWENT_TURN_SE,
	CWENT_PUSHWALL,
	CWENT_ENDGAME,
	// 100
	CWENT_NEXT_LEVEL,
	CWENT_SECRET_LEVEL,
	CWENT_UNKNOWN,
	CWENT_UNKNOWN,
	CWENT_UNKNOWN,
	CWENT_UNKNOWN,
	CWENT_GHOST,
	CWENT_ANGEL,
	CWENT_GUARD_E,
	CWENT_GUARD_N,
	// 110
	CWENT_GUARD_W,
	CWENT_GUARD_S,
	CWENT_GUARD_MOVING_E,
	CWENT_GUARD_MOVING_N,
	CWENT_GUARD_MOVING_W,
	CWENT_GUARD_MOVING_S,
	CWENT_OFFICER_E,
	CWENT_OFFICER_N,
	CWENT_OFFICER_W,
	CWENT_OFFICER_S,
	// 120
	CWENT_OFFICER_MOVING_E,
	CWENT_OFFICER_MOVING_N,
	CWENT_OFFICER_MOVING_W,
	CWENT_OFFICER_MOVING_S,
	CWENT_DEAD_GUARD,
	CWENT_TRANS,
	CWENT_SS_E,
	CWENT_SS_N,
	CWENT_SS_W,
	CWENT_SS_S,
	// 130
	CWENT_SS_MOVING_E,
	CWENT_SS_MOVING_N,
	CWENT_SS_MOVING_W,
	CWENT_SS_MOVING_S,
	CWENT_KERRY_KANGAROO,
	CWENT_ERNIE_ELEPHANT,
	CWENT_UNKNOWN,
	CWENT_UNKNOWN,
	CWENT_DOG_E,
	CWENT_DOG_N,
	// 140
	CWENT_DOG_W,
	CWENT_DOG_S,
	CWENT_UBER_MUTANT,
	CWENT_BARNACLE_WILHELM,
	CWENT_GUARD_E,
	CWENT_GUARD_N,
	CWENT_GUARD_W,
	CWENT_GUARD_S,
	CWENT_GUARD_MOVING_E,
	CWENT_GUARD_MOVING_N,
	// 150
	CWENT_GUARD_MOVING_W,
	CWENT_GUARD_MOVING_S,
	CWENT_OFFICER_E,
	CWENT_OFFICER_N,
	CWENT_OFFICER_W,
	CWENT_OFFICER_S,
	CWENT_OFFICER_MOVING_E,
	CWENT_OFFICER_MOVING_N,
	CWENT_OFFICER_MOVING_W,
	CWENT_OFFICER_MOVING_S,
	// 160
	CWENT_ROBED_HITLER,
	CWENT_DEATH_KNIGHT,
	CWENT_SS_E,
	CWENT_SS_N,
	CWENT_SS_W,
	CWENT_SS_S,
	CWENT_SS_MOVING_E,
	CWENT_SS_MOVING_N,
	CWENT_SS_MOVING_W,
	CWENT_SS_MOVING_S,
	// 170
	CWENT_UNKNOWN,
	CWENT_UNKNOWN,
	CWENT_UNKNOWN,
	CWENT_UNKNOWN,
	CWENT_DOG_E,
	CWENT_DOG_N,
	CWENT_DOG_W,
	CWENT_DOG_S,
	CWENT_HITLER,
	CWENT_FETTGESICHT,
	// 180
	CWENT_GUARD_E,
	CWENT_GUARD_N,
	CWENT_GUARD_W,
	CWENT_GUARD_S,
	CWENT_GUARD_MOVING_E,
	CWENT_GUARD_MOVING_N,
	CWENT_GUARD_MOVING_W,
	CWENT_GUARD_MOVING_S,
	CWENT_OFFICER_E,
	CWENT_OFFICER_N,
	// 190
	CWENT_OFFICER_W,
	CWENT_OFFICER_S,
	CWENT_OFFICER_MOVING_E,
	CWENT_OFFICER_MOVING_N,
	CWENT_OFFICER_MOVING_W,
	CWENT_OFFICER_MOVING_S,
	CWENT_SCHABBS,
	CWENT_GRETEL,
	CWENT_SS_E,
	CWENT_SS_N,
	// 200
	CWENT_SS_W,
	CWENT_SS_S,
	CWENT_SS_MOVING_E,
	CWENT_SS_MOVING_N,
	CWENT_SS_MOVING_W,
	CWENT_SS_MOVING_S,
	CWENT_UNKNOWN,
	CWENT_UNKNOWN,
	CWENT_UNKNOWN,
	CWENT_UNKNOWN,
	// 210
	CWENT_DOG_E,
	CWENT_DOG_N,
	CWENT_DOG_W,
	CWENT_DOG_S,
	CWENT_HANS,
	CWENT_OTTO,
	CWENT_MUTANT_E,
	CWENT_MUTANT_N,
	CWENT_MUTANT_W,
	CWENT_MUTANT_S,
	// 220
	CWENT_MUTANT_MOVING_E,
	CWENT_MUTANT_MOVING_N,
	CWENT_MUTANT_MOVING_W,
	CWENT_MUTANT_MOVING_S,
	CWENT_PACMAN_GHOST_RED,
	CWENT_PACMAN_GHOST_YELLOW,
	CWENT_PACMAN_GHOST_ROSE,
	CWENT_PACMAN_GHOST_BLUE,
	CWENT_UNKNOWN,
	CWENT_UNKNOWN,
	// 230
	CWENT_UNKNOWN,
	CWENT_UNKNOWN,
	CWENT_UNKNOWN,
	CWENT_UNKNOWN,
	CWENT_MUTANT_E,
	CWENT_MUTANT_N,
	CWENT_MUTANT_W,
	CWENT_MUTANT_S,
	CWENT_MUTANT_MOVING_E,
	CWENT_MUTANT_MOVING_N,
	// 240
	CWENT_MUTANT_MOVING_W,
	CWENT_MUTANT_MOVING_S,
	CWENT_UNKNOWN,
	CWENT_UNKNOWN,
	CWENT_UNKNOWN,
	CWENT_UNKNOWN,
	CWENT_UNKNOWN,
	CWENT_UNKNOWN,
	CWENT_UNKNOWN,
	CWENT_UNKNOWN,
	// 250
	CWENT_UNKNOWN,
	CWENT_UNKNOWN,
	CWENT_MUTANT_E,
	CWENT_MUTANT_N,
	CWENT_MUTANT_W,
	CWENT_MUTANT_S,
	CWENT_MUTANT_MOVING_E,
	CWENT_MUTANT_MOVING_N,
	CWENT_MUTANT_MOVING_W,
	CWENT_MUTANT_MOVING_S,
};

CWEntity CWChToEntity(const uint16_t ch)
{
	if (ch < sizeof entityMap / sizeof entityMap[0])
	{
		return entityMap[ch];
	}
	return CWENT_UNKNOWN;
}
