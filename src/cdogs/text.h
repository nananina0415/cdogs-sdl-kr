#pragma once

enum TextLanguage
{
	TEXT_ENGLISH,
	TEXT_KOREAN
};

int TextLanguageFromCode(const char *code);
const char *TextLanguageCode(int language);
const char *TextLanguageName(const char *code);
void TextSetLanguage(int language);
const char *TextLocal(const char *english);
const char *TextLocalUI(const char *id, const char *english);
#define TextUI(value) TextLocalUI(#value, (value))

char *TextCopyData(const char *text);
const char *TextItemName(const char *name);
const char *TextOptionLabel(const char *name);
const char *TextOptionValue(const char *value);
