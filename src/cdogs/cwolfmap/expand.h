#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

bool ExpandCarmack(
	const unsigned char *in, size_t inSize, unsigned char *out, size_t outSize);
bool ExpandRLEW(
	const unsigned char *in, size_t inSize, uint16_t *out, size_t outSize,
	uint16_t rlewTag, bool hasFinalLength);
