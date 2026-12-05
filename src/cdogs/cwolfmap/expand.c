/*
** Adapted from ecwolf/wolfmapcommon.cpp
** https://bitbucket.org/ecwolf/ecwolf/src/c7615c4744d6143ad72fc27cb73db9a80b5ba153/src/resourcefiles/wolfmapcommon.cpp?at=master#wolfmapcommon.cpp-40,51,58,63,144,147
**
**---------------------------------------------------------------------------
** Copyright 2013 Braden Obrzut
** All rights reserved.
**
** Redistribution and use in source and binary forms, with or without
** modification, are permitted provided that the following conditions
** are met:
**
** 1. Redistributions of source code must retain the above copyright
**    notice, this list of conditions and the following disclaimer.
** 2. Redistributions in binary form must reproduce the above copyright
**    notice, this list of conditions and the following disclaimer in the
**    documentation and/or other materials provided with the distribution.
** 3. The name of the author may not be used to endorse or promote products
**    derived from this software without specific prior written permission.
**
** THIS SOFTWARE IS PROVIDED BY THE AUTHOR ``AS IS'' AND ANY EXPRESS OR
** IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED WARRANTIES
** OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE DISCLAIMED.
** IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR ANY DIRECT, INDIRECT,
** INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT
** NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
** DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
** THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
** (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF
** THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
**---------------------------------------------------------------------------
**
**
*/
#include "expand.h"

#define CARMACK_NEARTAG 0xA7
#define CARMACK_FARTAG 0xA8

static uint16_t ReadLittleShort(const unsigned char *ptr)
{
	return (uint16_t)(ptr[0] | (ptr[1] << 8));
}

// http://www.shikadi.net/moddingwiki/Carmack_compression
bool ExpandCarmack(
	const unsigned char *in, const size_t inSize, unsigned char *out, const size_t outSize)
{
	if (inSize < 2 || outSize < 2 || outSize % 2 != 0 || ReadLittleShort(in) != outSize)
	{
		return false;
	}
	size_t read = 2;
	size_t written = 0;
	while (written < outSize)
	{
		if (inSize - read < 2)
		{
			return false;
		}
		const unsigned char length = in[read++];
		const unsigned char tag = in[read++];
		if (tag != CARMACK_NEARTAG && tag != CARMACK_FARTAG)
		{
			out[written++] = length;
			out[written++] = tag;
			continue;
		}
		if (length == 0)
		{
			if (read == inSize)
			{
				return false;
			}
			out[written++] = in[read++];
			out[written++] = tag;
			continue;
		}
		const size_t indexSize = tag == CARMACK_NEARTAG ? 1 : 2;
		if (inSize - read < indexSize || (size_t)length * 2 > outSize - written)
		{
			return false;
		}
		size_t source;
		if (tag == CARMACK_NEARTAG)
		{
			const size_t distance = (size_t)in[read] * 2;
			if (distance == 0 || distance > written)
			{
				return false;
			}
			source = written - distance;
		}
		else
		{
			source = (size_t)ReadLittleShort(in + read) * 2;
			if (source >= written)
			{
				return false;
			}
		}
		read += indexSize;
		for (size_t i = 0; i < (size_t)length * 2; i++)
		{
			out[written++] = out[source++];
		}
	}
	return true;
}

// https://moddingwiki.shikadi.net/wiki/Id_Software_RLEW_compression
bool ExpandRLEW(
	const unsigned char *in, size_t inSize, uint16_t *out,
	const size_t outSize, const uint16_t rlewTag,
	const bool hasFinalLength)
{
	if (hasFinalLength)
	{
		if (inSize < 2 || ReadLittleShort(in) != outSize * sizeof *out)
		{
			return false;
		}
		in += 2;
		inSize -= 2;
	}
	size_t written = 0;
	size_t read = 0;
	while (written < outSize)
	{
		if (inSize - read < 2)
		{
			return false;
		}
		const uint16_t value = ReadLittleShort(in + read);
		read += 2;
		if (value != rlewTag)
		{
			out[written++] = value;
			continue;
		}
		if (inSize - read < 4)
		{
			return false;
		}
		const uint16_t count = ReadLittleShort(in + read);
		const uint16_t fill = ReadLittleShort(in + read + 2);
		read += 4;
		if (count > outSize - written)
		{
			return false;
		}
		for (uint16_t i = 0; i < count; i++)
		{
			out[written++] = fill;
		}
	}
	return true;
}
