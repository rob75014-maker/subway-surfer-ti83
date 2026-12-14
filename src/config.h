#ifndef CONFIG_H
#define CONFIG_H

#include <stdint.h>

/* Identifiant AppVar (max 8 caracteres alphanumeriques) */
#define SAVE_APPVAR_NAME "SUBWAYS"
#define SAVE_MAGIC       0x53554231UL

/* Dimensions ecran TI-83 Premium CE */
#define SCREEN_W         320
#define SCREEN_H         240
#define HORIZON_Y        58
#define PLAYER_GROUND_Y  194

/* Indices fixes de la palette (Viaduc Ensoleillé) */
#define COL_TRANSPARENT  0
#define COL_SKY          1
#define COL_HORIZON      2
#define COL_BALLAST      3
#define COL_RAIL         4
#define COL_SLEEPER      5
#define COL_PLAYER_MAIN  6
#define COL_PLAYER_ACC   7
#define COL_SKIN         8
#define COL_TRAIN_BODY   9
#define COL_TRAIN_STRIPE 10
#define COL_TRAIN_WIN    11
#define COL_BARRIER      12
#define COL_COIN         13
#define COL_POWERUP      14
#define COL_TEXT         15

/* Physique & Equilibrage (virgule fixe 8.8 a ~30 FPS) */
#define CFG_START_SPEED_FP   1109
#define CFG_MAX_SPEED_FP     2517
#define CFG_ACCEL_FP         1
#define CFG_JUMP_VEL_FP      2688
#define CFG_GRAVITY_FP       313
#define CFG_ROLL_FRAMES      19
#define CFG_TRAIN_DENSITY    65
#define CFG_COIN_DENSITY     80
#define CFG_POWERUP_CHANCE   12
#define CFG_START_BOARDS     2

/* Types de cellules dans les motifs a 3 voies */
#define CELL_EMPTY           0
#define CELL_COIN            1
#define CELL_BARRIER_LOW     2
#define CELL_BARRIER_HIGH    3
#define CELL_TRAIN_STATIC    4
#define CELL_TRAIN_FAST      5
#define CELL_POWERUP         6
#define CELL_RAMP            7

#define NUM_PATTERNS         6
#define PATTERN_ROWS         6
#define NUM_LANES            3

static const uint8_t TRACK_PATTERNS[NUM_PATTERNS][PATTERN_ROWS][NUM_LANES] = {
    /* Montée sur Toit de Rame */
    {
        { 7, 1, 0 },
        { 4, 1, 2 },
        { 4, 0, 1 },
        { 4, 3, 1 },
        { 0, 1, 4 },
        { 1, 1, 0 }
    },
    /* Saut Inter-Trains */
    {
        { 0, 7, 1 },
        { 2, 4, 1 },
        { 1, 4, 5 },
        { 1, 0, 4 },
        { 7, 1, 4 },
        { 4, 1, 0 }
    },
    /* Chantier & Slalom */
    {
        { 2, 1, 2 },
        { 1, 3, 1 },
        { 0, 1, 4 },
        { 2, 1, 4 },
        { 1, 6, 0 },
        { 1, 2, 1 }
    },
    /* Voie Express & Pièces */
    {
        { 5, 1, 0 },
        { 0, 1, 5 },
        { 1, 2, 0 },
        { 1, 0, 7 },
        { 3, 1, 4 },
        { 1, 1, 4 }
    },
    /* Rames en Quinconce */
    {
        { 4, 1, 4 },
        { 4, 2, 4 },
        { 0, 1, 0 },
        { 1, 7, 1 },
        { 2, 4, 2 },
        { 0, 4, 1 }
    },
    /* Ligne Rapide & Bonus */
    {
        { 1, 3, 1 },
        { 1, 6, 1 },
        { 4, 1, 2 },
        { 4, 1, 1 },
        { 0, 5, 1 },
        { 1, 0, 1 }
    }
};

#endif /* CONFIG_H */
