/*
hud_style.h - what the client library and the menu library tell each other about a styled HUD

The menu library reads huds/<name>.txt and draws the HUD, the client library knows the health, weapons and so on.
The same file is in hlsdk-portable/common and in mainui. Change HUDSTYLE_VERSION when something here changes.
*/
#ifndef HUD_STYLE_H
#define HUD_STYLE_H

#define HUDSTYLE_VERSION 1

// parts of the original HUD that a style can replace
#define HUDPART_HEALTH      ( 1 << 0 )
#define HUDPART_ARMOR       ( 1 << 1 )
#define HUDPART_AMMO        ( 1 << 2 )
#define HUDPART_FLASHLIGHT  ( 1 << 3 )
#define HUDPART_WEAPONS     ( 1 << 4 )
#define HUDPART_PICKUPS     ( 1 << 5 )
#define HUDPART_DAMAGE      ( 1 << 6 )
#define HUDPART_PAIN        ( 1 << 7 )
#define HUDPART_CROSSHAIR   ( 1 << 8 )
#define HUDPART_TRAIN       ( 1 << 9 )

typedef struct hudSprite_s
{
	int handle; // 0 - there is no picture
	int left, top, right, bottom;
} hudSprite_t;

typedef struct hudWeapon_s
{
	char name[64]; // weapon_9mmhandgun
	int slot;
	int clip, maxClip;   // -1 - doesn't have one
	int ammo, maxAmmo;
	int ammo2, maxAmmo2;
	int empty;           // no ammo at all
	int selected;        // in the weapon list
	int current;         // in the hand
	hudSprite_t icon, activeIcon, ammoIcon, ammo2Icon;
} hudWeapon_t;

typedef struct hudPickup_s
{
	char name[64];
	int count;
	int empty;
	float left; // seconds until it disappears
	hudSprite_t icon;
} hudPickup_t;

#define HUDSTYLE_MAX_WEAPONS 32
#define HUDSTYLE_MAX_PICKUPS 12

typedef struct hudState_s
{
	int size;
	float time, frametime;
	float viewangles[3];
	float speed;
	int hidden; // HIDEHUD_ bits
	int suit, dead, zoomed, multiplayer, onTarget;
	int health, armor;
	int flashlight, flashlightOn;
	int train;
	int damage;    // icons, in the order of the dmg_ sprites
	float pain[4]; // front, right, back, left
	int selecting; // the weapon list is open

	int numWeapons;
	hudWeapon_t weapons[HUDSTYLE_MAX_WEAPONS]; // sorted by slot
	int numPickups;
	hudPickup_t pickups[HUDSTYLE_MAX_PICKUPS];

	hudSprite_t crosshair;
	int (*GetSprite)( const char *name, hudSprite_t *sprite ); // from sprites/hud.txt
} hudState_t;

typedef struct hudStyle_s
{
	int version;
	int (*Parts)( void );        // HUDPART_ bits that must not be drawn by the client, -1 when no style is used
	int (*Color)( int low );     // 0xRRGGBB for the original parts, -1 for the usual color
	void (*Draw)( const hudState_t *state );
} hudStyle_t;

#endif // HUD_STYLE_H
