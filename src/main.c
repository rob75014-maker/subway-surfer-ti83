/*
 * SUBWAYS — Subway Surfer pour TI-83 Premium CE Python Edition
 * Toolchain : CEdev (graphx + keypadc + fileioc)
 * Genere par Subway CE Studio
 */

#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include <sys/rtc.h>
#include <sys/timers.h>
#include <graphx.h>
#include <keypadc.h>
#include <fileioc.h>

#include "config.h"
#include "gfx/gfx.h"

#define MAX_ENTITIES 64
#define Z_SPAWN_FP   (256 * 100)  /* Profondeur lointaine (100.0) */
#define Z_PLAYER_FP  (256 * 14)   /* Plan du joueur (14.0) */
#define ROOF_Y       38
#define TRAIN_LEN_FP (23 * 256)
#define RAMP_LEN_FP  (22 * 256)

typedef enum {
    STATE_MENU = 0,
    STATE_PLAYING,
    STATE_PAUSED,
    STATE_PAUSED_CLEAN,
    STATE_GAMEOVER
} GameState;

typedef enum {
    ENT_NONE = 0,
    ENT_COIN,
    ENT_BARRIER_LOW,
    ENT_BARRIER_HIGH,
    ENT_TRAIN_STATIC,
    ENT_TRAIN_FAST,
    ENT_RAMP,
    ENT_JETPACK,
    ENT_MAGNET,
    ENT_HOVERBOARD,
    ENT_SNEAKERS,
    ENT_MULTIPLIER,
    ENT_MYSTERY_BOX
} EntityType;

typedef struct {
    bool active;
    EntityType type;
    int8_t lane;      /* 0 = gauche, 1 = centre, 2 = droite */
    int32_t z_fp;     /* Distance vers l'horizon en 8.8 */
    int16_t wy;       /* Altitude monde (0 = sol, 38 = toit de train) */
} Entity;

typedef struct {
    uint32_t magic;
    uint32_t high_score;
    uint32_t total_coins;
    uint32_t best_distance;
    uint16_t runs_count;
    uint8_t  hoverboards;
} AppVarSave;

static Entity entities[MAX_ENTITIES];
static AppVarSave save_data;

/* Etat du joueur & camera dynamique */
static const int24_t LANE_WX[3] = { -38, 0, 38 };
static int8_t  player_lane = 1;
static int8_t  prev_lane = 1;
static int32_t player_x_fp = 0;   /* Position monde X en 8.8 (-38..+38) */
static int32_t player_y_fp = 0;   /* Hauteur au-dessus du sol (>= 0) */
static int32_t player_vy_fp = 0;
static int16_t current_support_y = 0;
static int32_t cam_x_fp = 0;
static int32_t cam_y_fp = 62 * 256;
static uint8_t roll_timer = 0;
static uint8_t lane_switch_frames = 0;
static uint8_t stumble_frames = 0;
static uint8_t side_grace_frames = 0;
static uint8_t anim_tick = 0;
static uint8_t player_skin = 0;   /* 0=Jake, 1=Tricky, 2=Fresh (Touches 1..3) */
static uint8_t cam_mode = 0;      /* 0=Dynamique, 1=Basse 3D, 2=Panoramique (Touche 8) */
static bool    alt_mood = false;  /* Ambiance ciel alternee (Touche 7) */
static uint8_t pause_cursor = 0;  /* Ligne active dans le menu pause (0..3) */

/* Etat de la partie */
static GameState game_state = STATE_MENU;
static uint32_t  score = 0;
static uint32_t  run_coins = 0;
static uint32_t  distance_m = 0;
static int32_t   speed_fp = CFG_START_SPEED_FP;
static int32_t   speed_offset_fp = 0;
static int32_t   sleeper_offset = 0;
static int32_t   spawn_accum_fp = 0;
static uint8_t   pattern_idx = 0;
static uint8_t   pattern_row = 0;
static uint8_t   last_spawn_row[3] = { 0, 0, 0 };
static bool      new_record = false;

/* Bonus actifs (en frames a ~30 FPS) */
static uint16_t jetpack_frames = 0;
static uint16_t magnet_frames = 0;
static uint16_t board_frames = 0;
static uint16_t sneakers_frames = 0;
static uint16_t mult_frames = 0;
static uint8_t  invincible_frames = 0;
static uint8_t  boards_stock = CFG_START_BOARDS;

/* Banniere claire de ramassage d'objet / touche rapide */
static uint8_t toast_frames = 0;
static char    toast_title[28] = "";
static char    toast_sub[32] = "";
static uint8_t toast_color = COL_COIN;

static void set_toast(const char *title, const char *sub, uint8_t col) {
    strncpy(toast_title, title, sizeof(toast_title) - 1);
    toast_title[sizeof(toast_title) - 1] = '\0';
    strncpy(toast_sub, sub, sizeof(toast_sub) - 1);
    toast_sub[sizeof(toast_sub) - 1] = '\0';
    toast_color = col;
    toast_frames = 68;
}

/* Gestion AppVar via fileioc */
static void load_appvar(void) {
    uint8_t slot;
    memset(&save_data, 0, sizeof(AppVarSave));
    save_data.magic = SAVE_MAGIC;
    save_data.hoverboards = CFG_START_BOARDS;

    slot = ti_Open(SAVE_APPVAR_NAME, "r");
    if (slot) {
        AppVarSave temp;
        if (ti_Read(&temp, sizeof(AppVarSave), 1, slot) == 1 && temp.magic == SAVE_MAGIC) {
            save_data = temp;
        }
        ti_Close(slot);
    }
}

static void save_appvar(void) {
    uint8_t slot = ti_Open(SAVE_APPVAR_NAME, "w");
    if (slot) {
        ti_Write(&save_data, sizeof(AppVarSave), 1, slot);
        ti_SetArchiveStatus(true, slot);
        ti_Close(slot);
    }
}

/* Projection perspective 1/Z -> ecran 320x240 avec camera dynamique */
static int24_t proj_x(int24_t wx, int32_t z_fp) {
    int32_t z = z_fp / 256;
    int32_t cam_x = cam_x_fp / 256;
    if (z < 5) z = 5;
    return 160 + (int24_t)(((wx - cam_x) * 28) / z);
}

static int24_t proj_y(int24_t wy, int32_t z_fp) {
    int32_t z = z_fp / 256;
    int32_t cam_y = cam_y_fp / 256;
    int24_t horizon = HORIZON_Y + (int24_t)((cam_y - 62) / 4);
    if (z < 5) z = 5;
    return horizon + (int24_t)(((cam_y - wy) * 28) / z);
}

static void clear_entities(void) {
    uint8_t i;
    for (i = 0; i < MAX_ENTITIES; i++) {
        entities[i].active = false;
    }
}

static int16_t get_support_y(int8_t lane, int32_t z_fp, int32_t cur_y_fp) {
    int16_t sup = 0;
    uint8_t i;
    int32_t ramp_top_fp = (RAMP_LEN_FP * 85) / 100;
    for (i = 0; i < MAX_ENTITIES; i++) {
        Entity *e = &entities[i];
        if (!e->active || e->lane != lane) continue;
        if (e->type == ENT_RAMP) {
            if (z_fp >= e->z_fp - (2 * 256) && z_fp <= e->z_fp + RAMP_LEN_FP + 640) {
                int32_t rel = z_fp - e->z_fp;
                int16_t h;
                if (rel < 0) rel = 0;
                if (rel > ramp_top_fp) rel = ramp_top_fp;
                h = (int16_t)((rel * ROOF_Y) / ramp_top_fp);
                if (h > sup) sup = h;
            }
        } else if (e->type == ENT_TRAIN_STATIC) {
            if (z_fp >= e->z_fp - (4 * 256) && z_fp <= e->z_fp + TRAIN_LEN_FP + 384 && cur_y_fp >= (19 * 256)) {
                if (ROOF_Y > sup) sup = ROOF_Y;
            }
        }
    }
    return sup;
}

static void spawn_entity(EntityType type, int8_t lane, int32_t z_fp, int16_t wy) {
    uint8_t i;
    for (i = 0; i < MAX_ENTITIES; i++) {
        if (!entities[i].active) {
            entities[i].active = true;
            entities[i].type = type;
            entities[i].lane = lane;
            entities[i].z_fp = z_fp;
            entities[i].wy = wy;
            return;
        }
    }
}

static void spawn_pattern_row(void) {
    uint8_t lane;
    for (lane = 0; lane < NUM_LANES; lane++) {
        uint8_t cell = TRACK_PATTERNS[pattern_idx][pattern_row][lane];
        uint8_t prev = last_spawn_row[lane];
        EntityType type = ENT_NONE;

        if (cell == CELL_COIN) {
            if ((rand() % 100) < CFG_COIN_DENSITY) type = ENT_COIN;
        } else if (cell == CELL_BARRIER_LOW) {
            type = ENT_BARRIER_LOW;
        } else if (cell == CELL_BARRIER_HIGH) {
            type = ENT_BARRIER_HIGH;
        } else if (cell == CELL_TRAIN_STATIC || cell == CELL_TRAIN_FAST) {
            bool force_train = (prev == CELL_RAMP || prev == CELL_TRAIN_STATIC);
            bool ramp_ahead = (prev == CELL_RAMP);
            uint8_t rk;
            for (rk = 0; rk < MAX_ENTITIES; rk++) {
                if (entities[rk].active && entities[rk].lane == (int8_t)lane &&
                    entities[rk].type == ENT_RAMP && entities[rk].z_fp >= (45 * 256)) {
                    ramp_ahead = true;
                    break;
                }
            }
            if (force_train || (rand() % 100) < CFG_TRAIN_DENSITY) {
                type = (cell == CELL_TRAIN_FAST && !ramp_ahead) ? ENT_TRAIN_FAST : ENT_TRAIN_STATIC;
            } else {
                type = ENT_COIN;
            }
        } else if (cell == CELL_POWERUP) {
            if ((rand() % 100) < CFG_POWERUP_CHANCE + 38) {
                uint8_t r = rand() % 6;
                if (r == 0) type = ENT_JETPACK;
                else if (r == 1) type = ENT_MAGNET;
                else if (r == 2) type = ENT_HOVERBOARD;
                else if (r == 3) type = ENT_SNEAKERS;
                else if (r == 4) type = ENT_MULTIPLIER;
                else type = ENT_MYSTERY_BOX;
            } else {
                type = ENT_COIN;
            }
        } else if (cell == CELL_RAMP) {
            type = ENT_RAMP;
        }

        if (type != ENT_NONE) {
            bool static_here = false;
            bool fast_here = false;
            uint8_t k;
            for (k = 0; k < MAX_ENTITIES; k++) {
                Entity *chk = &entities[k];
                if (!chk->active || chk->lane != (int8_t)lane) continue;
                if (chk->type == ENT_TRAIN_STATIC && Z_SPAWN_FP + (6 * 256) >= chk->z_fp && Z_SPAWN_FP - (6 * 256) <= chk->z_fp + TRAIN_LEN_FP) {
                    static_here = true;
                } else if (chk->type == ENT_TRAIN_FAST && Z_SPAWN_FP + (6 * 256) >= chk->z_fp && Z_SPAWN_FP - (6 * 256) <= chk->z_fp + TRAIN_LEN_FP) {
                    fast_here = true;
                }
            }

            if (type == ENT_COIN) {
                if (!fast_here) {
                    int16_t cy = static_here ? (ROOF_Y + 5) : 0;
                    spawn_entity(ENT_COIN, (int8_t)lane, Z_SPAWN_FP - (5 * 256), cy);
                    spawn_entity(ENT_COIN, (int8_t)lane, Z_SPAWN_FP, cy);
                    spawn_entity(ENT_COIN, (int8_t)lane, Z_SPAWN_FP + (5 * 256), cy);
                }
            } else {
                spawn_entity(type, (int8_t)lane, Z_SPAWN_FP, 0);
                if (type == ENT_RAMP) {
                    spawn_entity(ENT_COIN, (int8_t)lane, Z_SPAWN_FP + (5 * 256), 9);
                    spawn_entity(ENT_COIN, (int8_t)lane, Z_SPAWN_FP + (11 * 256), 20);
                    spawn_entity(ENT_COIN, (int8_t)lane, Z_SPAWN_FP + (17 * 256), 31);
                } else if (type == ENT_BARRIER_LOW && (rand() % 3) != 0) {
                    spawn_entity(ENT_COIN, (int8_t)lane, Z_SPAWN_FP - (3 * 256), 12);
                    spawn_entity(ENT_COIN, (int8_t)lane, Z_SPAWN_FP, 19);
                    spawn_entity(ENT_COIN, (int8_t)lane, Z_SPAWN_FP + (3 * 256), 12);
                } else if (type == ENT_TRAIN_STATIC) {
                    spawn_entity(ENT_COIN, (int8_t)lane, Z_SPAWN_FP + (4 * 256), ROOF_Y + 5);
                    spawn_entity(ENT_COIN, (int8_t)lane, Z_SPAWN_FP + (12 * 256), ROOF_Y + 5);
                    spawn_entity(ENT_COIN, (int8_t)lane, Z_SPAWN_FP + (19 * 256), ROOF_Y + 5);
                }
            }
        }
        last_spawn_row[lane] = cell;
    }

    pattern_row++;
    if (pattern_row >= PATTERN_ROWS) {
        pattern_row = 0;
        pattern_idx = (uint8_t)(rand() % NUM_PATTERNS);
    }
}

static void reset_run(void) {
    clear_entities();
    player_lane = 1;
    prev_lane = 1;
    player_x_fp = 0;
    player_y_fp = 0;
    player_vy_fp = 0;
    current_support_y = 0;
    cam_x_fp = 0;
    cam_y_fp = 62 * 256;
    roll_timer = 0;
    lane_switch_frames = 0;
    stumble_frames = 0;
    side_grace_frames = 0;
    score = 0;
    run_coins = 0;
    distance_m = 0;
    speed_fp = CFG_START_SPEED_FP;
    speed_offset_fp = 0;
    spawn_accum_fp = 0;
    pattern_idx = (uint8_t)(rand() % NUM_PATTERNS);
    pattern_row = 0;
    last_spawn_row[0] = 0;
    last_spawn_row[1] = 0;
    last_spawn_row[2] = 0;
    jetpack_frames = 0;
    magnet_frames = 0;
    board_frames = 0;
    sneakers_frames = 0;
    mult_frames = 0;
    invincible_frames = 0;
    toast_frames = 0;
    boards_stock = save_data.hoverboards > 0 ? save_data.hoverboards : CFG_START_BOARDS;
    new_record = false;
    game_state = STATE_PLAYING;
}

static void trigger_gameover(void) {
    game_state = STATE_GAMEOVER;
    save_data.runs_count++;
    save_data.total_coins += run_coins;
    if (distance_m > save_data.best_distance) {
        save_data.best_distance = distance_m;
    }
    if (score > save_data.high_score) {
        save_data.high_score = score;
        new_record = true;
    }
    save_data.hoverboards = boards_stock;
    save_appvar();
}

static void fill_quad(int24_t x0, int24_t y0, int24_t x1, int24_t y1,
                      int24_t x2, int24_t y2, int24_t x3, int24_t y3) {
    gfx_FillTriangle(x0, y0, x1, y1, x2, y2);
    gfx_FillTriangle(x0, y0, x2, y2, x3, y3);
}

static void draw_track_background(void) {
    int24_t i, lane;
    int24_t horizon_y = HORIZON_Y + (int24_t)(((cam_y_fp / 256) - 62) / 4);
    int32_t seg_len_fp = 14 * 256;
    int32_t wall_phase = sleeper_offset % seg_len_fp;
    static const int24_t wire_xs[6] = { -38, -19, -6, 6, 19, 38 };

    /* Ciel turquoise (ou ambiance soiree via touche 7) */
    gfx_SetColor(alt_mood ? COL_PLAYER_MAIN : COL_SKY);
    gfx_FillRectangle_NoClip(0, 0, SCREEN_W, horizon_y);

    /* Ballast sable */
    gfx_SetColor(COL_BALLAST);
    gfx_FillRectangle_NoClip(0, horizon_y, SCREEN_W, SCREEN_H - horizon_y);

    /* Traverses bois 3D par voie (face superieure + tranche ombree) */
    for (i = 10; i >= 0; i--) {
        int32_t z_fp = (i * 9 * 256) + ((9 * 256) - (sleeper_offset % (9 * 256))) + (5 * 256);
        int24_t sy_top, sy_bot;
        if (z_fp > Z_SPAWN_FP) continue;
        sy_top = proj_y(2, z_fp);
        sy_bot = proj_y(0, z_fp);
        for (lane = 0; lane < 3; lane++) {
            int24_t lx = LANE_WX[lane];
            int24_t x0 = proj_x(lx - 14, z_fp);
            int24_t x1 = proj_x(lx + 14, z_fp);
            gfx_SetColor(COL_SLEEPER);
            gfx_FillRectangle(x0, sy_top, x1 - x0, (z_fp < 25 * 256) ? 2 : 1);
            if (sy_bot > sy_top) {
                gfx_SetColor(COL_TRAIN_WIN);
                gfx_FillRectangle(x0, sy_bot, x1 - x0, 1);
            }
        }
    }

    /* Rails metalliques 3D extrudes sur les 3 voies */
    for (lane = 0; lane < 3; lane++) {
        int24_t lx = LANE_WX[lane];
        int24_t fl = proj_x(lx - 8, Z_SPAWN_FP);
        int24_t fr = proj_x(lx + 8, Z_SPAWN_FP);
        int24_t fy0 = proj_y(0, Z_SPAWN_FP), fy1 = proj_y(2, Z_SPAWN_FP);
        int24_t nl = proj_x(lx - 8, 6 * 256);
        int24_t nr = proj_x(lx + 8, 6 * 256);
        int24_t ny0 = proj_y(0, 6 * 256), ny1 = proj_y(2, 6 * 256);

        gfx_SetColor(COL_TRAIN_WIN);
        fill_quad(fl, fy0, fl, fy1, nl, ny1, nl, ny0);
        fill_quad(fr, fy0, fr, fy1, nr, ny1, nr, ny0);
        gfx_SetColor(COL_RAIL);
        gfx_Line(fl, fy1, nl, ny1);
        gfx_Line(fr, fy1, nr, ny1);
    }

    /* Murs rouges a contreforts 3D, arches & cimes vertes */
    for (i = 7; i >= 0; i--) {
        int32_t z1 = (i * seg_len_fp) + (seg_len_fp - wall_phase) + (5 * 256);
        int32_t z0 = z1 - seg_len_fp;
        int8_t s_idx;
        if (z1 > Z_SPAWN_FP) z1 = Z_SPAWN_FP;
        if (z0 < 5 * 256) z0 = 5 * 256;
        if (z1 <= z0) continue;

        for (s_idx = -1; s_idx <= 1; s_idx += 2) {
            int24_t wx = s_idx * 68;
            int24_t bx0 = proj_x(wx, z0), by0 = proj_y(0, z0);
            int24_t bx1 = proj_x(wx, z1), by1 = proj_y(0, z1);
            int24_t tx0 = proj_x(wx, z0), ty0 = proj_y(60, z0);
            int24_t tx1 = proj_x(wx, z1), ty1 = proj_y(60, z1);
            int24_t fx0 = proj_x(wx + s_idx * 6, z0), fy0 = proj_y(84, z0);
            int24_t fx1 = proj_x(wx + s_idx * 6, z1), fy1 = proj_y(84, z1);

            /* Feuillage vert au-dessus du mur */
            gfx_SetColor(COL_HORIZON);
            fill_quad(tx0, ty0, tx1, ty1, fx1, fy1, fx0, fy0);

            /* Mur terracotta */
            gfx_SetColor(COL_TRAIN_BODY);
            fill_quad(bx0, by0, bx1, by1, tx1, ty1, tx0, ty0);

            /* Niche d'arche 3D avec retour brique ombree */
            {
                int32_t az0 = z0 + (z1 - z0) / 4;
                int32_t az1 = z0 + ((z1 - z0) * 3) / 4;
                int32_t rec_z = az1 - (az1 - az0) / 4;
                gfx_SetColor(COL_TRAIN_WIN);
                fill_quad(proj_x(wx, az0), proj_y(0, az0),
                          proj_x(wx, az1), proj_y(0, az1),
                          proj_x(wx, az1), proj_y(40, az1),
                          proj_x(wx, az0), proj_y(40, az0));
                gfx_SetColor(COL_PLAYER_ACC);
                fill_quad(proj_x(wx + s_idx * 6, rec_z), proj_y(0, rec_z),
                          proj_x(wx, az1), proj_y(0, az1),
                          proj_x(wx, az1), proj_y(40, az1),
                          proj_x(wx + s_idx * 6, rec_z), proj_y(40, rec_z));
            }

            /* Contrefort brique saillant en 3D */
            gfx_SetColor(COL_PLAYER_ACC);
            fill_quad(bx0, by0,
                      proj_x(wx - s_idx * 4, z0), by0,
                      proj_x(wx - s_idx * 2, z0), proj_y(56, z0),
                      tx0, proj_y(56, z0));
        }
    }

    /* Portiques catenaires & cables aeriens convergents */
    gfx_SetColor(COL_TRAIN_WIN);
    for (i = 0; i < 6; i++) {
        gfx_Line(proj_x(wire_xs[i], Z_SPAWN_FP), proj_y(78, Z_SPAWN_FP),
                 proj_x(wire_xs[i], 6 * 256), proj_y(78, 6 * 256));
    }
    for (i = 3; i >= 0; i--) {
        int32_t gz = (i * 26 * 256) + ((26 * 256) - (sleeper_offset % (26 * 256))) + (6 * 256);
        int24_t glx, gly, grx, gry, glb, grb;
        if (gz > Z_SPAWN_FP) continue;
        glx = proj_x(-62, gz); gly = proj_y(80, gz);
        grx = proj_x(62, gz);  gry = proj_y(80, gz);
        glb = proj_y(0, gz);   grb = proj_y(0, gz);
        gfx_Line(glx, glb, glx, gly);
        gfx_Line(glx, gly, grx, gry);
        gfx_Line(grx, gry, grx, grb);
        gfx_Line(glx, proj_y(74, gz), grx, proj_y(74, gz));

        /* Feu de signalisation ferroviaire sur le cote */
        if ((i & 1) == 0) {
            int24_t sx0 = proj_x(-58, gz);
            int24_t sy0 = proj_y(0, gz);
            int24_t sy1 = proj_y(44, gz);
            gfx_SetColor(COL_RAIL);
            gfx_Line(sx0, sy0, sx0, sy1);
            gfx_SetColor(COL_TRAIN_WIN);
            gfx_FillRectangle(sx0 - 2, sy1 - 7, 5, 7);
            gfx_SetColor(((anim_tick / 12) & 1) ? COL_HORIZON : COL_BARRIER);
            gfx_FillRectangle(sx0 - 1, sy1 - 6, 3, 3);
        }
        /* Passerelle aerienne de gare tous les 4 portiques */
        if (i == 2) {
            gfx_SetColor(COL_PLAYER_ACC);
            fill_quad(proj_x(-68, gz), proj_y(66, gz),
                      proj_x(68, gz), proj_y(66, gz),
                      proj_x(68, gz), proj_y(75, gz),
                      proj_x(-68, gz), proj_y(75, gz));
        }
    }
}

static bool is_collectible_type(EntityType t) {
    return (t == ENT_COIN || t == ENT_JETPACK || t == ENT_MAGNET ||
            t == ENT_HOVERBOARD || t == ENT_SNEAKERS ||
            t == ENT_MULTIPLIER || t == ENT_MYSTERY_BOX);
}

static int8_t find_supporting_volume(const Entity *e) {
    int8_t k;
    bool lifted_jet;
    if (!is_collectible_type(e->type)) return -1;
    lifted_jet = (e->type == ENT_COIN && jetpack_frames > 0 && e->wy == 0);
    for (k = 0; k < MAX_ENTITIES; k++) {
        const Entity *vol = &entities[k];
        int32_t vlen;
        bool on_top;
        if (!vol->active || vol->lane != e->lane) continue;
        if (vol->type != ENT_TRAIN_STATIC && vol->type != ENT_TRAIN_FAST && vol->type != ENT_RAMP) continue;
        vlen = (vol->type == ENT_RAMP) ? RAMP_LEN_FP : TRAIN_LEN_FP;
        if (e->z_fp >= vol->z_fp - 384 && e->z_fp <= vol->z_fp + vlen + 384) {
            on_top = lifted_jet || (vol->type == ENT_RAMP ? e->wy >= 4 : e->wy >= ROOF_Y - 4);
            if (on_top) return k;
        }
    }
    return -1;
}

static void draw_collectible(const Entity *e) {
    int24_t lane_wx = LANE_WX[e->lane];
    int24_t sy = proj_y(e->wy, e->z_fp);
    int24_t sx = proj_x(lane_wx, e->z_fp);
    gfx_sprite_t *spr = NULL;
    int24_t draw_y;

    switch (e->type) {
        case ENT_COIN:         spr = coin; break;
        case ENT_JETPACK:      spr = jetpack; break;
        case ENT_MAGNET:       spr = magnet; break;
        case ENT_HOVERBOARD:   spr = hoverboard; break;
        case ENT_SNEAKERS:     spr = sneakers; break;
        case ENT_MULTIPLIER:   spr = multiplier; break;
        case ENT_MYSTERY_BOX:  spr = mystery_box; break;
        default: break;
    }
    if (!spr) return;

    draw_y = sy - spr->height;
    if (e->type == ENT_COIN && jetpack_frames > 0 && e->wy == 0) {
        draw_y -= 26;
    }
    gfx_SetColor(COL_TRAIN_WIN);
    gfx_FillRectangle(sx - (spr->width / 3), sy - 2, (spr->width * 2) / 3, 2);

    if (e->type != ENT_COIN) {
        uint8_t aura_col = COL_COIN;
        const char *tag = NULL;
        if (e->type == ENT_JETPACK) { aura_col = COL_COIN; tag = "JET"; }
        else if (e->type == ENT_MAGNET) { aura_col = COL_BARRIER; tag = "AIMANT"; }
        else if (e->type == ENT_HOVERBOARD) { aura_col = COL_POWERUP; tag = "BOARD"; }
        else if (e->type == ENT_SNEAKERS) { aura_col = COL_TRAIN_STRIPE; tag = "SAUT+"; }
        else if (e->type == ENT_MULTIPLIER) { aura_col = COL_POWERUP; tag = "x2 PTS"; }
        else if (e->type == ENT_MYSTERY_BOX) { aura_col = COL_COIN; tag = "MYST"; }

        gfx_SetColor(aura_col);
        gfx_Circle(sx, draw_y + (spr->height / 2), (spr->width / 2) + 3);
        gfx_TransparentSprite(spr, sx - (spr->width / 2), draw_y);
        if (tag && e->z_fp < (64 * 256)) {
            gfx_SetTextTransparentColor(COL_TRANSPARENT);
            gfx_SetTextBGColor(COL_TRAIN_WIN);
            gfx_SetTextFGColor(COL_TEXT);
            gfx_SetTextXY(sx - 15, draw_y - 10);
            gfx_PrintString(tag);
        }
    } else {
        if (e->z_fp < (70 * 256)) {
            gfx_SetColor(COL_COIN);
            gfx_Circle(sx, draw_y + (spr->height / 2), (spr->width / 2) + 2);
        }
        gfx_TransparentSprite(spr, sx - (spr->width / 2), draw_y);
    }
}

static void draw_single_entity(uint8_t idx) {
    Entity *e = &entities[idx];
    int24_t lane_wx = LANE_WX[e->lane];
    int24_t sy = proj_y(e->wy, e->z_fp);
    int24_t sx = proj_x(lane_wx, e->z_fp);

    if (e->type == ENT_RAMP || e->type == ENT_TRAIN_STATIC || e->type == ENT_TRAIN_FAST) {
        uint8_t sub_order[MAX_ENTITIES];
        uint8_t sub_count = 0;
        uint8_t k, m;

        if (e->type == ENT_RAMP) {
            int32_t z_back = e->z_fp + RAMP_LEN_FP;
            int24_t flx, frx, fy, blx, brx, bty;
            if (z_back > Z_SPAWN_FP) z_back = Z_SPAWN_FP;
            flx = proj_x(lane_wx - 13, e->z_fp);
            frx = proj_x(lane_wx + 13, e->z_fp);
            fy  = proj_y(0, e->z_fp);
            blx = proj_x(lane_wx - 13, z_back);
            brx = proj_x(lane_wx + 13, z_back);
            bty = proj_y(ROOF_Y, z_back);

            gfx_SetColor(COL_TRAIN_WIN);
            fill_quad(flx, fy, frx, fy, brx, proj_y(0, z_back), blx, proj_y(0, z_back));
            gfx_SetColor(COL_RAIL);
            fill_quad(flx, fy, frx, fy, brx, bty, blx, bty);
            gfx_SetColor(COL_COIN);
            gfx_Line(flx, fy, blx, bty);
            gfx_Line(frx, fy, brx, bty);
            gfx_TransparentSprite(ramp, sx - (ramp->width / 2), fy - ramp->height);
        } else {
            int32_t z_back = e->z_fp + TRAIN_LEN_FP;
            int24_t flx, frx, fy, fty, blx, brx, by, bty, fmid, bmid;
            int32_t cam_x = cam_x_fp / 256;

            if (z_back > Z_SPAWN_FP) z_back = Z_SPAWN_FP;
            flx = proj_x(lane_wx - 15, e->z_fp);
            frx = proj_x(lane_wx + 15, e->z_fp);
            fy  = sy;
            fty = proj_y(ROOF_Y, e->z_fp);
            fmid = proj_y(ROOF_Y + 3, e->z_fp);

            blx = proj_x(lane_wx - 15, z_back);
            brx = proj_x(lane_wx + 15, z_back);
            by  = proj_y(0, z_back);
            bty = proj_y(ROOF_Y, z_back);
            bmid = proj_y(ROOF_Y + 3, z_back);

            gfx_SetColor((e->type == ENT_TRAIN_FAST) ? COL_TRAIN_BODY : COL_PLAYER_MAIN);
            if (lane_wx < cam_x - 3) {
                fill_quad(frx, fy, brx, by, brx, bty, frx, fty);
            } else if (lane_wx > cam_x + 3) {
                fill_quad(flx, fy, blx, by, blx, bty, flx, fty);
            }

            gfx_SetColor((e->type == ENT_TRAIN_FAST) ? COL_COIN : COL_RAIL);
            fill_quad(flx, fty, sx, fmid, proj_x(lane_wx, z_back), bmid, blx, bty);
            fill_quad(sx, fmid, frx, fty, brx, bty, proj_x(lane_wx, z_back), bmid);
            gfx_SetColor(COL_TRAIN_WIN);
            gfx_Line(flx, fty, blx, bty);
            gfx_Line(frx, fty, brx, bty);

            gfx_TransparentSprite(train_front, sx - (train_front->width / 2), fy - train_front->height);
        }

        /* Dessiner immediatement les objets poses sur le toit / la rampe dans l'ordre Z decroissant */
        for (k = 0; k < MAX_ENTITIES; k++) {
            if (entities[k].active && find_supporting_volume(&entities[k]) == (int8_t)idx) {
                sub_order[sub_count++] = k;
            }
        }
        for (k = 1; k < sub_count; k++) {
            uint8_t key = sub_order[k];
            m = k;
            while (m > 0 && entities[sub_order[m - 1]].z_fp < entities[key].z_fp) {
                sub_order[m] = sub_order[m - 1];
                m--;
            }
            sub_order[m] = key;
        }
        for (k = 0; k < sub_count; k++) {
            if (entities[sub_order[k]].z_fp >= (5 * 256)) {
                draw_collectible(&entities[sub_order[k]]);
            }
        }
        return;
    }

    if (e->type == ENT_BARRIER_LOW) {
        int24_t bl, br, bw, y_bot, y_top, leg_l, leg_r, bh;
        uint8_t st;
        if (e->z_fp < (5 * 256) + 128) return;
        bl = proj_x(lane_wx - 15, e->z_fp);
        br = proj_x(lane_wx + 15, e->z_fp);
        bw = br - bl;
        if (bw < 6) bw = 6;
        y_bot = proj_y(7, e->z_fp);
        y_top = proj_y(17, e->z_fp);
        bh = y_bot - y_top;
        if (bh < 3) bh = 3;

        gfx_SetColor(COL_SHADOW);
        gfx_FillRectangle(bl, sy - 2, bw, 3);
        leg_l = proj_x(lane_wx - 10, e->z_fp);
        leg_r = proj_x(lane_wx + 10, e->z_fp);
        gfx_SetColor(COL_RAIL);
        gfx_FillRectangle(leg_l - 1, y_bot, 3, sy - y_bot);
        gfx_FillRectangle(leg_r - 1, y_bot, 3, sy - y_bot);
        gfx_SetColor(COL_COIN);
        gfx_FillRectangle(leg_l - 2, sy - 2, 5, 2);
        gfx_FillRectangle(leg_r - 2, sy - 2, 5, 2);

        gfx_SetColor(COL_SHADOW);
        gfx_FillRectangle(bl - 1, y_top - 1, bw + 2, bh + 2);
        gfx_SetColor(COL_BARRIER);
        gfx_FillRectangle(bl, y_top, bw, bh);
        gfx_SetColor(COL_TEXT);
        for (st = 0; st < 3; st++) {
            int24_t sx0 = bl + ((bw * (1 + st * 3)) / 10);
            int24_t sw0 = bw / 6;
            if (sw0 >= 1) gfx_FillRectangle(sx0, y_top + 1, sw0, bh - 2);
        }
        gfx_SetColor(COL_COIN);
        gfx_FillRectangle(bl, y_top, bw, 2);
        gfx_FillRectangle(bl, y_bot - 2, bw, 2);
        gfx_SetColor(((anim_tick >> 3) & 1) ? COL_COIN : COL_BARRIER);
        gfx_FillRectangle(leg_l - 1, y_top - 3, 3, 2);
        gfx_FillRectangle(leg_r - 1, y_top - 3, 3, 2);
        return;
    }

    if (e->type == ENT_BARRIER_HIGH) {
        int24_t pl, pr, bw, y_bot, y_top, bh, pw;
        uint8_t st;
        if (e->z_fp < (5 * 256) + 128) return;
        pl = proj_x(lane_wx - 15, e->z_fp);
        pr = proj_x(lane_wx + 15, e->z_fp);
        bw = pr - pl;
        if (bw < 6) bw = 6;
        y_bot = proj_y(18, e->z_fp);
        y_top = proj_y(32, e->z_fp);
        bh = y_bot - y_top;
        if (bh < 4) bh = 4;
        pw = bw / 10;
        if (pw < 2) pw = 2;

        gfx_SetColor(COL_SHADOW);
        gfx_FillRectangle(pl, y_top, pw + 1, sy - y_top);
        gfx_FillRectangle(pr - pw - 1, y_top, pw + 1, sy - y_top);
        gfx_SetColor(COL_RAIL);
        gfx_FillRectangle(pl + 1, y_top, pw - 1 > 0 ? pw - 1 : 1, sy - y_top);
        gfx_FillRectangle(pr - pw, y_top, pw - 1 > 0 ? pw - 1 : 1, sy - y_top);
        gfx_SetColor(COL_COIN);
        gfx_FillRectangle(pl - 1, sy - 2, pw + 3, 2);
        gfx_FillRectangle(pr - pw - 2, sy - 2, pw + 3, 2);

        gfx_SetColor(COL_SHADOW);
        gfx_FillRectangle(pl - 1, y_top - 1, bw + 2, bh + 2);
        gfx_SetColor(COL_BARRIER);
        gfx_FillRectangle(pl, y_top, bw, bh);
        gfx_SetColor(COL_TEXT);
        for (st = 0; st < 3; st++) {
            int24_t sx0 = pl + ((bw * (1 + st * 3)) / 10);
            int24_t sw0 = bw / 6;
            if (sw0 >= 1) gfx_FillRectangle(sx0, y_top + 2, sw0, bh - 4);
        }
        gfx_SetColor(COL_COIN);
        gfx_FillRectangle(pl, y_top, bw, 2);
        gfx_FillRectangle(pl, y_bot - 2, bw, 2);
        gfx_SetColor(((anim_tick >> 3) & 1) ? COL_COIN : COL_BARRIER);
        gfx_FillRectangle(pl + 1, y_top - 3, 3, 2);
        gfx_FillRectangle(pr - 4, y_top - 3, 3, 2);
        return;
    }

    draw_collectible(e);
}

static void draw_entities_pass(bool far_pass) {
    uint8_t order[MAX_ENTITIES];
    uint8_t count = 0;
    uint8_t i, j;

    for (i = 0; i < MAX_ENTITIES; i++) {
        if (!entities[i].active) continue;
        if (find_supporting_volume(&entities[i]) >= 0) continue;
        {
            Entity *e = &entities[i];
            int32_t vlen = (e->type == ENT_RAMP) ? RAMP_LEN_FP : TRAIN_LEN_FP;
            bool is_support = ((e->type == ENT_TRAIN_STATIC || e->type == ENT_RAMP) &&
                               e->lane == player_lane &&
                               e->z_fp <= Z_PLAYER_FP + 512 &&
                               e->z_fp + vlen >= Z_PLAYER_FP - 512 &&
                               (e->type == ENT_RAMP || player_y_fp >= (19 * 256)));
            bool in_far = (e->z_fp > Z_PLAYER_FP - 300 || is_support);
            if ((far_pass && in_far) || (!far_pass && !in_far)) {
                order[count++] = i;
            }
        }
    }

    for (i = 1; i < count; i++) {
        uint8_t key = order[i];
        int32_t kz = entities[key].z_fp;
        int16_t kwy = entities[key].wy;
        j = i;
        while (j > 0 && (entities[order[j - 1]].z_fp < kz ||
              (entities[order[j - 1]].z_fp == kz && entities[order[j - 1]].wy > kwy))) {
            order[j] = order[j - 1];
            j--;
        }
        order[j] = key;
    }

    for (i = 0; i < count; i++) {
        draw_single_entity(order[i]);
    }
}

static void draw_player(void) {
    gfx_sprite_t *spr = player_run1;
    int24_t wx = (int24_t)(player_x_fp / 256);
    int24_t wy = (int24_t)(player_y_fp / 256);
    int24_t px = proj_x(wx, Z_PLAYER_FP);
    int24_t support_y = proj_y(current_support_y, Z_PLAYER_FP);
    int24_t py = proj_y(wy, Z_PLAYER_FP);
    int24_t sy;

    if (invincible_frames > 0 && (invincible_frames & 2)) {
        return; /* Clignotement apres choc bouclier */
    }

    if (jetpack_frames > 0 || player_y_fp > ((int32_t)current_support_y * 256) + (6 * 256)) {
        spr = player_jump;
    } else if (roll_timer > 0) {
        spr = player_roll;
    } else if ((anim_tick / 5) & 1) {
        spr = player_run2;
    }

    /* Ombre projetee sur le sol ou sur le toit du wagon */
    gfx_SetColor(COL_TRAIN_WIN);
    gfx_FillRectangle(px - 10, support_y - 2, 20, 3);

    if (board_frames > 0) {
        gfx_SetColor(COL_POWERUP);
        fill_quad(px - 7, py - 2, px + 7, py - 2,
                  proj_x(wx + 8, 7 * 256), proj_y(wy, 7 * 256),
                  proj_x(wx - 8, 7 * 256), proj_y(wy, 7 * 256));
        gfx_TransparentSprite(hoverboard, px - (hoverboard->width / 2), py - 6);
        py -= 6;
    }

    sy = py - spr->height;
    if (jetpack_frames > 0) {
        gfx_SetColor(COL_BARRIER);
        gfx_FillRectangle(px - 6, py - 5, 3, 6);
        gfx_FillRectangle(px + 3, py - 5, 3, 6);
        gfx_TransparentSprite(jetpack, px - (jetpack->width / 2), sy + 4);
    }

    /* Sprite d'animation pre-modelise 8-bit */
    gfx_TransparentSprite(spr, px - (spr->width / 2), sy);

    /* Accents visuels du Skin selectionne (1=Jake, 2=Tricky, 3=Fresh) & Super Baskets */
    if (player_skin == 1) {
        gfx_SetColor(COL_POWERUP);
        gfx_FillRectangle(px - 4, sy + 8, 8, 4);
        gfx_SetColor(COL_BARRIER);
        gfx_FillRectangle(px - 4, sy + 1, 8, 2);
    } else if (player_skin == 2) {
        gfx_SetColor(COL_COIN);
        gfx_FillRectangle(px - 4, sy + 1, 8, 3);
        gfx_SetColor(COL_BARRIER);
        gfx_FillRectangle(px - 4, sy + 8, 8, 4);
    }
    if (sneakers_frames > 0) {
        gfx_SetColor(COL_TRAIN_STRIPE);
        gfx_FillRectangle(px - 7, py - 3, 5, 3);
        gfx_FillRectangle(px + 2, py - 3, 5, 3);
    }
    if (stumble_frames > 0) {
        gfx_SetColor(COL_COIN);
        gfx_FillRectangle(px - 8 + ((anim_tick * 2) & 7), sy - 5, 2, 2);
        gfx_FillRectangle(px + 6 - ((anim_tick * 2) & 7), sy - 6, 2, 2);
    }
}

static void draw_hud(void) {
    gfx_SetTextTransparentColor(COL_TRANSPARENT);
    gfx_SetTextBGColor(COL_TRAIN_WIN);

    /* Pastille Pieces en haut a gauche */
    gfx_SetColor(COL_TRAIN_WIN);
    gfx_FillRectangle_NoClip(6, 6, 70, 18);
    gfx_SetColor(COL_COIN);
    gfx_Rectangle_NoClip(6, 6, 70, 18);
    gfx_TransparentSprite(coin, 8, 8);
    gfx_SetTextFGColor(COL_COIN);
    gfx_SetTextXY(25, 11);
    gfx_PrintUInt((unsigned int)run_coins, 4);

    /* Badge Multiplicateur x2 */
    if (mult_frames > 0) {
        gfx_SetColor(COL_COIN);
        gfx_FillRectangle_NoClip(168, 6, 24, 18);
        gfx_SetTextFGColor(COL_TRAIN_WIN);
        gfx_SetTextXY(173, 11);
        gfx_PrintString("x2");
    }

    /* Boite Score & Record en haut a droite */
    gfx_SetColor(COL_TRAIN_WIN);
    gfx_FillRectangle_NoClip(198, 6, 116, 26);
    gfx_SetColor((mult_frames > 0) ? COL_COIN : COL_POWERUP);
    gfx_Rectangle_NoClip(198, 6, 116, 26);
    gfx_SetTextFGColor(COL_TEXT);
    gfx_SetTextXY(204, 10);
    gfx_PrintUInt((unsigned int)score, 7);
    gfx_SetTextFGColor(COL_COIN);
    gfx_SetTextXY(204, 21);
    gfx_PrintString("REC ");
    gfx_PrintUInt((unsigned int)save_data.high_score, 6);

    /* Banniere claire d'objet ramasse ou touche 1..9 */
    if (toast_frames > 0) {
        gfx_SetColor(COL_TRAIN_WIN);
        gfx_FillRectangle_NoClip(58, 36, 204, 28);
        gfx_SetColor(toast_color);
        gfx_Rectangle_NoClip(58, 36, 204, 28);
        gfx_SetTextFGColor(toast_color);
        gfx_SetTextXY(66, 41);
        gfx_PrintString(toast_title);
        gfx_SetTextFGColor(COL_TEXT);
        gfx_SetTextXY(66, 52);
        gfx_PrintString(toast_sub);
    }

    /* Barres d'etat des bonus actifs avec secondes restantes */
    {
        int24_t bar_y = 222;
        if (board_frames > 0) {
            gfx_SetTextFGColor(COL_POWERUP);
            gfx_SetTextXY(6, bar_y);
            gfx_PrintString("BOARD ");
            gfx_PrintUInt((unsigned int)((board_frames + 29) / 30), 2);
            gfx_PrintString("s");
            bar_y -= 11;
        }
        if (jetpack_frames > 0) {
            gfx_SetTextFGColor(COL_COIN);
            gfx_SetTextXY(6, bar_y);
            gfx_PrintString("JET ");
            gfx_PrintUInt((unsigned int)((jetpack_frames + 29) / 30), 2);
            gfx_PrintString("s");
            bar_y -= 11;
        }
        if (magnet_frames > 0) {
            gfx_SetTextFGColor(COL_BARRIER);
            gfx_SetTextXY(6, bar_y);
            gfx_PrintString("AIMANT ");
            gfx_PrintUInt((unsigned int)((magnet_frames + 29) / 30), 2);
            gfx_PrintString("s");
            bar_y -= 11;
        }
        if (sneakers_frames > 0) {
            gfx_SetTextFGColor(COL_TRAIN_STRIPE);
            gfx_SetTextXY(6, bar_y);
            gfx_PrintString("BASKETS ");
            gfx_PrintUInt((unsigned int)((sneakers_frames + 29) / 30), 2);
            gfx_PrintString("s");
            bar_y -= 11;
        }
        if (mult_frames > 0) {
            gfx_SetTextFGColor(COL_COIN);
            gfx_SetTextXY(6, bar_y);
            gfx_PrintString("x2 ");
            gfx_PrintUInt((unsigned int)((mult_frames + 29) / 30), 2);
            gfx_PrintString("s");
        }
    }
}

static void draw_overlay_menu(void) {
    gfx_SetColor(COL_TRAIN_WIN);
    gfx_FillRectangle_NoClip(28, 48, 264, 146);
    gfx_SetColor(COL_POWERUP);
    gfx_Rectangle_NoClip(28, 48, 264, 146);

    gfx_SetTextFGColor(COL_COIN);
    gfx_SetTextXY(84, 60);
    gfx_PrintString("SUBWAY SURFER CE");

    gfx_SetTextFGColor(COL_TEXT);
    gfx_SetTextXY(42, 82);
    gfx_PrintString("Fleches : Voies / Saut / Roulade");
    gfx_SetTextXY(42, 97);
    gfx_PrintString("1-3 Skins | 4-6 Vitesse | 7-9 Opts");
    gfx_SetTextXY(42, 112);
    gfx_PrintString("[ALPHA] : Activer Hoverboard (");
    gfx_PrintUInt(boards_stock, 1);
    gfx_PrintString(")");
    gfx_SetTextXY(42, 128);
    gfx_PrintString("Record AppVar : ");
    gfx_PrintUInt((unsigned int)save_data.high_score, 6);

    gfx_SetTextFGColor(COL_POWERUP);
    gfx_SetTextXY(72, 160);
    gfx_PrintString("[2nde] ou [Entree] : JOUER");
}

static void draw_overlay_pause(void) {
    static const char *SKIN_LABELS[3] = { "Jake", "Tricky", "Fresh" };
    static const char *CAM_LABELS[3]  = { "Dynamique", "Basse 3D", "Panoramique" };
    const char *spd_lbl = (speed_offset_fp == 0) ? "Normal" : (speed_offset_fp > 0 ? "Turbo +" : "Ralenti -");
    uint8_t row;

    gfx_SetColor(COL_TRAIN_WIN);
    gfx_FillRectangle_NoClip(14, 14, 292, 212);
    gfx_SetColor(COL_COIN);
    gfx_Rectangle_NoClip(14, 14, 292, 212);

    gfx_SetTextFGColor(COL_COIN);
    gfx_SetTextXY(22, 20);
    gfx_PrintString("PAUSE - PARAMETRES");

    for (row = 0; row < 4; row++) {
        int24_t ry = 36 + (int24_t)row * 16;
        bool sel = (pause_cursor == row);
        const char *lbl = "";
        const char *val = "";
        if (row == 0)      { lbl = "Skin Coureur"; val = SKIN_LABELS[player_skin]; }
        else if (row == 1) { lbl = "Vitesse Jeu";  val = spd_lbl; }
        else if (row == 2) { lbl = "Camera 3D";    val = CAM_LABELS[cam_mode]; }
        else               { lbl = "Ciel / Decor"; val = alt_mood ? "Crepuscule" : "Standard"; }

        if (sel) {
            gfx_SetColor(COL_POWERUP);
            gfx_Rectangle_NoClip(20, ry - 2, 280, 14);
        }
        gfx_SetTextFGColor(sel ? COL_COIN : COL_TEXT);
        gfx_SetTextXY(24, ry + 1);
        gfx_PrintString(sel ? ">" : " ");
        gfx_SetTextXY(34, ry + 1);
        gfx_PrintString(lbl);
        gfx_SetTextFGColor(sel ? COL_POWERUP : COL_TEXT);
        gfx_SetTextXY(174, ry + 1);
        gfx_PrintString("< ");
        gfx_PrintString(val);
        gfx_PrintString(" >");
    }

    /* Rappel des touches */
    gfx_SetColor(COL_PLAYER_MAIN);
    gfx_Rectangle_NoClip(20, 108, 280, 90);
    gfx_SetTextFGColor(COL_POWERUP);
    gfx_SetTextXY(26, 113);
    gfx_PrintString("RAPPEL DES TOUCHES :");
    gfx_SetTextFGColor(COL_TEXT);
    gfx_SetTextXY(26, 126);
    gfx_PrintString("Fleches : Bouger / Regler");
    gfx_SetTextXY(26, 138);
    gfx_PrintString("ALPHA/9 : Activer Hoverboard");
    gfx_SetTextXY(26, 150);
    gfx_PrintString("MODE    : Pause sans voir menu");
    gfx_SetTextXY(26, 162);
    gfx_PrintString("1-3 Skin | 4-6 Vit | 7-8 Cam/Ciel");
    gfx_SetTextXY(26, 174);
    gfx_PrintString("ANNUL   : Pause / Quitter");

    gfx_SetTextFGColor(COL_COIN);
    gfx_SetTextXY(24, 206);
    gfx_PrintString("[2nde] Reprendre  [MODE] Sans menu");
}

static void draw_overlay_gameover(void) {
    gfx_SetColor(COL_TRAIN_WIN);
    gfx_FillRectangle_NoClip(44, 60, 232, 122);
    gfx_SetColor(COL_BARRIER);
    gfx_Rectangle_NoClip(44, 60, 232, 122);

    gfx_SetTextFGColor(COL_BARRIER);
    gfx_SetTextXY(112, 72);
    gfx_PrintString("FIN DE PARTIE");

    gfx_SetTextFGColor(COL_TEXT);
    gfx_SetTextXY(68, 96);
    gfx_PrintString("Score : ");
    gfx_PrintUInt((unsigned int)score, 6);

    gfx_SetTextXY(68, 112);
    gfx_PrintString("Pieces : ");
    gfx_PrintUInt((unsigned int)run_coins, 4);

    if (new_record) {
        gfx_SetTextFGColor(COL_COIN);
        gfx_SetTextXY(92, 130);
        gfx_PrintString("NOUVEAU RECORD !");
    }

    gfx_SetTextFGColor(COL_POWERUP);
    gfx_SetTextXY(62, 154);
    gfx_PrintString("[2nde] Rejouer  |  [Annul] Quitter");
}

static void handle_numeric_keys(kb_key_t k3, kb_key_t k4, kb_key_t k5,
                                kb_key_t prev3, kb_key_t prev4, kb_key_t prev5) {
    if ((k3 & kb_1) && !(prev3 & kb_1)) {
        player_skin = 0;
        set_toast("SKIN 1 : JAKE", "Apparence classique 3D", COL_POWERUP);
    }
    if ((k4 & kb_2) && !(prev4 & kb_2)) {
        player_skin = 1;
        set_toast("SKIN 2 : TRICKY", "Tenue cyan & rouge 3D", COL_POWERUP);
    }
    if ((k5 & kb_3) && !(prev5 & kb_3)) {
        player_skin = 2;
        set_toast("SKIN 3 : FRESH", "Veste rouge & or 3D", COL_COIN);
    }
    if ((k3 & kb_4) && !(prev3 & kb_4)) {
        speed_offset_fp -= 192;
        if (speed_offset_fp < -512) speed_offset_fp = -512;
        if (speed_fp > 700) speed_fp -= 192;
        set_toast("VITESSE REDUITE", "Allure ralentie (-)", COL_TEXT);
    }
    if ((k4 & kb_5) && !(prev4 & kb_5)) {
        speed_offset_fp = 0;
        speed_fp = CFG_START_SPEED_FP;
        set_toast("VITESSE NORMALE", "Allure standard retablie", COL_COIN);
    }
    if ((k5 & kb_6) && !(prev5 & kb_6)) {
        speed_offset_fp += 192;
        if (speed_offset_fp > 768) speed_offset_fp = 768;
        speed_fp += 192;
        set_toast("MODE TURBO (+)", "Vitesse augmentee !", COL_BARRIER);
    }
    if ((k3 & kb_7) && !(prev3 & kb_7)) {
        alt_mood = !alt_mood;
        set_toast("THEME CIEL", alt_mood ? "Ambiance Crepuscule" : "Ambiance Jour", COL_COIN);
    }
    if ((k4 & kb_8) && !(prev4 & kb_8)) {
        cam_mode = (uint8_t)((cam_mode + 1) % 3);
        set_toast("CAMERA 3D", (cam_mode == 1) ? "Vue basse 3D" : ((cam_mode == 2) ? "Vue panoramique" : "Vue dynamique"), COL_POWERUP);
    }
    if ((k5 & kb_9) && !(prev5 & kb_9)) {
        if (game_state == STATE_PLAYING && board_frames == 0 && boards_stock > 0) {
            boards_stock--;
            board_frames = 240;
            set_toast("HOVERBOARD !", "Bouclier actif (8s)", COL_POWERUP);
        } else {
            set_toast("HOVERBOARD", "Stock ou partie requis", COL_POWERUP);
        }
    }
}

static void update_playing(kb_key_t k1, kb_key_t k6, kb_key_t k7, kb_key_t prev1, kb_key_t prev6, kb_key_t prev7) {
    int32_t target_x_fp;
    int32_t support_fp;
    int32_t max_spd;
    uint32_t pts_mult = (mult_frames > 0) ? 2 : 1;
    uint8_t i;

    anim_tick++;
    current_support_y = get_support_y(player_lane, Z_PLAYER_FP, player_y_fp);
    support_fp = (int32_t)current_support_y * 256;

    /* Deplacement lateral entre les 3 voies */
    if ((k7 & kb_Left) && !(prev7 & kb_Left) && player_lane > 0) {
        prev_lane = player_lane;
        player_lane--;
        lane_switch_frames = 8;
    }
    if ((k7 & kb_Right) && !(prev7 & kb_Right) && player_lane < 2) {
        prev_lane = player_lane;
        player_lane++;
        lane_switch_frames = 8;
    }

    /* Saut calibre depuis le sol, une rampe ou un toit de wagon (amplifie par Super Baskets) */
    if ((k7 & kb_Up) && !(prev7 & kb_Up) && player_y_fp <= support_fp + 512 && jetpack_frames == 0) {
        int32_t base_jump = (CFG_JUMP_VEL_FP * 72) / 100;
        player_vy_fp = (sneakers_frames > 0) ? ((base_jump * 138) / 100) : base_jump;
        roll_timer = 0;
    }

    /* Roulade / Descente rapide */
    if ((k7 & kb_Down) && !(prev7 & kb_Down) && jetpack_frames == 0) {
        if (player_y_fp > support_fp + 512) {
            player_vy_fp = -((CFG_JUMP_VEL_FP * 85) / 100);
        }
        roll_timer = CFG_ROLL_FRAMES;
    }

    /* Pause sans menu via [MODE], Pause avec parametres via [ANNUL] */
    if ((k1 & kb_Mode) && !(prev1 & kb_Mode)) {
        game_state = STATE_PAUSED_CLEAN;
        return;
    }
    if ((kb_Data[2] & kb_Alpha) && board_frames == 0 && boards_stock > 0) {
        boards_stock--;
        board_frames = 240; /* 8 secondes */
        set_toast("HOVERBOARD !", "Bouclier actif (8s)", COL_POWERUP);
    }
    if ((k6 & kb_Clear) && !(prev6 & kb_Clear)) {
        pause_cursor = 0;
        game_state = STATE_PAUSED;
        return;
    }

    /* Physique verticale & montee automatique sur rampe */
    if (jetpack_frames > 0) {
        jetpack_frames--;
        player_y_fp += ((56 * 256) - player_y_fp) / 4;
    } else if (support_fp > player_y_fp && player_y_fp >= support_fp - (22 * 256) && player_vy_fp <= (2 * 256)) {
        player_y_fp = support_fp;
        player_vy_fp = 0;
    } else {
        player_y_fp += player_vy_fp;
        player_vy_fp -= CFG_GRAVITY_FP;
        if (player_y_fp <= support_fp) {
            player_y_fp = support_fp;
            player_vy_fp = 0;
        }
    }

    if (roll_timer > 0) roll_timer--;
    if (lane_switch_frames > 0) lane_switch_frames--;
    if (stumble_frames > 0) stumble_frames--;
    if (side_grace_frames > 0) side_grace_frames--;
    if (magnet_frames > 0) magnet_frames--;
    if (board_frames > 0) board_frames--;
    if (sneakers_frames > 0) sneakers_frames--;
    if (mult_frames > 0) mult_frames--;
    if (invincible_frames > 0) invincible_frames--;

    /* Interpolation horizontale fluide & suivi camera dynamique */
    target_x_fp = LANE_WX[player_lane] * 256;
    player_x_fp += (target_x_fp - player_x_fp) / 3;
    cam_x_fp += (((player_x_fp * 44) / 100) - cam_x_fp) / 4;
    {
        int32_t cam_off = (cam_mode == 1) ? -(11 * 256) : ((cam_mode == 2) ? (18 * 256) : 0);
        int32_t target_cam_y_fp = (62 * 256) + cam_off + ((player_y_fp * 48) / 100) - (roll_timer > 0 ? (4 * 256) : 0);
        cam_y_fp += (target_cam_y_fp - cam_y_fp) / 4;
    }

    /* Progression vitesse, distance, score */
    max_spd = CFG_MAX_SPEED_FP + speed_offset_fp;
    if (max_spd < 800) max_spd = 800;
    if (speed_fp < max_spd) {
        speed_fp += CFG_ACCEL_FP;
    }
    sleeper_offset += speed_fp / 4;
    spawn_accum_fp += speed_fp / 3;
    distance_m += (uint32_t)(speed_fp / 180);
    score += (uint32_t)(speed_fp / 120) * pts_mult;

    if (spawn_accum_fp >= (22 * 256)) {
        spawn_accum_fp = 0;
        spawn_pattern_row();
    }

    /* Mise a jour entites & collisions */
    for (i = 0; i < MAX_ENTITIES; i++) {
        Entity *e = &entities[i];
        int32_t step;
        int32_t keep_limit;
        bool is_collect;
        if (!e->active) continue;

        step = speed_fp / 3;
        if (e->type == ENT_TRAIN_FAST) {
            step = (step * 14) / 10;
        }
        e->z_fp -= step;

        if (magnet_frames > 0 && e->type == ENT_COIN && e->z_fp < (42 * 256)) {
            e->lane = player_lane;
            e->wy = (int16_t)(player_y_fp / 256);
        }

        is_collect = is_collectible_type(e->type);

        if (is_collect && e->wy < ROOF_Y - 2) {
            uint8_t k;
            for (k = 0; k < MAX_ENTITIES; k++) {
                Entity *tr = &entities[k];
                if (!tr->active || tr->lane != e->lane) continue;
                if (tr->type != ENT_TRAIN_STATIC && tr->type != ENT_TRAIN_FAST) continue;
                if (e->z_fp >= tr->z_fp - 200 && e->z_fp <= tr->z_fp + TRAIN_LEN_FP + 200) {
                    if (tr->type == ENT_TRAIN_STATIC) {
                        e->wy = ROOF_Y + 5;
                    } else {
                        e->z_fp = tr->z_fp - (2 * 256);
                    }
                    break;
                }
            }
        }

        if (e->lane == player_lane) {
            if (is_collect) {
                if (e->z_fp <= (Z_PLAYER_FP + 5 * 256) && e->z_fp >= (Z_PLAYER_FP - 5 * 256)) {
                    int32_t py = player_y_fp / 256;
                    int32_t max_above = (sneakers_frames > 0) ? 52 : 28;
                    bool jet_match = (jetpack_frames > 0 && e->type == ENT_COIN && e->wy == 0);
                    if (magnet_frames > 0 || jet_match || (py >= (int32_t)e->wy - 26 && py <= (int32_t)e->wy + max_above)) {
                        if (e->type == ENT_COIN) {
                            run_coins++;
                            score += 25 * pts_mult;
                        } else if (e->type == ENT_JETPACK) {
                            jetpack_frames = 180;
                            set_toast("JETPACK !", "Vol au-dessus des trains (6s)", COL_COIN);
                        } else if (e->type == ENT_MAGNET) {
                            magnet_frames = 240;
                            set_toast("AIMANT A PIECES !", "Attire toutes les pieces", COL_BARRIER);
                        } else if (e->type == ENT_HOVERBOARD) {
                            boards_stock++;
                            set_toast("HOVERBOARD +1 !", "[ALPHA] ou [9] pour activer", COL_POWERUP);
                        } else if (e->type == ENT_SNEAKERS) {
                            sneakers_frames = 240;
                            set_toast("SUPER BASKETS !", "Sauts geants actifs (8s)", COL_TRAIN_STRIPE);
                        } else if (e->type == ENT_MULTIPLIER) {
                            mult_frames = 300;
                            set_toast("SCORE x2 !", "Points doubles (10s)", COL_POWERUP);
                        } else if (e->type == ENT_MYSTERY_BOX) {
                            uint8_t p = (uint8_t)(rand() % 3);
                            if (p == 0) {
                                run_coins += 30; score += 300;
                                set_toast("BOITE MYSTERE !", "+30 Pieces & +300 Pts", COL_COIN);
                            } else if (p == 1) {
                                boards_stock += 2;
                                set_toast("BOITE MYSTERE !", "+2 Hoverboards ajoutes !", COL_POWERUP);
                            } else {
                                sneakers_frames = 240; mult_frames = 240;
                                set_toast("MEGA MYSTERE !", "Baskets + Score x2 !", COL_TRAIN_STRIPE);
                            }
                        }
                        e->active = false;
                        continue;
                    }
                }
            } else if (e->type != ENT_RAMP && jetpack_frames == 0 && invincible_frames == 0) {
                bool is_train = (e->type == ENT_TRAIN_STATIC || e->type == ENT_TRAIN_FAST);
                bool in_front = (e->z_fp <= Z_PLAYER_FP + (2 * 256) + 100 && e->z_fp >= Z_PLAYER_FP - (2 * 256) - 100);
                bool in_body = (is_train && e->z_fp <= Z_PLAYER_FP + (2 * 256) + 100 && e->z_fp + TRAIN_LEN_FP - (2 * 256) >= Z_PLAYER_FP);

                if (in_front || in_body) {
                    bool on_ramp = false;
                    bool hit = false;
                    uint8_t rk;
                    for (rk = 0; rk < MAX_ENTITIES; rk++) {
                        Entity *rp = &entities[rk];
                        if (rp->active && rp->type == ENT_RAMP && rp->lane == player_lane &&
                            Z_PLAYER_FP >= rp->z_fp - (3 * 256) && Z_PLAYER_FP <= rp->z_fp + RAMP_LEN_FP + (4 * 256)) {
                            on_ramp = true;
                            break;
                        }
                    }

                    if (e->type == ENT_BARRIER_LOW) {
                        hit = (player_y_fp < 18 * 256);
                    } else if (e->type == ENT_BARRIER_HIGH) {
                        hit = (roll_timer == 0 && player_y_fp < 24 * 256);
                    } else if (e->type == ENT_TRAIN_STATIC) {
                        if (on_ramp && player_y_fp >= (12 * 256)) {
                            if (player_y_fp < ROOF_Y * 256) player_y_fp = ROOF_Y * 256;
                            if (player_vy_fp < 0) player_vy_fp = 0;
                        } else {
                            hit = (player_y_fp < 22 * 256);
                        }
                    } else {
                        if (on_ramp && player_y_fp >= (16 * 256)) {
                            if (player_y_fp < ROOF_Y * 256) player_y_fp = ROOF_Y * 256;
                            if (player_vy_fp < 0) player_vy_fp = 0;
                        } else {
                            hit = (player_y_fp < 29 * 256);
                        }
                    }

                    if (hit) {
                        bool is_side = is_train && (e->z_fp < Z_PLAYER_FP - 256 || (lane_switch_frames > 0 && e->z_fp < Z_PLAYER_FP + 360));
                        if (is_side) {
                            if (side_grace_frames > 0) continue;
                            if (stumble_frames == 0 && board_frames == 0) {
                                player_lane = prev_lane;
                                stumble_frames = 110;
                                side_grace_frames = 14;
                                set_toast("ETOURDI !", "Choc lateral - Garde proche", COL_COIN);
                                continue;
                            }
                        }

                        if (board_frames > 0) {
                            board_frames = 0;
                            invincible_frames = 45;
                            e->active = false;
                            set_toast("BOUCLIER BRISE !", "Protection temporaire", COL_BARRIER);
                        } else {
                            trigger_gameover();
                            return;
                        }
                    }
                }
            }
        }

        if (e->type == ENT_TRAIN_STATIC || e->type == ENT_TRAIN_FAST || e->type == ENT_RAMP) {
            keep_limit = -(25 * 256);
        } else if (e->type == ENT_BARRIER_LOW || e->type == ENT_BARRIER_HIGH) {
            keep_limit = (5 * 256) + 128;
        } else {
            keep_limit = -(4 * 256);
        }
        if (e->z_fp < keep_limit) {
            e->active = false;
        }
    }
    current_support_y = get_support_y(player_lane, Z_PLAYER_FP, player_y_fp);
}

int main(void) {
    kb_key_t prev1 = 0, prev3 = 0, prev4 = 0, prev5 = 0, prev6 = 0, prev7 = 0;

    srand((unsigned int)rtc_Time());
    load_appvar();
    boards_stock = save_data.hoverboards > 0 ? save_data.hoverboards : CFG_START_BOARDS;

    gfx_Begin();
    gfx_SetPalette(global_palette, sizeof_global_palette, 0);
    gfx_SetDrawBuffer();
    gfx_SetTransparentColor(COL_TRANSPARENT);

    while (true) {
        kb_key_t k1, k3, k4, k5, k6, k7;
        kb_Scan();
        k1 = kb_Data[1];
        k3 = kb_Data[3];
        k4 = kb_Data[4];
        k5 = kb_Data[5];
        k6 = kb_Data[6];
        k7 = kb_Data[7];

        if ((k6 & kb_Clear) && !(prev6 & kb_Clear) &&
            (game_state == STATE_MENU || game_state == STATE_GAMEOVER || game_state == STATE_PAUSED)) {
            break;
        }

        if (toast_frames > 0) toast_frames--;
        handle_numeric_keys(k3, k4, k5, prev3, prev4, prev5);

        if (game_state == STATE_MENU || game_state == STATE_GAMEOVER) {
            if (((k1 & kb_2nd) && !(prev1 & kb_2nd)) || ((k6 & kb_Enter) && !(prev6 & kb_Enter))) {
                reset_run();
            }
        } else if (game_state == STATE_PAUSED) {
            if (((k1 & kb_2nd) && !(prev1 & kb_2nd)) || ((k6 & kb_Enter) && !(prev6 & kb_Enter))) {
                game_state = STATE_PLAYING;
            } else if ((k1 & kb_Mode) && !(prev1 & kb_Mode)) {
                game_state = STATE_PAUSED_CLEAN;
            } else if ((k7 & kb_Up) && !(prev7 & kb_Up)) {
                pause_cursor = (uint8_t)((pause_cursor + 3) % 4);
            } else if ((k7 & kb_Down) && !(prev7 & kb_Down)) {
                pause_cursor = (uint8_t)((pause_cursor + 1) % 4);
            } else if (((k7 & kb_Left) && !(prev7 & kb_Left)) || ((k7 & kb_Right) && !(prev7 & kb_Right))) {
                int8_t dir = ((k7 & kb_Right) && !(prev7 & kb_Right)) ? 1 : -1;
                if (pause_cursor == 0) {
                    player_skin = (uint8_t)((player_skin + 3 + dir) % 3);
                } else if (pause_cursor == 1) {
                    speed_offset_fp += dir * 192;
                    if (speed_offset_fp < -512) speed_offset_fp = -512;
                    if (speed_offset_fp > 768) speed_offset_fp = 768;
                } else if (pause_cursor == 2) {
                    cam_mode = (uint8_t)((cam_mode + 3 + dir) % 3);
                } else {
                    alt_mood = !alt_mood;
                }
            }
        } else if (game_state == STATE_PAUSED_CLEAN) {
            if (((k1 & kb_Mode) && !(prev1 & kb_Mode)) ||
                ((k1 & kb_2nd) && !(prev1 & kb_2nd)) ||
                ((k6 & kb_Enter) && !(prev6 & kb_Enter))) {
                game_state = STATE_PLAYING;
            } else if ((k6 & kb_Clear) && !(prev6 & kb_Clear)) {
                pause_cursor = 0;
                game_state = STATE_PAUSED;
            }
        } else {
            update_playing(k1, k6, k7, prev1, prev6, prev7);
        }

        /* Rendu complet sur le back buffer (coupe Z autour du coureur) */
        draw_track_background();
        draw_entities_pass(true);
        draw_player();
        draw_entities_pass(false);
        draw_hud();

        if (game_state == STATE_MENU) {
            draw_overlay_menu();
        } else if (game_state == STATE_PAUSED) {
            draw_overlay_pause();
        } else if (game_state == STATE_GAMEOVER) {
            draw_overlay_gameover();
        }

        gfx_SwapDraw();

        prev1 = k1;
        prev3 = k3;
        prev4 = k4;
        prev5 = k5;
        prev6 = k6;
        prev7 = k7;
    }

    save_appvar();
    gfx_End();
    return 0;
}
