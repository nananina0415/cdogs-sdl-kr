/*
	Copyright (c) 2013-2017, 2020 Cong Xu
	All rights reserved.

	Redistribution and use in source and binary forms, with or without
	modification, are permitted provided that the following conditions are met:

	Redistributions of source code must retain the above copyright notice, this
	list of conditions and the following disclaimer.
	Redistributions in binary form must reproduce the above copyright notice,
	this list of conditions and the following disclaimer in the documentation
	and/or other materials provided with the distribution.

	THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS"
	AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
	IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE
	ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE
	LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
	CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
	SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
	INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
	CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
	ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE
	POSSIBILITY OF SUCH DAMAGE.
*/
#include "screens_end.h"
#include <cdogs/text.h>
#include <cdogs/text_catalog.h>

#include <cdogs/events.h>
#include <cdogs/font.h>
#include <cdogs/grafx_bg.h>

#include "hiscores.h"
#include "menu_utils.h"

// All ending screens will be drawn in a table/list format, with each player
// on a row. This is to support any number of players, since there could be
// many players especially from network multiplayer.

#define PLAYER_LIST_ROW_HEIGHT 16
typedef struct
{
	MenuSystem ms;
	struct vec2i pos;
	struct vec2i size;
	int scroll;
	GameLoopResult (*updateFunc)(GameLoopData *, LoopRunner *);
	void (*drawFunc)(void *);
	void *data;
	// Whether to use a confirmation "Finish" menu at the end
	// Useful for final screens where we want to view the scores without
	// accidentally quitting
	bool hasMenu;
	bool showWinners;
	bool showLastMan;
	// Store player UIDs so we can display the list in a certain order
	CArray playerUIDs; // of int
} PlayerList;
static int ComparePlayerScores(const void *v1, const void *v2);
static PlayerList *PlayerListNew(
	GameLoopResult (*updateFunc)(GameLoopData *, LoopRunner *),
	void (*drawFunc)(void *), void *data, const bool hasMenu,
	const bool showWinners)
{
	PlayerList *pl;
	CMALLOC(pl, sizeof *pl);
	pl->pos = svec2i_zero();
	pl->size = gGraphicsDevice.cachedConfig.Res;
	pl->scroll = 0;
	pl->updateFunc = updateFunc;
	pl->drawFunc = drawFunc;
	pl->data = data;
	pl->hasMenu = hasMenu;
	pl->showWinners = showWinners;
	CArrayInit(&pl->playerUIDs, sizeof(int));
	// Collect all players, then order by score descending
	int playersAlive = 0;
	CA_FOREACH(const PlayerData, p, gPlayerDatas)
	CArrayPushBack(&pl->playerUIDs, &p->UID);
	if (p->Lives > 0)
	{
		playersAlive++;
	}
	CA_FOREACH_END()
	qsort(
		pl->playerUIDs.data, pl->playerUIDs.size, pl->playerUIDs.elemSize,
		ComparePlayerScores);
	pl->showLastMan = playersAlive == 1;
	return pl;
}
static int GetModeScore(const PlayerData *p)
{
	// For deathmatch, we count kills instead of score
	if (gCampaign.Entry.Mode == GAME_MODE_DEATHMATCH)
	{
		return p->Totals.Kills;
	}
	return p->Totals.Score;
}
static int ComparePlayerScores(const void *v1, const void *v2)
{
	const PlayerData *p1 = PlayerDataGetByUID(*(const int *)v1);
	const PlayerData *p2 = PlayerDataGetByUID(*(const int *)v2);
	int p1s = GetModeScore(p1);
	int p2s = GetModeScore(p2);
	if (p1s > p2s)
	{
		return -1;
	}
	else if (p1s < p2s)
	{
		return 1;
	}
	return 0;
}
static void PlayerListCustomDraw(
	const menu_t *menu, GraphicsDevice *g, const struct vec2i pos,
	const struct vec2i size, const void *data);
static int PlayerListInput(int cmd, void *data);
static void PlayerListTerminate(GameLoopData *data);
static void PlayerListOnEnter(GameLoopData *data);
static void PlayerListOnExit(GameLoopData *data);
static void PlayerListDraw(GameLoopData *data);
static GameLoopData *PlayerListLoop(PlayerList *pl)
{
	MenuSystemInit(
		&pl->ms, &gEventHandlers, &gGraphicsDevice, pl->pos, pl->size);
	menu_t *menuScores = MenuCreateCustom(
		TXT_SCREENS_END_VIEW_SCORES, PlayerListCustomDraw, PlayerListInput, pl);
	if (pl->hasMenu)
	{
		pl->ms.root = MenuCreateNormal("", "", MENU_TYPE_NORMAL, 0);
		MenuAddSubmenu(pl->ms.root, menuScores);
		MenuAddSubmenu(pl->ms.root, MenuCreateReturn(TXT_SCREENS_END_FINISH, 0));
	}
	else
	{
		pl->ms.root = menuScores;
	}
	pl->ms.allowAborts = true;
	MenuAddExitType(&pl->ms, MENU_TYPE_RETURN);
	return GameLoopDataNew(
		pl, PlayerListTerminate, PlayerListOnEnter, PlayerListOnExit, NULL,
		pl->updateFunc, PlayerListDraw);
}
static void PlayerListTerminate(GameLoopData *data)
{
	PlayerList *pl = data->Data;

	CArrayTerminate(&pl->playerUIDs);
	MenuSystemTerminate(&pl->ms);
	CFREE(pl->data);
	CFREE(pl);
}
static void PlayerListOnEnter(GameLoopData *data)
{
	PlayerList *pl = data->Data;

	if (pl->hasMenu)
	{
		pl->ms.current = MenuGetSubmenuByName(pl->ms.root, TXT_SCREENS_END_VIEW_SCORES);
	}
	else
	{
		pl->ms.current = pl->ms.root;
	}
}
static void PlayerListOnExit(GameLoopData *data)
{
	UNUSED(data);
	MenuPlaySound(MENU_SOUND_SWITCH);
}
static GameLoopResult PlayerListUpdate(GameLoopData *data, LoopRunner *l)
{
	PlayerList *pl = data->Data;

	const GameLoopResult result = MenuUpdate(&pl->ms);
	if (result == UPDATE_RESULT_OK)
	{
		LoopRunnerChange(l, HighScoresScreen(&gCampaign, &gGraphicsDevice));
	}
	return result;
}
static void PlayerListDraw(GameLoopData *data)
{
	const PlayerList *pl = data->Data;

	MenuDraw(&pl->ms);
}
static int PlayerListMaxScroll(const PlayerList *pl);
static int PlayerListMaxRows(const PlayerList *pl);
static void PlayerListCustomDraw(
	const menu_t *menu, GraphicsDevice *g, const struct vec2i pos,
	const struct vec2i size, const void *data)
{
	UNUSED(menu);
	UNUSED(g);
	// Draw players starting from the index
	// TODO: custom columns
	const PlayerList *pl = data;

	// First draw the headers
	const int xStart = pos.x + 40 + (size.x - 320) / 2;
	int x = xStart;
	int y = pos.y;
	FontStrMask(TextUI(TXT_SCREENS_END_PLAYER), svec2i(x, y), colorPurple);
	x += 68;
	FontStrMask(TextUI(TXT_SCREENS_END_SCORE), svec2i(x, y), colorPurple);
	x += 48;
	FontStrMask(TextUI(TXT_SCREENS_END_KILLS), svec2i(x, y), colorPurple);
	x += 48;
	FontStrMask(TextUI(TXT_SCREENS_END_TIME), svec2i(x, y), colorPurple);
	y += FontH() * 2 + PLAYER_LIST_ROW_HEIGHT + 4;
	// Then draw the player list
	int maxScore = -1;
	for (int i = pl->scroll;
		 i < MIN((int)pl->playerUIDs.size, pl->scroll + PlayerListMaxRows(pl));
		 i++)
	{
		const int *playerUID = CArrayGet(&pl->playerUIDs, i);
		PlayerData *p = PlayerDataGetByUID(*playerUID);
		if (p == NULL)
		{
			continue;
		}
		if (maxScore < GetModeScore(p))
		{
			maxScore = GetModeScore(p);
		}

		x = xStart;
		// Highlight local players using different coloured text
		const color_t textColor = p->IsLocal ? colorPurple : colorWhite;

		// Draw the players offset on alternate rows
		DisplayCharacterAndName(
			svec2i(x + (i & 1) * 16, y + 4), &p->Char, DIRECTION_DOWN, p->name,
			textColor, p->guns[0]);

		// Draw score
		x += 68;
		char buf[256];
		sprintf(buf, TextUI(TXT_SCREENS_END_FORMAT), p->Totals.Score);
		FontStrMask(buf, svec2i(x, y), textColor);

		// Draw kills
		x += 48;
		sprintf(buf, TextUI(TXT_SCREENS_END_FORMAT), p->Totals.Kills);
		FontStrMask(buf, svec2i(x, y), textColor);

		// Draw time
		x += 48;
		const int timeSeconds = p->Totals.TimeTicks / FPS_FRAMELIMIT;
		sprintf(buf, TextUI(TXT_SCREENS_END_FORMAT_2), timeSeconds / 60, timeSeconds % 60);
		FontStrMask(buf, svec2i(x, y), textColor);

		// Draw winner/award text
		x += 48;
		if (pl->showWinners && GetModeScore(p) == maxScore)
		{
			FontStrMask(TextUI(TXT_SCREENS_END_WINNER), svec2i(x, y), colorGreen);
		}
		else if (
			pl->showLastMan && p->Lives > 0 &&
			gCampaign.Entry.Mode == GAME_MODE_DEATHMATCH)
		{
			// Only show last man standing on deathmatch mode
			FontStrMask(TextUI(TXT_SCREENS_END_LAST_MAN_STANDING), svec2i(x, y), colorGreen);
		}

		y += PLAYER_LIST_ROW_HEIGHT;
	}

	// Draw indicator arrows if there's enough to scroll
	if (pl->scroll > 0)
	{
		FontStr(
			"^", svec2i(CENTER_X(pos, size, FontStrW("^")), pos.y + FontH()));
	}
	if (pl->scroll < PlayerListMaxScroll(pl))
	{
		FontStr(
			TextUI(TXT_SCREENS_END_V),
			svec2i(
				CENTER_X(pos, size, FontStrW(TextUI(TXT_SCREENS_END_V))), pos.y + size.y - FontH()));
	}

	// Finally draw any custom stuff
	if (pl->drawFunc)
	{
		pl->drawFunc(pl->data);
	}
}
static int PlayerListInput(int cmd, void *data)
{
	// Input: up/down scrolls list
	// CMD 1/2: exit
	PlayerList *pl = data;

	// Note: players can leave due to network disconnection
	// Update our lists
	CA_FOREACH(const int, playerUID, pl->playerUIDs)
	const PlayerData *p = PlayerDataGetByUID(*playerUID);
	if (p == NULL)
	{
		CArrayDelete(&pl->playerUIDs, _ca_index);
		_ca_index--;
	}
	CA_FOREACH_END()

	if (cmd == CMD_DOWN)
	{
		MenuPlaySound(MENU_SOUND_SWITCH);
		pl->scroll++;
	}
	else if (cmd == CMD_UP)
	{
		MenuPlaySound(MENU_SOUND_SWITCH);
		pl->scroll--;
	}
	else if (AnyButton(cmd))
	{
		MenuPlaySound(MENU_SOUND_BACK);
		return 1;
	}
	// Scroll wrap-around
	pl->scroll = CLAMP_OPPOSITE(pl->scroll, 0, PlayerListMaxScroll(pl));
	return 0;
}
static int PlayerListMaxScroll(const PlayerList *pl)
{
	return MAX((int)pl->playerUIDs.size - PlayerListMaxRows(pl), 0);
}
static int PlayerListMaxRows(const PlayerList *pl)
{
	return (pl->size.y - FontH() * 3) / PLAYER_LIST_ROW_HEIGHT - 2;
}

typedef struct
{
	const Campaign *Campaign;
	const char *FinalWords;
} VictoryData;
static void VictoryDraw(void *data);
GameLoopData *ScreenVictory(Campaign *c)
{
	SoundPlay(&gSoundDevice, StrSound("victory"));
	VictoryData *data;
	CMALLOC(data, sizeof *data);
	data->Campaign = c;
	const char *finalWordsSingle[] = {
		TXT_SCREENS_END_HA_NEXT_TIME_I_LL_USE_MY,
		TXT_SCREENS_END_OVER_ALREADY_I_WAS_JUST_WARMING_UP,
		TXT_SCREENS_END_THERE_S_JUST_NO_GOOD_OPPOSITION_TO,
		TXT_SCREENS_END_WELL_MAYBE_I_LL_JUST_DO_MY,
		TXT_SCREENS_END_WOOF_WOOF,
		TXT_SCREENS_END_I_LL_JUST_BURY_THE_BONES_IN,
		TXT_SCREENS_END_I_JUST_WISH_THEY_D_LET_ME,
		TXT_SCREENS_END_RAMBO_WHO_S_RAMBO,
		TXT_SCREENS_END_IN_AUSTRIAN_ACCENT_I_LL_BE_BACK,
		TXT_SCREENS_END_GEE_MY_TRIGGER_FINGER_IS_SORE,
		TXT_SCREENS_END_I_NEED_MORE_PRACTICE_I_THINK_I};
	const char *finalWordsMulti[] = {
		TXT_SCREENS_END_UNITED_WE_STAND_DIVIDED_WE_CONQUER,
		TXT_SCREENS_END_NOTHING_LIKE_GOOD_TEAMWORK_IS_THERE,
		TXT_SCREENS_END_WHICH_WAY_IS_THE_CAMERA,
		TXT_SCREENS_END_WE_EAT_BULLETS_FOR_BREAKFAST_AND_HAVE,
		TXT_SCREENS_END_WE_RE_SO_COOL_WE_HAVE_TO,
	};
	if (GetNumPlayers(PLAYER_ANY, false, true) == 1)
	{
		const int numWords = sizeof finalWordsSingle / sizeof(char *);
		data->FinalWords = finalWordsSingle[rand() % numWords];
	}
	else
	{
		const int numWords = sizeof finalWordsMulti / sizeof(char *);
		data->FinalWords = finalWordsMulti[rand() % numWords];
	}
	PlayerList *pl =
		PlayerListNew(PlayerListUpdate, VictoryDraw, data, true, false);
	pl->pos.y = 75;
	pl->size.y -= pl->pos.y;
	MusicPlayFromChunk(
		&gSoundDevice.music, MUSIC_VICTORY,
		&gCampaign.Setting.CustomSongs[MUSIC_VICTORY]);
	return PlayerListLoop(pl);
}
static void VictoryDraw(void *data)
{
	const VictoryData *vd = data;

	const int w = gGraphicsDevice.cachedConfig.Res.x;
	FontOpts opts = FontOptsNew();
	opts.HAlign = ALIGN_CENTER;
	opts.Area = gGraphicsDevice.cachedConfig.Res;
	int y = 30;

	// Congratulations text
#define CONGRATULATIONS TXT_SCREENS_END_CONGRATULATIONS_YOU_HAVE_COMPLETED
	FontStrOpt(CONGRATULATIONS, svec2i(0, y), opts);
	y += 15;
	opts.Mask = colorRed;
	FontStrOpt(TextLocal(vd->Campaign->Setting.Title), svec2i(0, y), opts);
	y += 15;

	// Final words
	const char *words = TextLocal(vd->FinalWords);
	struct vec2i pos = svec2i((w - FontStrW(words)) / 2, y);
	pos = FontChMask('"', pos, colorDarker);
	pos = FontStrMask(words, pos, colorPurple);
	FontChMask('"', pos, colorDarker);
}

static GameLoopResult DogfightScoresUpdate(GameLoopData *data, LoopRunner *l);
GameLoopData *ScreenDogfightScores(void)
{
	// Calculate PVP rounds won
	int maxScore = 0;
	CA_FOREACH(PlayerData, p, gPlayerDatas)
	if (IsPlayerAlive(p))
	{
		p->Totals.Score++;
		maxScore = MAX(maxScore, (int)p->Totals.Score);
	}
	CA_FOREACH_END()
	gCampaign.IsComplete = maxScore == ModeMaxRoundsWon(gCampaign.Entry.Mode);
	CASSERT(
		maxScore <= ModeMaxRoundsWon(gCampaign.Entry.Mode),
		"score exceeds max rounds won");

	PlayerList *pl =
		PlayerListNew(DogfightScoresUpdate, NULL, NULL, false, false);
	pl->pos.y = 24;
	pl->size.y -= pl->pos.y;
	return PlayerListLoop(pl);
}
static GameLoopResult DogfightScoresUpdate(GameLoopData *data, LoopRunner *l)
{
	PlayerList *pl = data->Data;

	const GameLoopResult result = MenuUpdate(&pl->ms);
	if (result == UPDATE_RESULT_OK && gCampaign.IsComplete)
	{
		LoopRunnerChange(l, ScreenDogfightFinalScores());
	}
	return result;
}

GameLoopData *ScreenDogfightFinalScores(void)
{
	SoundPlay(&gSoundDevice, StrSound("victory"));
	PlayerList *pl = PlayerListNew(PlayerListUpdate, NULL, NULL, true, true);
	pl->pos.y = 24;
	pl->size.y -= pl->pos.y;
	return PlayerListLoop(pl);
}

GameLoopData *ScreenDeathmatchFinalScores(void)
{
	SoundPlay(&gSoundDevice, StrSound("victory"));
	PlayerList *pl = PlayerListNew(PlayerListUpdate, NULL, NULL, true, true);
	pl->pos.y = 24;
	pl->size.y -= pl->pos.y;
	return PlayerListLoop(pl);
}
