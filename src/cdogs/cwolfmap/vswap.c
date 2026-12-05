#include "vswap.h"

#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <SDL_endian.h>

// https://web.archive.org/web/20201206195550/http://gaarabis.free.fr/_sites/specs/wlspec_index.html

static uint16_t ReadChunkLength(const char *lengths, const int index)
{
	uint16_t length;
	memcpy(&length, lengths + index * sizeof length, sizeof length);
	return SDL_SwapLE16(length);
}

int CWVSwapLoad(CWVSwap *vswap, const char *path)
{
	int err = -1;
	CWVSwap loaded;
	memset(&loaded, 0, sizeof loaded);
	FILE *f = fopen(path, "rb");
	if (!f)
	{
		fprintf(stderr, "Failed to read %s\n", path);
		goto bail;
	}

	if (fseek(f, 0, SEEK_END) != 0)
	{
		goto bail;
	}
	const long fsize = ftell(f);
	if (fsize < (long)sizeof loaded.head || fseek(f, 0, SEEK_SET) != 0)
	{
		goto bail;
	}
	loaded.dataLen = fsize;
	loaded.data = malloc(loaded.dataLen);
	if (!loaded.data || fread(loaded.data, 1, loaded.dataLen, f) != loaded.dataLen)
	{
		fprintf(stderr, "Failed to read chunk data\n");
		goto bail;
	}
	memcpy(&loaded.head, loaded.data, sizeof loaded.head);
	loaded.head.chunkCount = SDL_SwapLE16(loaded.head.chunkCount);
	loaded.head.firstSprite = SDL_SwapLE16(loaded.head.firstSprite);
	loaded.head.firstSound = SDL_SwapLE16(loaded.head.firstSound);
	const size_t tableLen =
		(size_t)loaded.head.chunkCount * (sizeof(uint32_t) + sizeof(uint16_t));
	if (tableLen > loaded.dataLen - sizeof loaded.head ||
		loaded.head.firstSound > loaded.head.chunkCount ||
		loaded.head.firstSprite > loaded.head.firstSound)
	{
		goto bail;
	}
	const char *offsets = loaded.data + sizeof loaded.head;
	const char *lengths = offsets + loaded.head.chunkCount * sizeof(uint32_t);

	// 마지막 청크는 음원 데이터가 아닌 디렉터리다.
	const int lastSound = loaded.head.chunkCount - 1;
	enum { SOUND_PAGE_BYTES = 4096 };
	for (int i = loaded.head.firstSound; i < lastSound; i++)
	{
		if (ReadChunkLength(lengths, i) != SOUND_PAGE_BYTES || i + 1 == lastSound)
		{
			loaded.nSounds++;
		}
	}
	if (loaded.nSounds > 0)
	{
		loaded.sounds = calloc(loaded.nSounds, sizeof *loaded.sounds);
		if (!loaded.sounds)
		{
			goto bail;
		}
	}
	for (int i = loaded.head.firstSound, sound = 0; i < lastSound; i++, sound++)
	{
		uint32_t offset;
		memcpy(&offset, offsets + i * sizeof offset, sizeof offset);
		loaded.sounds[sound].off = SDL_SwapLE32(offset);
		uint16_t size = ReadChunkLength(lengths, i);
		loaded.sounds[sound].len = size;
		while (size == SOUND_PAGE_BYTES && i + 1 < lastSound)
		{
			size = ReadChunkLength(lengths, ++i);
			loaded.sounds[sound].len += size;
		}
	}
	CWVSwapFree(vswap);
	*vswap = loaded;
	err = 0;

bail:
	if (err != 0)
	{
		CWVSwapFree(&loaded);
	}
	if (f)
	{
		fclose(f);
	}
	return err;
}

void CWVSwapFree(CWVSwap *vswap)
{
	free(vswap->data);
	free(vswap->sounds);
	memset(vswap, 0, sizeof *vswap);
}

int CWVSwapGetNumSounds(const CWVSwap *vswap)
{
	return vswap->nSounds;
}
int CWVSwapGetSound(
	const CWVSwap *vswap, const int i, const char **data, size_t *len)
{
	if (i < 0 || i >= vswap->nSounds)
	{
		return -1;
	}
	const CWVSwapSound *sound = &vswap->sounds[i];
	if (sound->off == 0 || sound->off > vswap->dataLen ||
		sound->len > vswap->dataLen - sound->off)
	{
		return -1;
	}
	*len = sound->len;
	*data = vswap->data + sound->off;
	return 0;
}
