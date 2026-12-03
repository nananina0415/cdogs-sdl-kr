#include "text.h"

#include <string.h>

#include "utils.h"

struct TextEntry
{
	const char *key;
	const char *text;
};

#include "text_language_data.h"

static int currentLanguage = TEXT_ENGLISH;

int TextLanguageFromCode(const char *code)
{
	return code && strcmp(code, "ko") == 0 ? TEXT_KOREAN : TEXT_ENGLISH;
}

const char *TextLanguageCode(const int language)
{
	return language == TEXT_KOREAN ? "ko" : "en";
}

const char *TextLanguageName(const char *code)
{
	return TextLanguageFromCode(code) == TEXT_KOREAN ? "한국어" : "English";
}

void TextSetLanguage(const int language)
{
	currentLanguage = language;
}

static const struct TextEntry dataTexts[] = {
#define CDOGS_DATA_TEXT(id, text) {"@cdogs:" #id, text},
#include "text_catalog.h"
#undef CDOGS_DATA_TEXT
};

static const struct TextEntry itemNames[] = {
#define CDOGS_ITEM_TEXT(key, text) {key, text},
#include "text_catalog.h"
#undef CDOGS_ITEM_TEXT
};

static const struct TextEntry optionLabels[] = {
#define CDOGS_OPTION_LABEL(key, text) {key, text},
#include "text_catalog.h"
#undef CDOGS_OPTION_LABEL
};

static const struct TextEntry optionValues[] = {
#define CDOGS_OPTION_VALUE(key, text) {key, text},
#include "text_catalog.h"
#undef CDOGS_OPTION_VALUE
};

static const char *FindText(
	const struct TextEntry *entries, size_t count, const char *key, size_t length)
{
	size_t first = 0;
	while (first < count)
	{
		const size_t middle = first + (count - first) / 2;
		const struct TextEntry *entry = &entries[middle];
		const int comparison = strncmp(key, entry->key, length);
		if (comparison == 0 && entry->key[length] == '\0')
		{
			return entry->text;
		}
		if (comparison <= 0)
		{
			count = middle;
		}
		else
		{
			first = middle + 1;
		}
	}
	return NULL;
}

const char *TextLocal(const char *english)
{
	if (!english || currentLanguage == TEXT_ENGLISH)
	{
		return english;
	}
	const char *translated = FindText(
		displayTextsKo, sizeof displayTextsKo / sizeof *displayTextsKo, english,
		strlen(english));
	return translated ? translated : english;
}

const char *TextLocalUI(const char *id, const char *english)
{
	if (currentLanguage == TEXT_ENGLISH)
	{
		return english;
	}
	const char *translated = FindText(
		uiTextsKo, sizeof uiTextsKo / sizeof *uiTextsKo, id, strlen(id));
	return translated ? translated : english;
}

char *TextCopyData(const char *text)
{
	if (!text)
	{
		return NULL;
	}
	const char *localized = NULL;
	bool carriageReturn = false;
	if (strncmp(text, "@cdogs:", sizeof("@cdogs:") - 1) == 0)
	{
		const size_t length = strlen(text);
		carriageReturn = text[length - 1] == '\r';
		localized = FindText(
			dataTexts, sizeof dataTexts / sizeof *dataTexts, text,
			length - carriageReturn);
	}
	char *result;
	if (!localized || !carriageReturn)
	{
		CSTRDUP(result, localized ? localized : text);
		return result;
	}
	const size_t length = strlen(localized);
	CMALLOC(result, length + 2);
	memcpy(result, localized, length);
	result[length] = '\r';
	result[length + 1] = '\0';
	return result;
}

const char *TextItemName(const char *name)
{
	if (!name)
	{
		return NULL;
	}
	const char *text = FindText(
		itemNames, sizeof itemNames / sizeof *itemNames, name, strlen(name));
	return text ? TextLocal(text) : name;
}

const char *TextOptionLabel(const char *name)
{
	if (!name)
	{
		return NULL;
	}
	return FindText(
		optionLabels, sizeof optionLabels / sizeof *optionLabels, name,
		strlen(name));
}

const char *TextOptionValue(const char *value)
{
	if (!value)
	{
		return NULL;
	}
	if (strcmp(value, "en") == 0 || strcmp(value, "ko") == 0)
	{
		return TextLanguageName(value);
	}
	const char *text = FindText(
		optionValues, sizeof optionValues / sizeof *optionValues, value,
		strlen(value));
	return text ? TextLocal(text) : value;
}
