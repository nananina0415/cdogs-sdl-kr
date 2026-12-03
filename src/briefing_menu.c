#include "briefing_menu.h"
#include <cdogs/text.h>

static void BriefingMenuDraw(
	const menu_t *menu, GraphicsDevice *g, const struct vec2i pos,
	const struct vec2i size, const void *data);
static int BriefingMenuInput(int cmd, void *data);

menu_t *MenuCreateBriefing(const char *name, MissionBriefingMenuData *data,
    const struct MissionOptions *m)
{
  menu_t *menu = MenuCreate(name, MENU_TYPE_CUSTOM);
  menu->u.customData.displayFunc = BriefingMenuDraw;
  menu->u.customData.inputFunc = BriefingMenuInput;

  const int w = data->g->cachedConfig.Res.x;
  const int h = data->g->cachedConfig.Res.y;
  const int y = h / 4;
	CCALLOC(data->bData, sizeof *(data->bData));
  
  // Title
  if (m->missionData->Title)
  {
    MissionBriefingTitle(data->bData, m, y);
  }

  MissionBriefingDescription(data->bData, m, w, h, y);

  data->bData->MissionOptions = m;
  menu->u.customData.data = (void*)data;

  return menu;
}

static int BriefingMenuInput(int cmd, void *data) {
  (void)data;
  if (cmd == CMD_BUTTON1 || cmd == CMD_BUTTON2) {
    return 1;
  }
  return 0;
}
static void BriefingMenuDraw(
	const menu_t *menu, GraphicsDevice *g, const struct vec2i pos,
	const struct vec2i size, const void *data) {
  (void)menu;(void)g;(void)pos;(void)size;
  const MissionBriefingMenuData *mData = data;
  const int language = ConfigGetEnum(&gConfig, "Interface.Language");
  const struct vec2i res = mData->g->cachedConfig.Res;
  MissionBriefingData *briefing = mData->bData;
  if (language != briefing->Language || res.x != briefing->Size.x ||
      res.y != briefing->Size.y)
  {
    const struct MissionOptions *m = briefing->MissionOptions;
    if (m->missionData->Title)
    {
      CFREE(briefing->Title);
      MissionBriefingTitle(briefing, m, res.y / 4);
    }
    CFREE(briefing->Description);
    MissionBriefingDescription(briefing, m, res.x, res.y, res.y / 4);
  }
  FontStr(briefing->Description, briefing->DescriptionPos);
  MissionBriefingDrawData(briefing);
}
