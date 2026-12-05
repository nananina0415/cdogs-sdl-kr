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

    Copyright (c) 2013-2016, Cong Xu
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
#include "gamedata.h"
#include <cdogs/text_catalog.h>

#include <assert.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <ctype.h>

#include <tinydir/tinydir.h>

#include "actors.h"
#include "config.h"
#include "defs.h"
#include "keyboard.h"
#include "log.h"
#include "map_wolf.h"
#include "music.h"
#include "objs.h"
#include "pickup.h"
#include "player_template.h"
#include "quick_play.h"
#include <cdogs/sys_config.h>
#include "utils.h"

Campaign gCampaign;

struct MissionOptions gMission;

struct SongDef *gGameSongs = NULL;
struct SongDef *gMenuSongs = NULL;


struct CampaignLoadTask
{
	Campaign *Campaign;
	MapWolfLoadTask *Wolf;
	MapArchiveLoadTask *Archive;
	LoadStepResult Result;
	char Path[CDOGS_PATH_MAX];
	bool QuickPlay;
};

CampaignLoadTask *CampaignLoadStart(Campaign *co, const CampaignEntry *entry)
{
	CASSERT(!co->IsLoaded, "loading campaign without unloading last one");
	CampaignLoadTask *task;
	CCALLOC(task, sizeof *task);
	task->Campaign = co;
	task->QuickPlay = entry->Mode == GAME_MODE_QUICK_PLAY;
	if (!task->QuickPlay)
	{
		GetDataFilePath(task->Path, entry->Path);
	}
	CampaignEntry loadedEntry;
	CampaignEntryCopy(&loadedEntry, entry);
	loadedEntry.Mode = co->Entry.Mode;
	CampaignEntryTerminate(&co->Entry);
	co->Entry = loadedEntry;
	CampaignSettingTerminate(&co->Setting);
	CampaignSettingInit(&co->Setting);

	if (!task->QuickPlay)
	{
		char directory[CDOGS_PATH_MAX];
		const int spearMission = MapArchiveIsPath(task->Path) ? 0 :
			MapWolfPath(task->Path, directory);
		if (spearMission)
		{
			task->Wolf = MapWolfLoadStart(directory, spearMission, &co->Setting);
		}
		else if (MapArchiveIsPath(task->Path))
		{
			task->Archive = MapArchiveLoadStart(task->Path, &co->Setting);
		}
	}
	return task;
}

LoadStepResult CampaignLoadStep(CampaignLoadTask *task)
{
	Campaign *co = task->Campaign;
	if (task->Result != LOAD_STEP_PENDING)
	{
		return task->Result;
	}
	LoadStepResult result = LOAD_STEP_READY;
	if (task->Wolf)
	{
		result = MapWolfLoadStep(task->Wolf);
	}
	else if (task->Archive)
	{
		result = MapArchiveLoadStep(task->Archive);
	}
	else if (task->QuickPlay)
	{
		SetupQuickPlayCampaign(&co->Setting, false);
	}
	else if (MapNewLoad(task->Path, &co->Setting) != 0)
	{
		result = LOAD_STEP_FAILED;
	}

	if (result == LOAD_STEP_PENDING)
	{
		return result;
	}
	if (result == LOAD_STEP_FAILED || co->Setting.Missions.size == 0)
	{
		LOG(LM_MAIN, LL_ERROR, "failed to load playable campaign %s", task->Path);
		task->Result = LOAD_STEP_FAILED;
		return task->Result;
	}
	co->IsLoaded = true;
	LOG(LM_MAIN, LL_INFO, "loaded campaign/dogfight");
	task->Result = LOAD_STEP_READY;
	return task->Result;
}

void CampaignLoadEnd(CampaignLoadTask *task)
{
	if (task)
	{
		MapWolfLoadEnd(task->Wolf);
		MapArchiveLoadEnd(task->Archive);
		if (!task->Campaign->IsLoaded)
		{
			CampaignSettingTerminateAll(&task->Campaign->Setting);
			CampaignUnload(task->Campaign);
		}
		CFREE(task);
	}
}

bool CampaignLoad(Campaign *co, const CampaignEntry *entry)
{
	CampaignLoadTask *task = CampaignLoadStart(co, entry);
	LoadStepResult result;
	do
	{
		result = CampaignLoadStep(task);
	} while (result == LOAD_STEP_PENDING);
	CampaignLoadEnd(task);
	return result == LOAD_STEP_READY;
}
void CampaignUnload(Campaign *co)
{
	co->MissionIndex = 0;
	co->IsLoaded = false;
	co->IsClient = false;	// TODO: select is client from menu
	co->OptionsSet = false;
	co->IsComplete = false;
	gCampaign.IsQuit = false;
	CampaignEntryTerminate(&co->Entry);
}

void MissionOptionsInit(struct MissionOptions *mo)
{
	memset(mo, 0, sizeof *mo);
	CArrayInit(&mo->Weapons, sizeof(WeaponClass *));
}
void MissionOptionsTerminate(struct MissionOptions *mo)
{
	ActorsTerminate();
	ObjsTerminate();
	MobObjsTerminate();
	PickupsTerminate();
	ParticlesTerminate(&gParticles);
	WatchesTerminate();
	CA_FOREACH(PlayerData, p, gPlayerDatas)
		p->ActorUID = -1;
	CA_FOREACH_END()
	gMission.HasStarted = false;
	gMission.HasBegun = false;
	CArrayTerminate(&mo->Weapons);

	memset(mo, 0, sizeof *mo);
}
