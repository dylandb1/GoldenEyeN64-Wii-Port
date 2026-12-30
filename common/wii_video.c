#include "wii_video.h"

#include <gccore.h>
#include <malloc.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <wiiuse/wpad.h>

#define FIFO_SIZE (512 * 1024) /* a busy frame is about 200 KB */
#define BUFFERS   3 /* one on the screen, one that is ready and one GX draws in */

static void *xfb[BUFFERS];
static int current_xfb;
static void *volatile finished; /* last frame that may go to the screen */
static bool drawing;            /* GX is still busy with the previous frame */
static GXRModeObj *mode;

/* GX has finished the frame (interrupt): show it at the next refresh. */
static void on_draw_done(void)
{
    if (finished) {
        VIDEO_SetNextFramebuffer(finished);
        VIDEO_Flush();
    }
}

void video_init(uint8_t red, uint8_t green, uint8_t blue)
{
    GXColor background = {red, green, blue, 255};
    void *fifo;

    VIDEO_Init();
    PAD_Init();
    WPAD_Init();

    mode = VIDEO_GetPreferredMode(NULL);
    if (mode->viTVMode >> 2 == VI_PAL) /* 50 Hz; the game was made for 60 */
        mode = &TVEurgb60Hz480IntDf;
    for (int i = 0; i < BUFFERS; i++) {
        xfb[i] = MEM_K0_TO_K1(SYS_AllocateFramebuffer(mode));
        VIDEO_ClearFrameBuffer(mode, xfb[i], COLOR_BLACK);
    }
    VIDEO_Configure(mode);
    VIDEO_SetNextFramebuffer(xfb[0]);
    VIDEO_SetBlack(false);
    VIDEO_Flush();
    VIDEO_WaitVSync();
    if (mode->viTVMode & VI_NON_INTERLACE)
        VIDEO_WaitVSync();
    current_xfb = 1;

    fifo = memalign(32, FIFO_SIZE);
    memset(fifo, 0, FIFO_SIZE);
    GX_Init(fifo, FIFO_SIZE);
    GX_SetCopyClear(background, GX_MAX_Z24);
    GX_SetViewport(0, 0, mode->fbWidth, mode->efbHeight, 0, 1);
    GX_SetScissor(0, 0, mode->fbWidth, mode->efbHeight);
    GX_SetDispCopyYScale(GX_GetYScaleFactor(mode->efbHeight, mode->xfbHeight));
    GX_SetDispCopySrc(0, 0, mode->fbWidth, mode->efbHeight);
    GX_SetDispCopyDst(mode->fbWidth, mode->xfbHeight);
    GX_SetCopyFilter(mode->aa, mode->sample_pattern, GX_TRUE, mode->vfilter);
    GX_SetFieldMode(mode->field_rendering,
                    mode->viHeight == 2 * mode->xfbHeight ? GX_ENABLE : GX_DISABLE);
    GX_SetPixelFmt(GX_PF_RGB8_Z24, GX_ZC_LINEAR);
    GX_SetDispCopyGamma(GX_GM_1_0);
    GX_SetDrawDoneCallback(on_draw_done);
}

const void *video_shown(int *width, int *height)
{
    *width = mode->fbWidth;
    *height = mode->xfbHeight;
    return finished;
}

int video_width(void) { return mode->fbWidth; }
int video_height(void) { return mode->efbHeight; }

/* Copies the drawn frame to memory and clears the drawing surface. */
static void copy_and_clear(bool show)
{
    /* GX may be one frame behind, no more. That way the processor rarely has to wait. */
    if (drawing)
        GX_WaitDrawDone();
    /* The copy also clears the depth buffer; that only works while writing is on. */
    GX_SetZMode(GX_TRUE, GX_LEQUAL, GX_TRUE);
    GX_SetColorUpdate(GX_TRUE);
    GX_CopyDisp(xfb[current_xfb], GX_TRUE);
    if (show) {
        finished = xfb[current_xfb];
        current_xfb = (current_xfb + 1) % BUFFERS;
    }
    GX_SetDrawDone();
    drawing = true;
}

void video_finish(void)
{
    if (drawing)
        GX_WaitDrawDone();
    drawing = false;
    GX_DrawDone();
}

void video_swap(void)
{
    copy_and_clear(true);
}

void video_discard(void)
{
    copy_and_clear(false);
}

void video_present(void)
{
    video_swap();
    VIDEO_WaitVSync();
}

void video_console(void)
{
    CON_Init(xfb[current_xfb], 20, 20, mode->fbWidth, mode->xfbHeight,
             mode->fbWidth * VI_DISPLAY_PIX_SZ);
    VIDEO_SetNextFramebuffer(xfb[current_xfb]);
    VIDEO_SetBlack(false);
    VIDEO_Flush();
}

bool video_should_quit(void)
{
    WPAD_ScanPads();
    PAD_ScanPads();
    return (WPAD_ButtonsDown(0) & WPAD_BUTTON_HOME) || (PAD_ButtonsDown(0) & PAD_BUTTON_START);
}

void video_log(const char *format, ...)
{
    char line[256];
    va_list args;

    va_start(args, format);
    vsnprintf(line, sizeof(line), format, args);
    va_end(args);
    SYS_Report("%s", line);
}
