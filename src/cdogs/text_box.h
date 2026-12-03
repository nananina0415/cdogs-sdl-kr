#pragma once

#include <stdbool.h>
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
