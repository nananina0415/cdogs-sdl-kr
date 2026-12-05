#pragma once

#include <stdbool.h>

typedef struct
{
	const char *Remaining;
	char *Visible;
	char *Cursor;
} TextReveal;

typedef enum
{
	TEXT_REVEAL_WAITING,
	TEXT_REVEAL_UPDATED,
	TEXT_REVEAL_CONFIRMED
} TextRevealResult;

void TextRevealInit(TextReveal *reveal, const char *text);
void TextRevealTerminate(TextReveal *reveal);
bool TextRevealComplete(const TextReveal *reveal);
TextRevealResult TextRevealUpdate(TextReveal *reveal, bool confirm);

#include <stdint.h>
#include <SDL.h>

#include "color.h"
#include "vector.h"

enum { TEXT_BOX_CELL = 8, TEXT_BOX_HEIGHT = 8 };

bool TextBoxesInit(void);
void TextBoxesTerminate(void);
bool TextBoxesEnabled(void);
void TextBoxesForgetRenderer(SDL_Renderer *renderer);
void TextBoxesDraw(SDL_Renderer *renderer, struct vec2i logicalSize);
void TextBoxesDim(unsigned char visibility);
uint16_t TextNextUnit(const char **text);
int TextUnitWidth(uint16_t unit);
struct vec2i TextBoxesPush(
	const char *text, struct vec2i pos, color_t mask);
