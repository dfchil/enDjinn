#include <enDjinn/enj_controller_art.h>
#include <enDjinn/enj_enDjinn.h>

static const alignas(32) uint8_t texture_blob[] = {
#embed "../embeds/enj_controller/texture/pal8/controller256.dt"
};
static const alignas(32) uint8_t palette_blob[] = {
#embed "../embeds/enj_controller/texture/pal8/controller256.dt.pal"
};

static pvr_sprite_hdr_t hdr;

static void draw_piece(enj_controller_piece_e piece, float left, float top,
                       float z) {
    const typeof(enj_controller_art[0])* p = &enj_controller_art[piece];
    const float texel = 1.0f / ENJ_CONTROLLER_SHEET;
    float x0 = (left + p->x) * ENJ_XSCALE;
    float x1 = (left + p->x + p->w) * ENJ_XSCALE;
    float y0 = top + p->y;
    float y1 = y0 + p->h;
    float u0 = p->u * texel, u1 = (p->u + p->w) * texel;
    float v0 = p->v * texel, v1 = (p->v + p->h) * texel;
    float corners[4][3] = {{x0, y1, z}, {x0, y0, z}, {x1, y0, z}, {x1, y1, z}};
    uint32_t uvs[3] = {
        PVR_PACK_16BIT_UV(u0, v1),
        PVR_PACK_16BIT_UV(u0, v0),
        PVR_PACK_16BIT_UV(u1, v0),
    };
    enj_draw_sprite(corners, &hdr, uvs);
}

// each piece lies a little nearer than the one before
static void draw_controller(const enj_ctrlr_state_t* c, float x, float y) {
    const bool pressed[ENJ_CONTROLLER_PIECES] = {
        [ENJ_CONTROLLER_BODY] = true,
        [ENJ_CONTROLLER_A] = c->button.A & ENJ_BUTTON_DOWN,
        [ENJ_CONTROLLER_B] = c->button.B & ENJ_BUTTON_DOWN,
        [ENJ_CONTROLLER_X] = c->button.X & ENJ_BUTTON_DOWN,
        [ENJ_CONTROLLER_Y] = c->button.Y & ENJ_BUTTON_DOWN,
        [ENJ_CONTROLLER_START] = c->button.START & ENJ_BUTTON_DOWN,
        [ENJ_CONTROLLER_UP] = c->button.UP & ENJ_BUTTON_DOWN,
        [ENJ_CONTROLLER_DOWN] = c->button.DOWN & ENJ_BUTTON_DOWN,
        [ENJ_CONTROLLER_LEFT] = c->button.LEFT & ENJ_BUTTON_DOWN,
        [ENJ_CONTROLLER_RIGHT] = c->button.RIGHT & ENJ_BUTTON_DOWN,
        [ENJ_CONTROLLER_LTRIGGER] = c->ltrigger > 16,
        [ENJ_CONTROLLER_RTRIGGER] = c->rtrigger > 16,
    };
    float z = 1.0f;
    for (int i = 0; i < ENJ_CONTROLLER_PIECES; i++, z += 0.01f) {
        if (pressed[i]) draw_piece(i, x, y, z);
    }
    if (c->joyx || c->joyy) {
        const float reach = ENJ_CONTROLLER_STICK_REACH / 128.0f;
        draw_piece(ENJ_CONTROLLER_STICK_HOLE, x, y, z);
        draw_piece(ENJ_CONTROLLER_STICK_CAP_LIT, x + c->joyx * reach,
                   y + c->joyy * reach, z + 0.01f);
    }
}

static void render(__unused void* data) {
    enj_ctrlr_state_t** ctrls = enj_ctrl_get_states();
    for (int i = 0; i < 4; i++) {
        if (ctrls[i]) {
            draw_controller(ctrls[i],
                            (i & 1 ? 480 : 160) - ENJ_CONTROLLER_SIZE / 2,
                            (i & 2 ? 360 : 120) - ENJ_CONTROLLER_SIZE / 2);
        }
    }
}

static void update(void* data) {
    enj_render_list_add(PVR_LIST_TR_POLY, render, data);
}

static void setup_texture(void) {
    enj_texture_info_t info;
    enj_texture_load_blob(texture_blob, &info);
    enj_texture_bind_palette(&info, 0);
    enj_texture_load_palette_blob(palette_blob, info.flags.palette_format,
                                  info.flags.palette_position);
    pvr_sprite_cxt_t cxt;
    pvr_sprite_cxt_txr(&cxt, PVR_LIST_TR_POLY, info.pvrformat, info.width,
                       info.height, info.ptr, PVR_FILTER_NEAREST);
    cxt.gen.culling = PVR_CULLING_NONE;
    pvr_sprite_compile(&hdr, &cxt);
    hdr.argb = 0xffffffff;
}

int main(__unused int argc, __unused char** argv) {
    enj_state_init_defaults();
    if (enj_state_startup() != 0) {
        return -1;
    }
    setup_texture();
    pvr_set_bg_color(0.1f, 0.25f, 0.35f);
    enj_mode_t mode = {.name = "Controllers", .mode_updater = update};
    enj_mode_push(&mode);
    enj_state_run();
    return 0;
}
