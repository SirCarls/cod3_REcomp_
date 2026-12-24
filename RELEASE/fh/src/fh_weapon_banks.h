/* Written by fh/tools/weapon_animation_banks.py from the disc: don't edit by hand.
 * For each weapon, the animation bank that holds the player's animations for it. */
#ifndef FH_WEAPON_BANKS_H
#define FH_WEAPON_BANKS_H

struct weapon_bank {
    int weapon;
    const char *file;
};

static const struct weapon_bank WEAPON_BANKS[] = {
    { 1, "Lvl_15H.ads"},   /* Panzershreck: 14 of its 14 animations, 569 KB */
    { 2, "Lvl_35K.ads"},   /* BAR: 14 of its 15 animations, 748 KB */
    { 3, "Lvl_21D.ads"},   /* -: 19 of its 19 animations, 415 KB */
    { 4, "Lvl_15E.ads"},   /* DP: 19 of its 19 animations, 841 KB */
    { 5, "Lvl_35F.ads"},   /* -: 19 of its 19 animations, 498 KB */
    { 6, "Lvl_31X.ads"},   /* -: 19 of its 19 animations, 874 KB */
    { 7, "Lvl_21D.ads"},   /* MP40: 15 of its 15 animations, 415 KB */
    { 8, "Lvl_15E.ads"},   /* PPSH: 15 of its 15 animations, 841 KB */
    { 9, "Lvl_21D.ads"},   /* -: 15 of its 15 animations, 415 KB */
    {10, "Lvl_34D.ads"},   /* -: 15 of its 15 animations, 571 KB */
    {12, "Lvl_21D.ads"},   /* -: 15 of its 15 animations, 415 KB */
    {13, "Lvl_35K.ads"},   /* G43: 16 of its 16 animations, 748 KB */
    {14, "Lvl_12D.ads"},   /* Mosin Nagant: 18 of its 18 animations, 888 KB */
    {15, "Lvl_35K.ads"},   /* M1 Garand: 15 of its 15 animations, 748 KB */
    {16, "Lvl_21D.ads"},   /* Kar98: 15 of its 15 animations, 415 KB */
    {17, "Lvl_12D.ads"},   /* Nagant with scope: 19 of its 19 animations, 888 KB */
    {18, "Lvl_21D.ads"},   /* Springfield: 13 of its 13 animations, 415 KB */
    {29, "Lvl_15D.ads"},   /* T34's gun: 2 of its 2 animations, 765 KB */
    {30, "Lvl_15D.ads"},   /* -: 2 of its 2 animations, 765 KB */
    {35, "Lvl_34D.ads"},   /* Sherman's gun: 2 of its 2 animations, 571 KB */
    {37, "Lvl_33D.ads"},   /* -: 15 of its 15 animations, 942 KB */
};

#endif
