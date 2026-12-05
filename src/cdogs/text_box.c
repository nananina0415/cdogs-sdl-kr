#include "text_box.h"

#include <stdio.h>
#include <string.h>

#include "c_array.h"
#include "files.h"
#include "grafx.h"
#include "log.h"
#include "utils.h"

void TextRevealInit(TextReveal *reveal, const char *text)
{
	reveal->Remaining = text ? text : "";
	CCALLOC(reveal->Visible, strlen(reveal->Remaining) + 1);
	reveal->Cursor = reveal->Visible;
}

void TextRevealTerminate(TextReveal *reveal)
{
	CFREE(reveal->Visible);
}

bool TextRevealComplete(const TextReveal *reveal)
{
	return *reveal->Remaining == '\0';
}

TextRevealResult TextRevealUpdate(TextReveal *reveal, const bool confirm)
{
	if (TextRevealComplete(reveal))
	{
		return confirm ? TEXT_REVEAL_CONFIRMED : TEXT_REVEAL_WAITING;
	}
	const char *start = reveal->Remaining;
	if (confirm)
	{
		reveal->Remaining += strlen(reveal->Remaining);
	}
	else
	{
		TextNextUnit(&reveal->Remaining);
	}
	const size_t added = reveal->Remaining - start;
	memcpy(reveal->Cursor, start, added);
	reveal->Cursor += added;
	return TEXT_REVEAL_UPDATED;
}


enum { GLYPH_HEIGHT = 16, GLYPH_WIDTH = 16, ATLAS_COLUMNS = 64, ATLAS_ROWS = 16 };
enum { REPLACEMENT = 0xfffd, MAX_GLYPHS = 16384 };

struct TextGlyph
{
	uint16_t rows[GLYPH_HEIGHT];
	uint8_t cells;
};

struct TextBox
{
	struct vec2i pos;
	color_t mask;
	size_t first;
	size_t count;
	Rect2i clip;
};

static struct TextGlyph *glyphs;
static uint16_t glyphIndices[UINT16_MAX + 1u];
static int glyphCount;
static CArray frameBoxes;
static CArray frameUnits;
static SDL_Renderer *atlasRenderer;
static SDL_Texture *atlas;
static int atlasGlyphs[ATLAS_COLUMNS * ATLAS_ROWS];

bool TextBoxesInit(void)
{
	char path[CDOGS_PATH_MAX];
	GetDataFilePath(path, "graphics/text_font.bin");
	FILE *file = fopen(path, "rb");
	if (!file)
	{
		return false;
	}
	unsigned char header[8];
	if (fread(header, 1, sizeof header, file) != sizeof header ||
		memcmp(header, "UF16", 4) != 0)
	{
		fclose(file);
		return false;
	}
	const uint32_t count = ((uint32_t)header[4] << 24) |
		((uint32_t)header[5] << 16) | ((uint32_t)header[6] << 8) | header[7];
	if (count == 0 || count > MAX_GLYPHS)
	{
		fclose(file);
		return false;
	}
	CMALLOC(glyphs, count * sizeof *glyphs);
	if (!glyphs)
	{
		fclose(file);
		return false;
	}
	for (uint32_t i = 0; i < count; ++i)
	{
		unsigned char encoded[3 + GLYPH_HEIGHT * 2];
		if (fread(encoded, 1, sizeof encoded, file) != sizeof encoded ||
			(encoded[2] != 1 && encoded[2] != 2))
		{
			fclose(file);
			TextBoxesTerminate();
			return false;
		}
		const uint16_t code = ((uint16_t)encoded[0] << 8) | encoded[1];
		glyphIndices[code] = i + 1;
		glyphs[i].cells = encoded[2];
		for (int row = 0; row < GLYPH_HEIGHT; ++row)
		{
			glyphs[i].rows[row] = ((uint16_t)encoded[3 + row * 2] << 8) |
				encoded[4 + row * 2];
		}
	}
	fclose(file);
	if (!glyphIndices[REPLACEMENT])
	{
		TextBoxesTerminate();
		return false;
	}
	glyphCount = count;
	CArrayInit(&frameBoxes, sizeof(struct TextBox));
	CArrayInit(&frameUnits, sizeof(uint16_t));
	return true;
}

void TextBoxesForgetRenderer(SDL_Renderer *renderer)
{
	if (atlas && atlasRenderer == renderer)
	{
		SDL_DestroyTexture(atlas);
		atlas = NULL;
		atlasRenderer = NULL;
	}
}

void TextBoxesTerminate(void)
{
	if (glyphCount)
	{
		CArrayTerminate(&frameBoxes);
		CArrayTerminate(&frameUnits);
	}
	TextBoxesForgetRenderer(atlasRenderer);
	CFREE(glyphs);
	glyphs = NULL;
	glyphCount = 0;
	memset(glyphIndices, 0, sizeof glyphIndices);
}

bool TextBoxesEnabled(void)
{
	return glyphCount != 0;
}

uint16_t TextNextUnit(const char **text)
{
	const unsigned char *p = (const unsigned char *)*text;
	const unsigned char first = *p++;
	*text = (const char *)p;
	if (first < 0x80)
	{
		switch (first)
		{
		case 0x08: return 0x2190;
		case 0x0d: return 0x21b5;
		case 0x10: return 0x25b6;
		case 0x11: return 0x25c0;
		case 0x1e: return 0x25b2;
		case 0x1f: return 0x25bc;
		default: return first;
		}
	}

	int extra;
	uint32_t code;
	if (first >= 0xc2 && first <= 0xdf)
	{
		extra = 1;
		code = first & 0x1f;
	}
	else if (first >= 0xe0 && first <= 0xef)
	{
		extra = 2;
		code = first & 0x0f;
	}
	else if (first >= 0xf0 && first <= 0xf4)
	{
		extra = 3;
		code = first & 0x07;
	}
	else
	{
		return first;
	}

	for (int i = 0; i < extra; ++i)
	{
		if ((p[i] & 0xc0) != 0x80)
		{
			return first;
		}
		code = (code << 6) | (p[i] & 0x3f);
	}
	*text = (const char *)(p + extra);
	if ((extra == 2 && code < 0x800) ||
		(code >= 0xd800 && code <= 0xdfff) || code > UINT16_MAX)
	{
		return REPLACEMENT;
	}
	return code;
}

static int GlyphIndex(const uint16_t unit)
{
	return (glyphIndices[unit] ? glyphIndices[unit] : glyphIndices[REPLACEMENT]) - 1;
}

int TextUnitWidth(const uint16_t unit)
{
	return glyphs[GlyphIndex(unit)].cells * TEXT_BOX_CELL / 2;
}

struct vec2i TextBoxesPush(
	const char *text, struct vec2i pos, color_t mask)
{
	const struct vec2i start = pos;
	struct TextBox box = {
		pos, mask, frameUnits.size, 0,
		GraphicsGetClip(gGraphicsDevice.gameWindow.renderer)};
	while (*text)
	{
		const uint16_t unit = TextNextUnit(&text);
		CArrayPushBack(&frameUnits, &unit);
		if (unit == '\n')
		{
			pos.x = start.x;
			pos.y += TEXT_BOX_HEIGHT;
		}
		else
		{
			pos.x += TextUnitWidth(unit);
		}
	}
	box.count = frameUnits.size - box.first;
	if (box.count)
	{
		CArrayPushBack(&frameBoxes, &box);
	}
	return pos;
}

void TextBoxesDim(const unsigned char visibility)
{
	CA_FOREACH(struct TextBox, box, frameBoxes)
	box->mask.r = box->mask.r * visibility / 255;
	box->mask.g = box->mask.g * visibility / 255;
	box->mask.b = box->mask.b * visibility / 255;
	CA_FOREACH_END()
}

static SDL_Texture *CreateAtlas(SDL_Renderer *renderer)
{
	SDL_Texture *texture = SDL_CreateTexture(
		renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STATIC,
		ATLAS_COLUMNS * GLYPH_WIDTH, ATLAS_ROWS * GLYPH_HEIGHT);
	if (texture)
	{
		memset(atlasGlyphs, 0, sizeof atlasGlyphs);
		SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_BLEND);
		SDL_SetTextureScaleMode(texture, SDL_ScaleModeNearest);
	}
	else
	{
		LOG(LM_GFX, LL_ERROR, "cannot create text texture: %s", SDL_GetError());
	}
	return texture;
}

static bool AtlasSource(const int glyph, SDL_Rect *src)
{
	// Cache glyphs on demand so the full Hangul font stays in bitmap form.
	const int slot = glyph % (ATLAS_COLUMNS * ATLAS_ROWS);
	*src = (SDL_Rect){
		(slot % ATLAS_COLUMNS) * GLYPH_WIDTH,
		(slot / ATLAS_COLUMNS) * GLYPH_HEIGHT,
		glyphs[glyph].cells * TEXT_BOX_CELL, GLYPH_HEIGHT};
	if (atlasGlyphs[slot] != glyph + 1)
	{
		uint32_t pixels[GLYPH_HEIGHT][GLYPH_WIDTH];
		for (int row = 0; row < GLYPH_HEIGHT; ++row)
		{
			for (int col = 0; col < src->w; ++col)
			{
				pixels[row][col] =
					glyphs[glyph].rows[row] & (0x8000u >> col) ? UINT32_MAX : 0;
			}
		}
		if (SDL_UpdateTexture(atlas, src, pixels, sizeof pixels[0]) != 0)
		{
			return false;
		}
		atlasGlyphs[slot] = glyph + 1;
	}
	return true;
}

void TextBoxesDraw(SDL_Renderer *renderer, const struct vec2i logicalSize)
{
	if (!glyphCount || !frameBoxes.size)
	{
		return;
	}
	if (!atlas)
	{
		atlas = CreateAtlas(renderer);
		atlasRenderer = renderer;
	}
	int width, height;
	if (atlas && SDL_GetRendererOutputSize(renderer, &width, &height) == 0)
	{
		const int glyphHeight =
			MIN(TEXT_BOX_HEIGHT * width / logicalSize.x,
				TEXT_BOX_HEIGHT * height / logicalSize.y);
		SDL_RenderSetClipRect(renderer, NULL);
		Rect2i lastClip = Rect2iZero();
		CA_FOREACH(const struct TextBox, box, frameBoxes)
		if (box->clip.Pos.x != lastClip.Pos.x || box->clip.Pos.y != lastClip.Pos.y ||
			box->clip.Size.x != lastClip.Size.x || box->clip.Size.y != lastClip.Size.y)
		{
			const SDL_Rect clip = {
				box->clip.Pos.x * width / logicalSize.x,
				box->clip.Pos.y * height / logicalSize.y,
				box->clip.Size.x * width / logicalSize.x,
				box->clip.Size.y * height / logicalSize.y};
			SDL_RenderSetClipRect(renderer, Rect2iIsZero(box->clip) ? NULL : &clip);
			lastClip = box->clip;
		}
		SDL_SetTextureColorMod(atlas, box->mask.r, box->mask.g, box->mask.b);
		SDL_SetTextureAlphaMod(atlas, box->mask.a);
		struct vec2i pos = box->pos;
		for (size_t i = 0; i < box->count; ++i)
		{
			const uint16_t unit =
				*(const uint16_t *)CArrayGet(&frameUnits, box->first + i);
			if (unit == '\n')
			{
				pos.x = box->pos.x;
				pos.y += TEXT_BOX_HEIGHT;
				continue;
			}
			const int glyph = GlyphIndex(unit);
			const int advance = glyphs[glyph].cells * TEXT_BOX_CELL / 2;
			if (unit != ' ')
			{
				SDL_Rect src;
				if (AtlasSource(glyph, &src))
				{
					const int x = pos.x * width / logicalSize.x;
					const SDL_Rect dst = {
						x, pos.y * height / logicalSize.y,
						(pos.x + advance) * width / logicalSize.x - x, glyphHeight};
					SDL_RenderCopy(renderer, atlas, &src, &dst);
				}
			}
			pos.x += advance;
		}
		CA_FOREACH_END()
		SDL_RenderSetClipRect(renderer, NULL);
	}
	CArrayClear(&frameBoxes);
	CArrayClear(&frameUnits);
}
