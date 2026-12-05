/*
	C-Dogs SDL
	A port of the legendary (and fun) action/arcade cdogs.

	Copyright (c) 2014-2017, 2020-2021 Cong Xu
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
#include "actor_placement.h"

#include "actors.h"
#include "ai_utils.h"
#include "game_events.h"
#include "gamedata.h"
#include "handle_game_events.h"
#include "log.h"

static struct vec2 FindPlayerTile(
	const Map *map, const struct vec2 nearPos, const bool allowAllTiles,
	const bool requireClearPath)
{
	struct vec2 best = svec2_zero();
	float distance = INFINITY;
	RECT_FOREACH(Rect2iNew(svec2i_zero(), map->Size))
	const struct vec2 pos = Vec2CenterOfTile(_v);
	const float nextDistance = CHEBYSHEV_DISTANCE(pos.x, pos.y, nearPos.x, nearPos.y);
	if (nextDistance < distance && TileCanWalk(MapGetTile(map, _v)) &&
		MapIsPosOKForPlayer(map, pos, allowAllTiles) &&
		(!requireClearPath || AIHasClearPath(nearPos, pos, true)))
	{
		best = pos;
		distance = nextDistance;
	}
	RECT_FOREACH_END()
	return best;
}

static struct vec2 PlacePlayerSimple(const Map *map)
{
	const int halfMap =
		MAX(map->Size.x * TILE_WIDTH, map->Size.y * TILE_HEIGHT) / 2;
	int attemptsAwayFromExits = 0;

	struct vec2 pos = svec2_zero();
	bool ok = false;
	for (int j = 0; j < 128 && !ok; j++)
	{
		pos = MapGetRandomPos(map);
		ok = MapIsPosOKForPlayer(map, pos, false);
		if (!ok)
			continue;
		if (attemptsAwayFromExits < 100)
		{
			attemptsAwayFromExits++;
			// Try to place at least half the map away from any exits
			for (int i = 0; i < (int)map->exits.size; i++)
			{
				const struct vec2 exitPos = MapGetExitPos(map, i);
				if (fabsf(pos.x - exitPos.x) > halfMap &&
					fabsf(pos.y - exitPos.y) > halfMap)
				{
					ok = false;
					break;
				}
			}
		}
	}
	return ok ? pos : FindPlayerTile(map, pos, false, false);
}

static struct vec2 PlaceActorNear(
	const Map *map, const struct vec2 nearPos, const bool allowAllTiles)
{
	// Try a concentric rhombus pattern, clockwise from right
	// That is, start by checking right, below, left, above,
	// then continue with radius 2 right, below-right, below, below-left...
	// (start from S:)
	//      4
	//  9 3 S 1 5
	//    8 2 6
	//      7
#define TRY_LOCATION()                                                        \
	pos = svec2_add(nearPos, svec2(dx, dy));                                  \
	if (MapIsPosOKForPlayer(map, pos, allowAllTiles))                         \
	{                                                                         \
		return pos;                                                \
	}
	float dx = 0;
	float dy = 0;
	struct vec2 pos;
	TRY_LOCATION();
	const int radiusStep = 12;
	// 가까운 위치는 픽셀 단위로 검사하고, 그 밖은 타일 중심을 검사한다.
	for (int radius = radiusStep; radius <= 2 * MAX(TILE_WIDTH, TILE_HEIGHT);
		radius += radiusStep)
	{
		// Going from right to below
		for (dx = radius, dy = 0; dy < radius; dx--, dy++)
		{
			TRY_LOCATION();
		}
		// below to left
		for (dx = 0, dy = radius; dy > 0; dx--, dy--)
		{
			TRY_LOCATION();
		}
		// left to above
		for (dx = -radius, dy = 0; dx < 0; dx++, dy--)
		{
			TRY_LOCATION();
		}
		// above to right
		for (dx = 0, dy = -radius; dy < 0; dx++, dy++)
		{
			TRY_LOCATION();
		}
	}
#undef TRY_LOCATION
	return FindPlayerTile(map, nearPos, allowAllTiles, false);
}

static struct vec2 FindClearActorTile(
	const Map *map, const PlacementAccessFlags access)
{
	RECT_FOREACH(Rect2iNew(svec2i_zero(), map->Size))
	if (!TileCanWalk(MapGetTile(map, _v))) continue;
	const struct vec2 pos = Vec2CenterOfTile(_v);
	const bool locked = MapPosIsInLockedRoom(map, pos);
	if ((access == PLACEMENT_ACCESS_LOCKED && !locked) ||
		(access == PLACEMENT_ACCESS_NOT_LOCKED && locked))
	{
		continue;
	}
	if (MapIsTileAreaClear(map, pos, svec2i(ACTOR_W, ACTOR_H))) return pos;
	RECT_FOREACH_END()
	return svec2_zero();
}

static bool TryPlaceOneAwayFromPlayers(
	const Map *map, const struct vec2 pos, void *data);
struct vec2 PlaceAwayFromPlayers(
	const Map *map, const bool giveUp, const PlacementAccessFlags paFlags)
{
	struct vec2 out;
	if (MapPlaceRandomPos(map, paFlags, TryPlaceOneAwayFromPlayers, &out))
	{
		return out;
	}

	// Keep trying, but this time try spawning anywhere,
	// even close to player
	for (int i = 0; i < 100; i++)
	{
		const struct vec2 pos = MapGetRandomPos(map);
		const bool locked = MapPosIsInLockedRoom(map, pos);
		if ((paFlags != PLACEMENT_ACCESS_LOCKED || !MapHasLockedRooms(map) || locked) &&
			(paFlags != PLACEMENT_ACCESS_NOT_LOCKED || !locked) &&
			MapIsTileAreaClear(map, pos, svec2i(ACTOR_W, ACTOR_H)))
		{
			return pos;
		}
	}

	if (giveUp) return svec2_zero();
	const struct vec2 pos = FindClearActorTile(map, paFlags);
	return svec2_is_zero(pos) && paFlags == PLACEMENT_ACCESS_LOCKED ?
		FindClearActorTile(map, PLACEMENT_ACCESS_NOT_LOCKED) : pos;
}
static bool TryPlaceOneAwayFromPlayers(
	const Map *map, const struct vec2 pos, void *data)
{
	struct vec2 *out = data;
	// Try spawning out of players' sights
	*out = pos;

	const TActor *closestPlayer = AIGetClosestPlayer(pos);
	if ((closestPlayer == NULL || CHEBYSHEV_DISTANCE(
									  pos.x, pos.y, closestPlayer->Pos.x,
									  closestPlayer->Pos.y) >= 150) &&
		MapIsTileAreaClear(map, pos, svec2i(ACTOR_W, ACTOR_H)))
	{
		*out = pos;
		return true;
	}
	return false;
}

struct vec2 PlacePrisoner(const Map *map)
{
	return PlaceAwayFromPlayers(map, false, PLACEMENT_ACCESS_LOCKED);
}

static struct vec2 FindPlayerSpawn(
	const Map *map, const PlayerData *player, const struct vec2 firstPos)
{
	if (IsPVP(gCampaign.Entry.Mode))
	{
		const struct vec2 pos = PlaceAwayFromPlayers(map, false, PLACEMENT_ACCESS_ANY);
		const PlayerData *human = IsPlayerHuman(player) ? NULL :
			GetFirstPlayer(true, true, true);
		if (human && IsPlayerAlive(human))
		{
			const TActor *actor = ActorGetByUID(human->ActorUID);
			if (svec2_is_zero(pos) || !AIHasPath(actor->Pos, pos, true))
			{
				// 봇이 플레이어와 왕래할 수 있는 위치에서 대전을 시작한다.
				const struct vec2 reachable = FindPlayerTile(map, actor->Pos, true, true);
				if (!svec2_is_zero(reachable))
				{
					return reachable;
				}
			}
		}
		return pos;
	}
	if (
		ConfigGetEnum(&gConfig, "Interface.Splitscreen") ==
			SPLITSCREEN_NEVER &&
		!svec2_is_zero(firstPos))
	{
		// If never split screen, try to place players near the first player
		return PlaceActorNear(map, firstPos, true);
	}
	if (!svec2i_is_zero(map->start))
	{
		// place players near the start point
		const struct vec2 startPoint = Vec2CenterOfTile(map->start);
		return PlaceActorNear(map, startPoint, true);
	}
	return PlacePlayerSimple(map);
}

static struct vec2 QueuePlayerSpawn(
	const PlayerData *p, const struct vec2 pos, const bool pumpEvents)
{
	if (svec2_is_zero(pos))
	{
		LOG(LM_MAP, LL_WARN, "No valid spawn for player %d", p->UID);
		return pos;
	}
	GameEvent e = GameEventNewActorAdd(pos, &p->Char, p);
	e.u.ActorAdd.Direction = DIRECTION_DOWN;
	e.u.ActorAdd.PlayerUID = p->UID;
	Ammo2Net(&e.u.ActorAdd.Ammo_count, e.u.ActorAdd.Ammo, &p->ammo);
	GameEventsEnqueue(&gGameEvents, e);

	if (pumpEvents)
	{
		// Process the events that actually place the players
		HandleGameEvents(&gGameEvents, NULL, NULL, NULL, NULL);
	}

	return NetToVec2(e.u.ActorAdd.Pos);
}

struct vec2 PlacePlayer(
	const Map *map, const PlayerData *p, const struct vec2 firstPos,
	const bool pumpEvents)
{
	return QueuePlayerSpawn(p, FindPlayerSpawn(map, p, firstPos), pumpEvents);
}

bool RespawnPlayer(const Map *map, const PlayerData *p, const struct vec2 deathPos)
{
	const TActor *closest = AIGetClosestPlayer(deathPos);
	struct vec2 pos = FindPlayerSpawn(map, p, closest ? closest->Pos : svec2_zero());
	if (svec2_is_zero(pos))
		pos = PlaceActorNear(map, deathPos, true);
	return !svec2_is_zero(QueuePlayerSpawn(p, pos, false));
}

void PlayerExhaustSpawnLives(const PlayerData *p)
{
	GameEvent e = GameEventNew(GAME_EVENT_PLAYER_DATA);
	e.u.PlayerData = NMakePlayerData(p);
	e.u.PlayerData.Lives = 0;
	GameEventsEnqueue(&gGameEvents, e);
}
