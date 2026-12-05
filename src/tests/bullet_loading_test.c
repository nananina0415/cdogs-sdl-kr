#define SDL_MAIN_HANDLED

#include <stdio.h>
#include <stdlib.h>

#include <cdogs/bullet_class.h>
#include <cdogs/weapon_class.h>

int main(void)
{
	const char *scenario = "탄환 파일을 정리한 뒤에도 적중 시 사용할 무기를 연결한다";
	char json[] =
		"{\"Version\":5,\"Bullets\":[{\"Name\":\"round\","
		"\"HitGuns\":[\"impact\"]}]}";
	json_t *root = NULL;
	if (json_parse_document(&root, json) != JSON_OK)
	{
		fprintf(stderr, "%s: 탄환 파일 읽기 실패\n", scenario);
		return EXIT_FAILURE;
	}

	BulletClasses bullets;
	BulletInitialize(&bullets);
	BulletLoadJSON(&bullets, &bullets.CustomClasses, &root);
	if (root != NULL)
	{
		fprintf(stderr, "%s: 파일의 소유권을 넘겨받지 못함\n", scenario);
		return EXIT_FAILURE;
	}
	json_free_value(&root);

	WeaponClassesInitialize(&gWeaponClasses);
	const WeaponClass impact = {.name = "impact"};
	const WeaponClass *registered =
		CArrayPushBack(&gWeaponClasses.CustomGuns, &impact);
	BulletLoadWeapons(&bullets);

	const BulletClass *bullet = bullets.CustomClasses.size == 1 ?
		CArrayGet(&bullets.CustomClasses, 0) : NULL;
	const bool linked = bullet && bullet->HitGuns.size == 1 &&
		*(const WeaponClass **)CArrayGet(&bullet->HitGuns, 0) == registered;
	BulletTerminate(&bullets);
	CArrayTerminate(&gWeaponClasses.CustomGuns);
	CArrayTerminate(&gWeaponClasses.Guns);
	if (!linked)
	{
		fprintf(stderr, "%s: 등록된 적중 무기를 찾지 못함\n", scenario);
		return EXIT_FAILURE;
	}
	return EXIT_SUCCESS;
}
