/*
	C-Dogs SDL
	A port of the legendary (and fun) action/arcade cdogs.
	Copyright (C) 1995 Ronny Wester
	Copyright (C) 2003 Jeremy Chin
	Copyright (C) 2003-2007 Lucas Martin-King

	This program is free software; you can redistribute it and/or modify
	it under the terms of the GNU General Public License as published by
	the Free Software Foundation; either version 2 of the License, or
	(at your option) any later version.

	This program is distributed in the hope that it will be useful,
	but WITHOUT ANY WARRANTY; without even the implied warranty of
	MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
	GNU General Public License for more details.

	You should have received a copy of the GNU General Public License
	along with this program; if not, write to the Free Software
	Foundation, Inc., 59 Temple Place, Suite 330, Boston, MA  02111-1307  USA

	This file incorporates work covered by the following copyright and
	permission notice:

	Copyright (c) 2013-2017, 2019-2022, 2024, 2026 Cong Xu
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
#include <assert.h>
#include <cdogs/text_catalog.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SDL_MAIN_HANDLED
#include <SDL.h>

#include <cdogs/SDL_JoystickButtonNames/SDL_joystickbuttonnames.h>
#include <cdogs/ammo.h>
#include <cdogs/campaigns.h>
#include <cdogs/character_class.h>
#include <cdogs/collision/collision.h>
#include <cdogs/config_io.h>
#include <cdogs/draw/char_sprites.h>
#include <cdogs/draw/draw.h>
#include <cdogs/files.h>
#include <cdogs/font_utils.h>
#include <cdogs/grafx.h>
#include <cdogs/handle_game_events.h>
#include <cdogs/joystick.h>
#include <cdogs/keyboard.h>
#include <cdogs/log.h>
#include <cdogs/mission.h>
#include <cdogs/music.h>
#include <cdogs/net_client.h>
#include <cdogs/net_server.h>
#include <cdogs/objs.h>
#include <cdogs/palette.h>
#include <cdogs/particle.h>
#include <cdogs/pic_manager.h>
#include <cdogs/pickup.h>
#include <cdogs/pics.h>
#include <cdogs/player_template.h>
#include <cdogs/sounds.h>
#include <cdogs/text.h>
#include <cdogs/text_box.h>
#include <cdogs/triggers.h>
#include <cdogs/utils.h>

#include "autosave.h"
#include "briefing_screens.h"
#include "command_line.h"
#include "credits.h"
#include "loading_screens.h"
#include "mainmenu.h"
#include "prep.h"

#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#endif

int main(int argc, char *argv[])
{
#if defined(_MSC_VER) && !defined(NDEBUG)
	FreeConsole();
#endif
	int err = 0;
	const char *loadCampaign = NULL;
	ENetAddress connectAddr;
	memset(&connectAddr, 0, sizeof connectAddr);

	srand((unsigned int)time(NULL));
	LogInit();

	PrintTitle();

#ifdef __EMSCRIPTEN__
	// initialize IDBFS for Emscripten persistent storage
	EM_ASM(FS.mkdir('/persistent_data');
		   FS.mount(IDBFS, {}, '/persistent_data');

		   Module.print("start file sync.."); Module.syncdone = 0;

		   FS.syncfs(
			   true, function(err) {
				   assert(!err);
				   Module.print("end file sync..");
				   Module.syncdone = 1;
			   }););

	SetupConfigDir();
	gConfig = ConfigDefault();
#else
	SetupConfigDir();
	gConfig = ConfigLoad(GetConfigFilePath(CONFIG_FILE));
#endif
	// Set config options that are only set via command line
	ConfigGet(&gConfig, "Graphics.ShowHUD")->u.Bool.Value = true;
	ConfigGet(&gConfig, "Graphics.ShakeMultiplier")->u.Int.Value = 1;

	// Print command line
	char buf[CDOGS_PATH_MAX];
	ProcessCommandLine(buf, argc, argv);
	LOG(LM_MAIN, LL_INFO, "Command line (%d args):%s", argc, buf);
	int demoQuitTimer = 0;
	if (!ParseArgs(argc, argv, &connectAddr, &loadCampaign, &demoQuitTimer))
	{
		goto bail;
	}
#ifdef CDOGS_OFFLINE
	ConfigGet(&gConfig, "StartServer")->u.Bool.Value = false;
#endif

#if !defined(__EMSCRIPTEN__) && !defined(CDOGS_SINGLE_THREAD)
	const int sdlFlags = SDL_INIT_TIMER | SDL_INIT_AUDIO | SDL_INIT_VIDEO |
						 SDL_INIT_HAPTIC | SDL_INIT_GAMECONTROLLER;
#else
	const int sdlFlags = SDL_INIT_AUDIO | SDL_INIT_VIDEO;
#endif
	if (SDL_Init(sdlFlags) != 0)
	{
		LOG(LM_MAIN, LL_ERROR, "Could not initialise SDL: %s", SDL_GetError());
		err = EXIT_FAILURE;
		goto bail;
	}
	if (SDLJBN_Init() != 0)
	{
		LOG(LM_MAIN, LL_ERROR, "Could not initialise SDLJBN: %s",
			SDLJBN_GetError());
		err = EXIT_FAILURE;
		goto bail;
	}
	SDL_EventState(SDL_DROPFILE, SDL_DISABLE);

	PicManagerInit(&gPicManager);
	GraphicsInit(&gGraphicsDevice, &gConfig);
	GraphicsInitialize(&gGraphicsDevice);
	if (!gGraphicsDevice.IsInitialized)
	{
		LOG(LM_MAIN, LL_WARN,
			"Cannot initialise video; trying default config");
		ConfigResetDefault(ConfigGet(&gConfig, "Graphics"));
		GraphicsInit(&gGraphicsDevice, &gConfig);
		GraphicsInitialize(&gGraphicsDevice);
	}
	if (!gGraphicsDevice.IsInitialized)
	{
		LOG(LM_MAIN, LL_ERROR, "Video didn't init!");
		err = EXIT_FAILURE;
		goto bail;
	}
	FontLoadFromJSON(&gFont, "graphics/font.png", "graphics/font.json");
	TextSetLanguage(ConfigGetEnum(&gConfig, "Interface.Language"));
	if (!TextBoxesInit())
	{
		LOG(LM_GFX, LL_ERROR, "cannot load graphics/text_font.bin");
		err = EXIT_FAILURE;
		goto bail;
	}
	LoadingScreenInit(&gLoadingScreen, &gGraphicsDevice);
	LoadingScreenDraw(&gLoadingScreen, TXT_CDOGS_LOADING_GRAPHICS, 0.0f);
	PicManagerLoad(&gPicManager);

	GetDataFilePath(buf, "");
	LOG(LM_MAIN, LL_INFO, "data dir(%s)", buf);
	LOG(LM_MAIN, LL_INFO, "config dir(%s)", GetConfigFilePath(""));

	LoadingScreenDraw(&gLoadingScreen, TXT_CDOGS_LOADING_AUTOSAVES, 0.09f);
	AutosaveInit(&gAutosave);
#ifndef __EMSCRIPTEN__
	AutosaveLoad(&gAutosave, GetConfigFilePath(AUTOSAVE_FILE));
#endif

#ifndef CDOGS_OFFLINE
	LoadingScreenDraw(
		&gLoadingScreen, TXT_CDOGS_INITIALIZING_NETWORK_CLIENT, 0.18f);
#ifndef __EMSCRIPTEN__
	if (enet_initialize() != 0)
	{
		LOG(LM_MAIN, LL_ERROR, "An error occurred while initializing ENet.");
		err = EXIT_FAILURE;
		goto bail;
	}
	NetClientInit(&gNetClient, (uint16_t)ConfigGetInt(&gConfig, "ListenPort"));
#endif
#endif

	LoadingScreenDraw(&gLoadingScreen, TXT_CDOGS_INITIALIZING_SOUND_DEVICE, 0.25f);
	SoundInitialize(&gSoundDevice, "sounds");
	if (!gSoundDevice.isInitialised)
	{
		LOG(LM_MAIN, LL_ERROR, "Sound initialization failed!");
	}

	EventInit(&gEventHandlers);
#ifdef CDOGS_SINGLE_LOCAL_PLAYER
	gEventHandlers.LocalInput = LOCAL_INPUT_AUTOMATIC;
#endif
	gEventHandlers.DemoQuitTimer = demoQuitTimer;
#ifndef CDOGS_OFFLINE
	NetServerInit(&gNetServer);
#endif
	LoadingScreenDraw(&gLoadingScreen, TXT_CDOGS_LOADING_CHARACTER_SPRITES, 0.34f);
	CharSpriteClassesInit(&gCharSpriteClasses);

	LoadingScreenDraw(&gLoadingScreen, TXT_CDOGS_LOADING_PARTICLES, 0.42f);
	ParticleClassesInit(&gParticleClasses, "data/particles.json");
	LoadingScreenDraw(&gLoadingScreen, TXT_CDOGS_LOADING_AMMO, 0.5f);
	AmmoInitialize(&gAmmo, "data/ammo.json");
	LoadingScreenDraw(
		&gLoadingScreen, TXT_CDOGS_LOADING_BULLETS_AND_WEAPONS, 0.58f);
	BulletAndWeaponInitialize(
		&gBulletClasses, &gWeaponClasses, "data/bullets.json",
		"data/guns.json");
	LoadingScreenDraw(&gLoadingScreen, TXT_CDOGS_LOADING_CHARACTER_CLASSES, 0.66f);
	CharacterClassesInitialize(
		&gCharacterClasses, "data/character_classes.json");
#ifndef __EMSCRIPTEN__
	LoadingScreenDraw(&gLoadingScreen, TXT_CDOGS_LOADING_PLAYER_TEMPLATES, 0.75f);
	PlayerTemplatesLoad(&gPlayerTemplates, &gCharacterClasses);
#endif
	LoadingScreenDraw(&gLoadingScreen, TXT_CDOGS_LOADING_PICKUPS, 0.86f);
	PickupClassesInit(
		&gPickupClasses, "data/pickups.json", &gAmmo, &gWeaponClasses);
	LoadingScreenDraw(&gLoadingScreen, TXT_CDOGS_LOADING_MAP_OBJECTS, 0.92f);
	MapObjectsInit(
		&gMapObjects, "data/map_objects.json", &gAmmo, &gWeaponClasses);
	CollisionSystemInit(&gCollisionSystem);
	CampaignInit(&gCampaign);
	PlayerDataInit(&gPlayerDatas);

	LoadingScreenDraw(&gLoadingScreen, TXT_CDOGS_LOADING_MAIN_MENU, 1.0f);
	LoopRunner l = LoopRunnerNew();
	LoopRunnerPush(&l, MainMenu(&gGraphicsDevice, &l));
	LoopRunnerPush(
		&l, ScreenLoading(TXT_CDOGS_LOADING_MAIN_MENU, false, NULL, false));
#ifndef CDOGS_OFFLINE
	if (connectAddr.host != 0)
	{
		if (NetClientTryScanAndConnect(&gNetClient, connectAddr.host))
		{
			LoopRunnerPush(&l, ScreenWaitForCampaignDef());
		}
		else
		{
			printf("Failed to connect\n");
		}
	}
	else
#endif
	{
		// Attempt to pre-load campaign if requested
		if (loadCampaign != NULL)
		{
			LOG(LM_MAIN, LL_INFO, TXT_CDOGS_LOADING_CAMPAIGN, loadCampaign);
			gCampaign.Entry.Mode =
				strstr(loadCampaign, "/" CDOGS_DOGFIGHT_DIR "/") != NULL
					? GAME_MODE_DOGFIGHT
					: GAME_MODE_NORMAL;
			CampaignEntry entry;
			if (!CampaignEntryTryLoad(
					&entry, loadCampaign, GAME_MODE_NORMAL) ||
				!CampaignLoad(&gCampaign, &entry))
			{
				LOG(LM_MAIN, LL_ERROR, "Failed to load campaign %s",
					loadCampaign);
			}
		}
		else if (gEventHandlers.DemoQuitTimer > 0)
		{
			LOG(LM_MAIN, LL_INFO, TXT_CDOGS_LOADING_DEMO);
			gCampaign.Entry.Mode = GAME_MODE_QUICK_PLAY;
			if (!CampaignLoad(&gCampaign, &gCampaign.Entry))
			{
				LOG(LM_MAIN, LL_ERROR, "Failed to load demo campaign");
			}
		}
	}
	LOG(LM_MAIN, LL_INFO, TXT_CDOGS_STARTING_GAME);
	LoopRunnerRun(&l);
	LoopRunnerTerminate(&l);

bail:
#ifndef CDOGS_OFFLINE
	NetServerTerminate(&gNetServer);
#endif
	PlayerDataTerminate(&gPlayerDatas);
	MapObjectsTerminate(&gMapObjects);
	PickupClassesTerminate(&gPickupClasses);
	ParticleClassesTerminate(&gParticleClasses);
	AmmoTerminate(&gAmmo);
	WeaponClassesTerminate(&gWeaponClasses);
	BulletTerminate(&gBulletClasses);
	CharacterClassesTerminate(&gCharacterClasses);
	MissionOptionsTerminate(&gMission);
	MapTerminate(&gMap);
#ifndef CDOGS_OFFLINE
	NetClientTerminate(&gNetClient);
	atexit(enet_deinitialize);
#endif
	EventTerminate(&gEventHandlers);
	CampaignTerminate(&gCampaign);
	CollisionSystemTerminate(&gCollisionSystem);

	CharSpriteClassesTerminate(&gCharSpriteClasses);
	PicManagerTerminate(&gPicManager);
	FontTerminate(&gFont);
	TextBoxesTerminate();
	GraphicsTerminate(&gGraphicsDevice);
	AutosaveSave(&gAutosave, GetConfigFilePath(AUTOSAVE_FILE));
	AutosaveTerminate(&gAutosave);
	PlayerTemplatesTerminate(&gPlayerTemplates);
	SoundTerminate(&gSoundDevice, true);
	ConfigDestroy(&gConfig);
	LogTerminate();
	LoadingScreenTerminate(&gLoadingScreen);

	SDLJBN_Quit();
	SDL_Quit();

	return err;
}
