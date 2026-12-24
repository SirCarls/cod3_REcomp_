/* [fh-rocket] 2026-12-22 Every weapon the player has gets its own animations (owner: "rockets in finest hour seem to
 * block the screen").
 *
 * What the game does (read from its code): the player's hands move by animations from banks, files such as Lvl_15H.ads. A
 * level names six banks and may swap them while it is played; the table of loaded banks (0x00345EDC) has exactly six
 * places. Taking a weapon up (0x000D14D0) looks for its resting animation in those banks. When it isn't there the game
 * only writes a warning, and the animation of the weapon before goes on.
 *
 * What went wrong: the gun and the eye are placed by the animation. A Panzerschreck held with a rifle's animation puts the
 * eye behind its tube and shield, and they cover the view. It happens wherever the player gets a launcher and none of the
 * six banks holds its animations: levels L_1_3_A, L_1_3_B and L_1_5 have Panzerschrecks but no such bank
 * (weapons_without_animations.py lists them), and a swap can take the bank away from a launcher already carried.
 *
 * What this does: the table is made with a few places more. After each update, each weapon the player carries or whose
 * model is loaded for them is checked: when no loaded bank has its resting animation, the bank from fh_weapon_banks.h is
 * loaded into one of the places added, by the game's own loader. When the weapon in hand was missing its animation and it
 * has come, it is started as taking the weapon up would have. A level's own banks are never touched.
 *
 * Memory: a place added gets its room the first time it is used, as much as the game gives a place by default. */
#include "fh_weapon_animations.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "fh_game_vars.h"           /* fh_game_player, fh_game_call */
#include "fh_weapon_banks.h"        /* WEAPON_BANKS */
#include "recomp_types.h"           /* MEM32: guest memory */
#include "xbox_memory_layout.h"     /* XBOX_PTR, xbox_HeapAlloc */

void fh_lifted_000621B0(void);

/* The player and the weapons */
#define PLAYER_IN_HAND      0x1AE4u
#define PLAYER_CARRIED      0x1B2Cu         /* two weapon numbers, -1 for none */
#define PLAYER_ANIMATIONS   0x284u          /* the system that plays the hands' animations */
#define WEAPONS             39
#define WEAPON_DATA         0x003BE348u
#define WEAPON_DATA_SIZE    0x550u
#define WEAPON_MODEL        0x24u           /* the number its model is loaded by */
#define WEAPON_RESTING      0x28u           /* its resting animation's code, 0 for none */
#define MODEL_PLACES        0x003E1E20u     /* the models loaded or loading for the player */
#define NO_MODEL            ~0u             /* a free place, or a weapon without a model */
#define MODEL_PLACE_COUNT   3u

/* The table of animation banks */
#define BANK_TABLE          0x00345EDCu     /* its address, 0 between levels */
#define BANK_COUNT          0x00345ED8u
#define BANK_SIZE           0x44u
#define BANK_ROOM           0x10u           /* where the bank is loaded */
#define BANK_ROOM_SIZE      0x14u
#define BANK_LOADED         0x1Cu
#define SMALLEST_ROOM       0x800u          /* the least the game sets aside for a place */
#define BANK_HEADER         0x128u          /* a bank's own data, with the heads of its 64 lists of animations */

/* The game's own functions, and where its own calls of them return to */
#define FIND_ANIMATION      0x000629F0u     /* of a bank: (code, &animation, &events), al 1 when it has it */
#define FIND_RETURN         0x0006266Du
#define LOAD_BANK           0x000623D0u     /* (file, code, code, place, position): loaded by the reading thread */
#define LOAD_RETURN         0x0007E214u
#define NEXT_ANIMATION      0x00063650u     /* (blend time): what is started next replaces what plays */
#define NEXT_RETURN         0x000D155Au
#define START_ANIMATION     0x000636F0u     /* (animation, code, 0, events, 0, weight 1, speed 1) */
#define START_RETURN        0x000D158Bu
#define FULL                0x3F800000u     /* 1.0f */

#define ADDED_PLACES        MODEL_PLACE_COUNT   /* never more weapons than the player's models */
#define NO_WEAPON           (-1)

struct added_place {
    uint32_t room;                  /* guest memory, kept from level to level */
    const char *file;               /* the bank loaded or loading, NULL for none */
};

struct weapon_animations {
    struct added_place places[ADDED_PLACES];
    uint32_t level_places;          /* the game's own places, before the ones added */
    uint32_t place_size;            /* the game's room for a place when a level gives none */
    uint32_t scratch;               /* guest memory for what the game's functions are given and answer */
    int waiting;                    /* the weapon in hand whose resting animation hasn't come yet */
};

static struct weapon_animations hands = {.waiting = NO_WEAPON};

/* The scratch memory: the two answers of FIND_ANIMATION, a file's name, the sizes of the places for a new table */
#define SCRATCH_ANIMATION   0x00u
#define SCRATCH_EVENTS      0x04u
#define SCRATCH_FILE        0x10u
#define SCRATCH_FILE_BYTES  0x20u
#define SCRATCH_SIZES       0x30u
#define SCRATCH_BYTES       0x80u

static uint32_t weapon_word(int weapon, uint32_t field)
{
    return MEM32(WEAPON_DATA + WEAPON_DATA_SIZE * (uint32_t)weapon + field);
}

static uint32_t place_entry(uint32_t place)
{
    return MEM32(BANK_TABLE) + BANK_SIZE * place;
}

static int scratch_ready(void)
{
    if (!hands.scratch)
        hands.scratch = xbox_HeapAlloc(SCRATCH_BYTES, 16);
    return hands.scratch != 0;
}

/* 1 when a loaded bank has the weapon's resting animation; its two parts are then in the scratch memory. The game's own
 * search (0x00062630) also looks into banks the reading thread is still writing, so the loaded ones are asked here. */
static int resting_animation_loaded(int weapon)
{
    const uint32_t args[3] = {weapon_word(weapon, WEAPON_RESTING), hands.scratch + SCRATCH_ANIMATION,
                              hands.scratch + SCRATCH_EVENTS};
    uint32_t place, answer;

    for (place = 0; place < MEM32(BANK_COUNT); place++) {
        const uint32_t entry = place_entry(place);

        if (!MEM32(entry + BANK_LOADED))
            continue;
        answer = fh_game_call(FIND_ANIMATION, MEM32(entry + BANK_ROOM), FIND_RETURN, 3, args);
        if (answer != ~0u && (answer & 0xFFu))
            return 1;
    }
    return 0;
}

static const char *bank_file(int weapon)
{
    size_t i;

    for (i = 0; i < sizeof WEAPON_BANKS / sizeof WEAPON_BANKS[0]; i++)
        if (WEAPON_BANKS[i].weapon == weapon)
            return WEAPON_BANKS[i].file;
    return NULL;
}

static int model_loaded_or_loading(int weapon)
{
    const uint32_t model = weapon_word(weapon, WEAPON_MODEL);
    uint32_t i;

    for (i = 0; i < MODEL_PLACE_COUNT && model != NO_MODEL; i++)
        if (MEM32(MODEL_PLACES + 4u * i) == model)
            return 1;
    return 0;
}

static int player_has(uint32_t player, int weapon)
{
    return (int)MEM32(player + PLAYER_IN_HAND) == weapon || (int)MEM32(player + PLAYER_CARRIED) == weapon ||
           (int)MEM32(player + PLAYER_CARRIED + 4u) == weapon || model_loaded_or_loading(weapon);
}

static int same_file(const char *one, const char *other)
{
    return one && other && strcmp(one, other) == 0;
}

static int still_needed(uint32_t player, const char *file)
{
    int weapon;

    for (weapon = 0; weapon < WEAPONS; weapon++)
        if (same_file(bank_file(weapon), file) && player_has(player, weapon))
            return 1;
    return 0;
}

/* The place that has the bank already, or else one whose bank no weapon of the player needs. NULL when there is none. */
static struct added_place *place_for(uint32_t player, const char *file)
{
    struct added_place *free_place = NULL;
    uint32_t i;

    for (i = 0; i < ADDED_PLACES; i++) {
        struct added_place *place = &hands.places[i];

        if (same_file(place->file, file))
            return place;
        /* a place still loading is left alone: the reading thread writes into it */
        if (!free_place && (!place->file || (MEM32(place_entry(hands.level_places + i) + BANK_LOADED) &&
                                             !still_needed(player, place->file))))
            free_place = place;
    }
    return free_place;
}

/* Gives the place its room, the first time ever and again in each level's new table. */
static int give_room(struct added_place *place, uint32_t entry)
{
    if (!place->room) {
        place->room = xbox_HeapAlloc(hands.place_size, 4096);
        if (!place->room) {
            fprintf(stderr, "[fh] weapon animations: no memory for a bank of %u bytes\n", hands.place_size);
            return 0;
        }
    }
    if (MEM32(entry + BANK_ROOM) != place->room) {
        memset((void *)XBOX_PTR(place->room), 0, BANK_HEADER);  /* an empty bank: the loader looks at the old one first */
        MEM32(entry + BANK_ROOM) = place->room;
        MEM32(entry + BANK_ROOM_SIZE) = hands.place_size;
    }
    return 1;
}

static void load_bank(uint32_t player, int weapon, const char *file)
{
    struct added_place *place = place_for(player, file);
    uint32_t number, args[5];

    if (!place || same_file(place->file, file))
        return;
    number = hands.level_places + (uint32_t)(place - hands.places);
    if (!give_room(place, place_entry(number)))
        return;
    snprintf((char *)XBOX_PTR(hands.scratch + SCRATCH_FILE), SCRATCH_FILE_BYTES, "%s", file);
    args[0] = hands.scratch + SCRATCH_FILE;
    args[1] = weapon_word(weapon, WEAPON_RESTING);          /* a code no level's bank has */
    args[2] = 0u;
    args[3] = number;
    args[4] = 0u;
    fh_game_call(LOAD_BANK, 0u, LOAD_RETURN, 5, args);
    place->file = file;
    fprintf(stderr, "[fh] weapon animations: the level's banks have none for weapon %d, loading %s into place %u\n", weapon,
            file, number);
}

/* As 0x000D1548 to 0x000D1586 in the take-up. The two parts are in the scratch memory. */
static void start_resting_animation(uint32_t player, int weapon)
{
    const uint32_t animations = MEM32(player + PLAYER_ANIMATIONS), at_once = 0u;
    const uint32_t args[7] = {MEM32(hands.scratch + SCRATCH_ANIMATION), weapon_word(weapon, WEAPON_RESTING), 0u,
                              MEM32(hands.scratch + SCRATCH_EVENTS), 0u, FULL, FULL};

    if (!animations)
        return;
    fh_game_call(NEXT_ANIMATION, animations, NEXT_RETURN, 1, &at_once);
    fh_game_call(START_ANIMATION, animations, START_RETURN, 7, args);
    fprintf(stderr, "[fh] weapon animations: weapon %d in hand now has its own\n", weapon);
}

void fh_weapon_animations_update(void)
{
    const uint32_t player = fh_game_player();
    int weapon, in_hand;

    if (!player || !MEM32(BANK_TABLE) || !hands.level_places || !scratch_ready())
        return;
    in_hand = (int)MEM32(player + PLAYER_IN_HAND);
    for (weapon = 0; weapon < WEAPONS; weapon++) {
        const char *file = bank_file(weapon);

        if (!file || !player_has(player, weapon))
            continue;
        if (!resting_animation_loaded(weapon)) {
            load_bank(player, weapon, file);
            if (weapon == in_hand)
                hands.waiting = weapon;
        } else if (weapon == in_hand && hands.waiting == weapon) {
            start_resting_animation(player, weapon);
            hands.waiting = NO_WEAPON;
        }
    }
    if (hands.waiting != in_hand)
        hands.waiting = NO_WEAPON;
}

/* The table of banks is made for a level: (places, room for each, sizes of the level or 0). The places added get the least
 * room here, from the level's memory, and their own when they are used. */
void sub_000621B0(void)
{
    const uint32_t places = MEM32(g_esp + 4u), room = MEM32(g_esp + 8u), sizes = MEM32(g_esp + 12u);
    uint32_t i;

    hands.waiting = NO_WEAPON;
    hands.level_places = 0u;
    for (i = 0; i < ADDED_PLACES; i++)
        hands.places[i].file = NULL;
    if (scratch_ready() && SCRATCH_SIZES + 4u * (places + ADDED_PLACES) <= SCRATCH_BYTES) {
        for (i = 0; i < places + ADDED_PLACES; i++)
            MEM32(hands.scratch + SCRATCH_SIZES + 4u * i) =
                i >= places ? SMALLEST_ROOM : sizes ? MEM32(sizes + 4u * i) : room;
        MEM32(g_esp + 4u) = places + ADDED_PLACES;
        MEM32(g_esp + 12u) = hands.scratch + SCRATCH_SIZES;
        hands.level_places = places;
        hands.place_size = room;
    }
    fh_lifted_000621B0();
}
