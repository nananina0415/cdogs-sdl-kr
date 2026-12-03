#pragma once

#include <stdbool.h>

#define CMD_LEFT 1
#define CMD_RIGHT 2
#define CMD_UP 4
#define CMD_DOWN 8
#define CMD_BUTTON1 16
#define CMD_BUTTON2 32
#define CMD_MAP 64
#define CMD_ESC 128
#define CMD_GRENADE 256
#define CMD_STRAFE 512

typedef struct
{
	const char *name;
	bool allowSpectating;
	/* 연결된 장치의 유지 버튼과 이번 읽기에만 유효한 명령을 cmd에 담는다. */
	bool (*poll)(int *cmd);
	/* 버튼 안내에 표시할 짧은 이름을 반환한다. */
	const char *(*buttonName)(int cmd);
} PlatformInput;

extern const PlatformInput cdogsPlatformInput;
