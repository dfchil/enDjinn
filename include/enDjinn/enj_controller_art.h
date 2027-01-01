/* Made by tools/controller/controller_art.py; change that, not this. */
#ifndef ENJ_CONTROLLER_ART_H
#define ENJ_CONTROLLER_ART_H

#include <stdint.h>

/** Width and height of the controller's picture in texels */
#define ENJ_CONTROLLER_SIZE 172
/** Width and height of the texture */
#define ENJ_CONTROLLER_SHEET 256
/** How far the stick's cap can move from rest, in texels */
#define ENJ_CONTROLLER_STICK_REACH 4

/** Pieces of the picture, drawn in this order */
typedef enum {
  ENJ_CONTROLLER_BODY, /**< the whole controller, nothing pressed */
  ENJ_CONTROLLER_A, /**< A, pressed */
  ENJ_CONTROLLER_B, /**< B, pressed */
  ENJ_CONTROLLER_X, /**< X, pressed */
  ENJ_CONTROLLER_Y, /**< Y, pressed */
  ENJ_CONTROLLER_START, /**< START, pressed */
  ENJ_CONTROLLER_UP, /**< the directional pad's arms, pressed */
  ENJ_CONTROLLER_DOWN,
  ENJ_CONTROLLER_LEFT,
  ENJ_CONTROLLER_RIGHT,
  ENJ_CONTROLLER_LTRIGGER, /**< the triggers, pressed; BODY does not show them */
  ENJ_CONTROLLER_RTRIGGER,
  ENJ_CONTROLLER_STICK_HOLE, /**< the analog stick's hole without its cap */
  ENJ_CONTROLLER_STICK_CAP, /**< the cap at rest; move it to show a direction */
  ENJ_CONTROLLER_STICK_CAP_LIT,
  ENJ_CONTROLLER_PIECES
} enj_controller_piece_e;

/** Where each piece goes on the picture (x, y) and lies in the texture (u, v) */
static const struct {
  uint8_t x, y, u, v, w, h;
} enj_controller_art[ENJ_CONTROLLER_PIECES] = {
  /* BODY          */ {2, 0, 0, 0, 168, 172},
  /* A             */ {126, 70, 173, 0, 28, 28},
  /* B             */ {140, 56, 202, 0, 28, 28},
  /* X             */ {112, 56, 173, 29, 28, 28},
  /* Y             */ {126, 42, 202, 29, 28, 28},
  /* START         */ {73, 109, 173, 58, 26, 25},
  /* UP            */ {32, 78, 200, 58, 9, 10},
  /* DOWN          */ {32, 96, 210, 58, 9, 10},
  /* LEFT          */ {22, 87, 220, 58, 10, 9},
  /* RIGHT         */ {40, 87, 231, 58, 10, 9},
  /* LTRIGGER      */ {14, 19, 173, 84, 23, 14},
  /* RTRIGGER      */ {135, 19, 197, 84, 23, 14},
  /* STICK_HOLE    */ {6, 36, 173, 99, 38, 38},
  /* STICK_CAP     */ {12, 43, 212, 99, 26, 25},
  /* STICK_CAP_LIT */ {12, 43, 173, 138, 26, 25},
};

#endif /* ENJ_CONTROLLER_ART_H */
