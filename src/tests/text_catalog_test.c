#define SDL_MAIN_HANDLED

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <cdogs/json_utils.h>
#include <cdogs/text.h>
#include <cdogs/utils.h>

struct TextCase
{
	const char *key;
	const char *english;
};

static const struct TextCase resources[] = {
#define CDOGS_DATA_TEXT(id, text) {"@cdogs:" #id, text},
#include <cdogs/text_catalog.h>
#undef CDOGS_DATA_TEXT
};

static const struct TextCase items[] = {
#define CDOGS_ITEM_TEXT(key, text) {key, text},
#include <cdogs/text_catalog.h>
#undef CDOGS_ITEM_TEXT
};

static const struct TextCase optionLabels[] = {
#define CDOGS_OPTION_LABEL(key, text) {key, text},
#include <cdogs/text_catalog.h>
#undef CDOGS_OPTION_LABEL
};

static const struct TextCase optionValues[] = {
#define CDOGS_OPTION_VALUE(key, text) {key, text},
#include <cdogs/text_catalog.h>
#undef CDOGS_OPTION_VALUE
};

static int Check(const char *key, const char *actual, const char *expected)
{
	if (actual && strcmp(actual, expected) == 0)
	{
		return 0;
	}
	fprintf(stderr, "%s: expected [%s], got [%s]\n", key, expected,
		actual ? actual : "(null)");
	return 1;
}

static int CheckData(const char *key, const char *expected)
{
	json_t *object = json_new_object();
	json_insert_pair_into_object(object, "Text", json_new_string(json_escape(key)));
	char *direct = GetDisplayText(object, "Text");
	char *loaded = NULL;
	LoadDisplayText(&loaded, object, "Text");
	int failed = Check(key, direct, expected);
	failed |= Check(key, loaded, expected);
	free(direct);
	free(loaded);
	json_free_value(&object);
	return failed;
}

int main(void)
{
	int failed = 0;
	for (size_t i = 0; i < sizeof resources / sizeof *resources; ++i)
	{
		failed |= CheckData(resources[i].key, resources[i].english);
	}
	failed |= CheckData("External campaign\nKeep this text.", "External campaign\nKeep this text.");
	failed |= CheckData("@cdogs:UNKNOWN_KEY", "@cdogs:UNKNOWN_KEY");
	failed |= CheckData("", "");

	char *word = TextCopyData("@cdogs:PREFIXES_001\r");
	failed |= Check("@cdogs:PREFIXES_001", word, "Acid\r");
	free(word);

	for (size_t i = 0; i < sizeof items / sizeof *items; ++i)
	{
		failed |= Check(items[i].key, TextItemName(items[i].key), items[i].key);
	}
	failed |= Check("External weapon", TextItemName("External weapon"), "External weapon");

	for (size_t i = 0; i < sizeof optionLabels / sizeof *optionLabels; ++i)
	{
		char original[256];
		CamelToTitle(original, optionLabels[i].key);
		failed |= Check(optionLabels[i].key, TextOptionLabel(optionLabels[i].key), original);
	}
	for (size_t i = 0; i < sizeof optionValues / sizeof *optionValues; ++i)
	{
		failed |= Check(optionValues[i].key, TextOptionValue(optionValues[i].key), optionValues[i].key);
	}
	TextSetLanguage(TextLanguageFromCode("ko"));
	failed |= Check("Language", TextLocal(TextOptionLabel("Language")), "언어");
	failed |= Check("ko", TextOptionValue("ko"), "한국어");
	failed |= Check("en", TextOptionValue("en"), "English");
	failed |= Check("High scores", TextUI(TXT_HISCORES_HIGH_SCORES), "최고 기록:");
	failed |= Check("External weapon", TextItemName("External weapon"), "External weapon");
	TextSetLanguage(TextLanguageFromCode("en"));
	failed |= Check("Language", TextLocal(TextOptionLabel("Language")), "Language");
	failed |= Check("High scores", TextUI(TXT_HISCORES_HIGH_SCORES), "High Scores:");
	return failed ? EXIT_FAILURE : EXIT_SUCCESS;
}
