#include <kernel.h>
#include <delaythread.h>
#include <sifrpc.h>
#include <loadfile.h>
#include <libpad.h>
#include <tamtypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <dma.h>
#include <graph.h>
#include <graph_vram.h>
#include <gs_psm.h>
#include <draw.h>
#include <packet.h>

#define SCREEN_W 640
#define SCREEN_H 448

#define PAD_PORT 0
#define PAD_SLOT 0

#define CURSOR_SCALE 2
#define DEAD_ZONE 18

static unsigned char pad_buffer[256] __attribute__((aligned(64)));

static framebuffer_t frame;
static zbuffer_t z;
static packet_t *packet;

/* Seta pixelada: K = contorno escuro, W = interior branco. */
static const char *cursor_shape[] = {
    "K",
    "KK",
    "KWK",
    "KWWK",
    "KWWWK",
    "KWWWWK",
    "KWWWWWK",
    "KWWWWWWK",
    "KWWWWWWWK",
    "KWWWWKKKK",
    "KWWK",
    "KWK",
    "KK",
    "K"
};

#define CURSOR_ROWS (sizeof(cursor_shape) / sizeof(cursor_shape[0]))

static float cursor_x = SCREEN_W / 2.0f;
static float cursor_y = SCREEN_H / 2.0f;

static int click_left = 0;
static int click_right = 0;

/* Marcador persistente do ultimo comando direito. */
static int right_marker_active = 0;
static int right_marker_x = 0;
static int right_marker_y = 0;

/* Estado da caixa de selecao. */
static int selection_active = 0;
static int selection_start_x = 0;
static int selection_start_y = 0;

/* Quatro unidades de teste na tela. */
#define TEST_UNIT_COUNT 4

static int unit_x[TEST_UNIT_COUNT] = {180, 260, 180, 260};
static int unit_y[TEST_UNIT_COUNT] = {130, 130, 210, 210};
static int unit_selected[TEST_UNIT_COUNT] = {0, 0, 0, 0};

/* Movimento temporario das unidades selecionadas. */
static int move_active = 0;
static int move_dx = 0;
static int move_dy = 0;

static void wait_pad_ready(void)
{
    int state;

    do {
        state = padGetState(PAD_PORT, PAD_SLOT);

        if (state != PAD_STATE_STABLE &&
            state != PAD_STATE_FINDCTP1) {
            DelayThread(10000);
        }
    } while (state != PAD_STATE_STABLE &&
             state != PAD_STATE_FINDCTP1);
}

static int initialize_pad(void)
{
    int ret;

    sceSifInitRpc(0);

    ret = SifLoadModule("rom0:SIO2MAN", 0, NULL);
    if (ret < 0)
        return -1;

    ret = SifLoadModule("rom0:PADMAN", 0, NULL);
    if (ret < 0)
        return -1;

    if (padInit(0) != 1)
        return -1;

    if (padPortOpen(PAD_PORT, PAD_SLOT, pad_buffer) == 0)
        return -1;

    wait_pad_ready();

    padSetMainMode(
        PAD_PORT,
        PAD_SLOT,
        PAD_MMODE_DUALSHOCK,
        PAD_MMODE_LOCK
    );

    wait_pad_ready();

    return 0;
}

static int initialize_graphics(void)
{
    qword_t *q;

    dma_channel_initialize(DMA_CHANNEL_GIF, NULL, 0);
    dma_channel_fast_waits(DMA_CHANNEL_GIF);

    packet = packet_init(4096, PACKET_NORMAL);
    if (!packet)
        return -1;

    frame.width = SCREEN_W;
    frame.height = SCREEN_H;
    frame.psm = GS_PSM_32;
    frame.mask = 0;

    frame.address = graph_vram_allocate(
        SCREEN_W,
        SCREEN_H,
        GS_PSM_32,
        GRAPH_ALIGN_PAGE
    );

    if (frame.address < 0)
        return -1;

    z.enable = 0;
    z.address = 0;
    z.mask = 0;
    z.zsm = 0;

    graph_initialize(
        frame.address,
        frame.width,
        frame.height,
        frame.psm,
        0,
        0
    );

    q = packet->data;
    q = draw_setup_environment(q, 0, &frame, &z);
    q = draw_primitive_xyoffset(q, 0, 2048 - 320, 2048 - 224);
    q = draw_finish(q);

    dma_channel_send_normal(
        DMA_CHANNEL_GIF,
        packet->data,
        q - packet->data,
        0,
        0
    );

    dma_wait_fast();

    return 0;
}

static float axis_speed(unsigned char value)
{
    int axis = (int)value - 128;

    if (axis > -DEAD_ZONE && axis < DEAD_ZONE)
        return 0.0f;

    if (axis > 0)
        axis -= DEAD_ZONE;
    else
        axis += DEAD_ZONE;

    return (float)axis * 0.065f;
}

static qword_t *draw_cursor(qword_t *q)
{
    unsigned int row;

    int x = (int)cursor_x;
    int y = (int)cursor_y;

    for (row = 0; row < CURSOR_ROWS; row++) {
        const char *pixel = cursor_shape[row];
        int col;

        for (col = 0; pixel[col]; col++) {
            int px = x + col * CURSOR_SCALE;
            int py = y + row * CURSOR_SCALE;

            if (pixel[col] == 'K') {
                q = draw_clear(
                    q, 0, px, py,
                    CURSOR_SCALE, CURSOR_SCALE,
                    8, 12, 20
                );
            } else if (pixel[col] == 'W') {
                q = draw_clear(
                    q, 0, px, py,
                    CURSOR_SCALE, CURSOR_SCALE,
                    245, 248, 255
                );
            }
        }
    }

    return q;
}

static qword_t *draw_selection_box(qword_t *q)
{
    int x1, y1, x2, y2;
    int left, top, width, height;

    if (!selection_active)
        return q;

    x1 = selection_start_x;
    y1 = selection_start_y;
    x2 = (int)cursor_x;
    y2 = (int)cursor_y;

    left = (x1 < x2) ? x1 : x2;
    top = (y1 < y2) ? y1 : y2;
    width = abs(x2 - x1);
    height = abs(y2 - y1);

    if (width < 1)
        width = 1;
    if (height < 1)
        height = 1;

    /* Contorno branco da selecao. */
    q = draw_clear(q, 0, left, top, width + 1, 2,
                   245, 248, 255);

    q = draw_clear(q, 0, left, top + height - 1,
                   width + 1, 2, 245, 248, 255);

    q = draw_clear(q, 0, left, top, 2, height + 1,
                   245, 248, 255);

    q = draw_clear(q, 0, left + width - 1, top,
                   2, height + 1, 245, 248, 255);

    return q;
}

static void apply_selection(void)
{
    int x1 = selection_start_x;
    int y1 = selection_start_y;
    int x2 = (int)cursor_x;
    int y2 = (int)cursor_y;
    int dx = x2 - x1;
    int dy = y2 - y1;
    int left = (x1 < x2) ? x1 : x2;
    int top = (y1 < y2) ? y1 : y2;
    int right = (x1 > x2) ? x1 : x2;
    int bottom = (y1 > y2) ? y1 : y2;
    int i;

    /* Movimento pequeno: clique simples. */
    if (dx >= -5 && dx <= 5 && dy >= -5 && dy <= 5) {
        int hit = -1;

        for (i = 0; i < TEST_UNIT_COUNT; i++) {
            if (x2 >= unit_x[i] && x2 <= unit_x[i] + 26 &&
                y2 >= unit_y[i] && y2 <= unit_y[i] + 18) {
                hit = i;
                break;
            }
        }

        /* Clique em unidade seleciona somente ela.
           Clique no vazio limpa a selecao. */
        for (i = 0; i < TEST_UNIT_COUNT; i++)
            unit_selected[i] = (i == hit);

        return;
    }

    /* Arrasto: seleciona unidades que cruzam a caixa. */
    for (i = 0; i < TEST_UNIT_COUNT; i++) {
        int ux1 = unit_x[i];
        int uy1 = unit_y[i];
        int ux2 = ux1 + 26;
        int uy2 = uy1 + 18;

        unit_selected[i] =
            (ux2 >= left && ux1 <= right &&
             uy2 >= top && uy1 <= bottom);
    }
}

static void update_unit_movement(void)
{
    int i;
    int count = 0;
    int sum_x = 0;
    int sum_y = 0;

    if (!move_active)
        return;

    for (i = 0; i < TEST_UNIT_COUNT; i++) {
        if (unit_selected[i]) {
            sum_x += unit_x[i] + 13;
            sum_y += unit_y[i] + 9;
            count++;
        }
    }

    if (count == 0) {
        move_active = 0;
        return;
    }

    move_dx = right_marker_x - sum_x / count;
    move_dy = right_marker_y - sum_y / count;

    if (move_dx == 0 && move_dy == 0) {
        move_active = 0;
        return;
    }

    if (move_dx > 2) move_dx = 2;
    if (move_dx < -2) move_dx = -2;
    if (move_dy > 2) move_dy = 2;
    if (move_dy < -2) move_dy = -2;

    for (i = 0; i < TEST_UNIT_COUNT; i++) {
        if (unit_selected[i]) {
            unit_x[i] += move_dx;
            unit_y[i] += move_dy;
        }
    }
}

static qword_t *draw_test_units(qword_t *q)
{
    int i;

    for (i = 0; i < TEST_UNIT_COUNT; i++) {
        int x = unit_x[i];
        int y = unit_y[i];

        /* Corpo do veiculo. */
        q = draw_clear(q, 0, x, y + 4, 26, 12,
                       125, 145, 105);

        /* Cabine e torre. */
        q = draw_clear(q, 0, x + 7, y, 12, 9,
                       165, 180, 135);

        /* Esteiras. */
        q = draw_clear(q, 0, x + 2, y + 15, 22, 3,
                       65, 75, 65);

        if (unit_selected[i]) {
            /* Contorno verde: unidade selecionada. */
            q = draw_clear(q, 0, x - 2, y - 2, 30, 2,
                           70, 255, 110);
            q = draw_clear(q, 0, x - 2, y + 18, 30, 2,
                           70, 255, 110);
            q = draw_clear(q, 0, x - 2, y - 2, 2, 22,
                           70, 255, 110);
            q = draw_clear(q, 0, x + 26, y - 2, 2, 22,
                           70, 255, 110);
        }
    }

    return q;
}

static qword_t *draw_right_marker(qword_t *q)
{
    int x;
    int y;

    if (!right_marker_active)
        return q;

    x = right_marker_x;
    y = right_marker_y;

    /* Mira laranja no ponto do comando. */
    q = draw_clear(q, 0, x - 8, y - 1, 16, 2, 255, 180, 70);
    q = draw_clear(q, 0, x - 1, y - 8, 2, 16, 255, 180, 70);
    q = draw_clear(q, 0, x - 2, y - 2, 4, 4, 255, 210, 110);

    return q;
}

static void draw_screen(void)
{
    qword_t *q = packet->data;

    q = draw_setup_environment(q, 0, &frame, &z);

    /* Fundo escuro para destacar o cursor. */
    q = draw_clear(
        q, 0, 0, 0,
        SCREEN_W, SCREEN_H,
        12, 20, 34
    );

    /* Pequeno indicador de clique no canto superior. */
    if (click_left) {
        q = draw_clear(q, 0, 20, 20, 12, 4, 80, 220, 255);
        q = draw_clear(q, 0, 20, 20, 4, 12, 80, 220, 255);
    }

    if (click_right) {
        q = draw_clear(q, 0, 40, 20, 12, 4, 255, 180, 70);
        q = draw_clear(q, 0, 40, 20, 4, 12, 255, 180, 70);
    }

    q = draw_test_units(q);
    q = draw_selection_box(q);
    q = draw_right_marker(q);
    q = draw_cursor(q);
    q = draw_finish(q);

    dma_channel_send_normal(
        DMA_CHANNEL_GIF,
        packet->data,
        q - packet->data,
        0,
        0
    );

    draw_wait_finish();
    graph_wait_vsync();
}

int main(void)
{
    struct padButtonStatus buttons;

    u32 old_pad = 0;
    u32 current_pad;
    u32 new_pad;

    printf("MOUSE VIRTUAL PS2\n");

    if (initialize_pad() < 0) {
        printf("Falha ao inicializar controle.\n");
        SleepThread();
        return 1;
    }

    if (initialize_graphics() < 0) {
        printf("Falha ao inicializar graficos.\n");
        SleepThread();
        return 1;
    }

    while (1) {
        int state = padGetState(PAD_PORT, PAD_SLOT);

        if ((state == PAD_STATE_STABLE ||
             state == PAD_STATE_FINDCTP1) &&
            padRead(PAD_PORT, PAD_SLOT, &buttons)) {

            current_pad = 0xFFFFu ^ buttons.btns;
            new_pad = current_pad & ~old_pad;
            old_pad = current_pad;

            cursor_x += axis_speed(buttons.ljoy_h);
            cursor_y += axis_speed(buttons.ljoy_v);

            if (cursor_x < 0)
                cursor_x = 0;

            if (cursor_y < 0)
                cursor_y = 0;

            if (cursor_x > SCREEN_W - 24)
                cursor_x = SCREEN_W - 24;

            if (cursor_y > SCREEN_H - 30)
                cursor_y = SCREEN_H - 30;

            /* X inicia e mantem a caixa enquanto estiver pressionado. */
            if (new_pad & PAD_CROSS) {
                selection_start_x = (int)cursor_x;
                selection_start_y = (int)cursor_y;
                selection_active = 1;
            }

            /* Ao soltar X, confirma as unidades dentro da caixa. */
            if (click_left &&
                !(current_pad & PAD_CROSS) &&
                selection_active) {
                apply_selection();
                selection_active = 0;
            }

            click_left = (current_pad & PAD_CROSS) != 0;

            if (!click_left)
                selection_active = 0;

            /* O representa o clique do botao direito. */
            click_right = (new_pad & PAD_CIRCLE) != 0;
            if (click_right) {
                right_marker_x = (int)cursor_x;
                right_marker_y = (int)cursor_y;
                right_marker_active = 1;
                move_active = 1;
            }
        } else {
            click_left = 0;
            click_right = 0;
            selection_active = 0;
        }

        update_unit_movement();

        draw_screen();
    }

    return 0;
}
