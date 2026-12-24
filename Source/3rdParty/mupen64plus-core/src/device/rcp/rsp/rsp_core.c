/* * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * *
 *   Mupen64plus - rsp_core.c                                              *
 *   Mupen64Plus homepage: https://mupen64plus.org/                        *
 *   Copyright (C) 2014 Bobby Smiles                                       *
 *                                                                         *
 *   This program is free software; you can redistribute it and/or modify  *
 *   it under the terms of the GNU General Public License as published by  *
 *   the Free Software Foundation; either version 2 of the License, or     *
 *   (at your option) any later version.                                   *
 *                                                                         *
 *   This program is distributed in the hope that it will be useful,       *
 *   but WITHOUT ANY WARRANTY; without even the implied warranty of        *
 *   MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the         *
 *   GNU General Public License for more details.                          *
 *                                                                         *
 *   You should have received a copy of the GNU General Public License     *
 *   along with this program; if not, write to the                         *
 *   Free Software Foundation, Inc.,                                       *
 *   51 Franklin Street, Fifth Floor, Boston, MA 02110-1301, USA.          *
 * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * */

#include "rsp_core.h"

#include <string.h>

#include "device/memory/memory.h"
#include "device/r4300/r4300_core.h"
#include "device/rcp/mi/mi_controller.h"
#include "device/rcp/rdp/rdp_core.h"
#include "device/rcp/ri/ri_controller.h"
#include "device/rdram/rdram.h"
#include "device/device.h"
#include "main/main.h"
#include "main/netplay.h"
#include "main/rom.h"
#if defined(PROFILE)
#include "main/profile.h"
#endif
#include "plugin/plugin.h"
#include "api/callbacks.h"

static void do_sp_dma(struct rsp_core* sp, const struct sp_dma* dma)
{
    unsigned int i,j;

    unsigned int l = dma->length;

    unsigned int length = ((l & 0xfff) | 7) + 1;
    unsigned int count = ((l >> 12) & 0xff) + 1;
    unsigned int skip = ((l >> 20) & 0xfff);

    unsigned int memaddr = dma->memaddr & 0xff8;
    unsigned int dramaddr = dma->dramaddr & 0xfffff8;

    unsigned char *spmem = (unsigned char*)sp->mem + (dma->memaddr & 0x1000);
    unsigned char *dram = (unsigned char*)sp->ri->rdram->dram;

    if (dma->dir == SP_DMA_READ)
    {
        for(j=0; j<count; j++) {
            for(i=0; i<length; i++) {
                dram[(dramaddr^S8) & 0x7fffff] = spmem[(memaddr^S8) & 0xfff];
                memaddr++;
                dramaddr++;
            }
            if (dramaddr <= 0x800000)
                post_framebuffer_write(&sp->dp->fb, dramaddr - length, length);
            dramaddr+=skip;
        }

        sp->regs[SP_MEM_ADDR_REG] = memaddr & 0xfff;
        sp->regs[SP_DRAM_ADDR_REG] = dramaddr & 0xffffff;
        sp->regs[SP_RD_LEN_REG] = 0xff8;
    }
    else
    {
        for(j=0; j<count; j++) {
            if (dramaddr < 0x800000)
                pre_framebuffer_read(&sp->dp->fb, dramaddr);

            for(i=0; i<length; i++) {
                spmem[(memaddr^S8) & 0xfff] = dram[(dramaddr^S8) & 0x7fffff];
                memaddr++;
                dramaddr++;
            }
            dramaddr+=skip;
        }

        sp->regs[SP_MEM_ADDR_REG] = memaddr & 0xfff;
        sp->regs[SP_DRAM_ADDR_REG] = dramaddr & 0xffffff;
        sp->regs[SP_RD_LEN_REG] = 0xff8;
    }

    /* schedule end of dma event */
    cp0_update_count(sp->mi->r4300);
    add_interrupt_event(&sp->mi->r4300->cp0, RSP_DMA_EVT, (count * length) / 8);
}

static void fifo_push(struct rsp_core* sp, uint32_t dir)
{
    if (sp->regs[SP_DMA_FULL_REG])
    {
        DebugMessage(M64MSG_WARNING, "RSP DMA attempted but FIFO queue already full.");
        return;
    }

    if (sp->regs[SP_DMA_BUSY_REG])
    {
        sp->fifo[1].dir = dir;
        sp->fifo[1].length = dir == SP_DMA_READ ? sp->regs[SP_WR_LEN_REG] : sp->regs[SP_RD_LEN_REG];
        sp->fifo[1].memaddr = sp->regs[SP_MEM_ADDR_REG];
        sp->fifo[1].dramaddr = sp->regs[SP_DRAM_ADDR_REG];
        sp->regs[SP_DMA_FULL_REG] = 1;
        sp->regs[SP_STATUS_REG] |= SP_STATUS_DMA_FULL;
    }
    else
    {
        sp->fifo[0].dir = dir;
        sp->fifo[0].length = dir == SP_DMA_READ ? sp->regs[SP_WR_LEN_REG] : sp->regs[SP_RD_LEN_REG];
        sp->fifo[0].memaddr = sp->regs[SP_MEM_ADDR_REG];
        sp->fifo[0].dramaddr = sp->regs[SP_DRAM_ADDR_REG];
        sp->regs[SP_DMA_BUSY_REG] = 1;
        sp->regs[SP_STATUS_REG] |= SP_STATUS_DMA_BUSY;

        do_sp_dma(sp, &sp->fifo[0]);
    }
}

static void fifo_pop(struct rsp_core* sp)
{
    if (sp->regs[SP_DMA_FULL_REG])
    {
        sp->fifo[0].dir = sp->fifo[1].dir;
        sp->fifo[0].length = sp->fifo[1].length;
        sp->fifo[0].memaddr = sp->fifo[1].memaddr;
        sp->fifo[0].dramaddr = sp->fifo[1].dramaddr;
        sp->regs[SP_DMA_FULL_REG] = 0;
        sp->regs[SP_STATUS_REG] &= ~SP_STATUS_DMA_FULL;

        do_sp_dma(sp, &sp->fifo[0]);
    }
    else
    {
        sp->regs[SP_DMA_BUSY_REG] = 0;
        sp->regs[SP_STATUS_REG] &= ~SP_STATUS_DMA_BUSY;
    }
}

static void update_sp_status(struct rsp_core* sp, uint32_t w)
{
    /* clear / set halt */
    if ((w & 0x3) == 0x1) sp->regs[SP_STATUS_REG] &= ~SP_STATUS_HALT;
    if ((w & 0x3) == 0x2) sp->regs[SP_STATUS_REG] |= SP_STATUS_HALT;

    /* clear broke */
    if (w & 0x4) sp->regs[SP_STATUS_REG] &= ~SP_STATUS_BROKE;

    /* clear SP interrupt */
    if ((w & 0x18) == 0x8)
    {
        clear_rcp_interrupt(sp->mi, MI_INTR_SP);
    }
    /* set SP interrupt */
    if ((w & 0x18) == 0x10)
    {
        signal_rcp_interrupt(sp->mi, MI_INTR_SP);
    }

    /* clear / set single step */
    if ((w & 0x60) == 0x20) sp->regs[SP_STATUS_REG] &= ~SP_STATUS_SSTEP;
    if ((w & 0x60) == 0x40) sp->regs[SP_STATUS_REG] |= SP_STATUS_SSTEP;

    /* clear / set interrupt on break */
    if ((w & 0x180) == 0x80) sp->regs[SP_STATUS_REG] &= ~SP_STATUS_INTR_BREAK;
    if ((w & 0x180) == 0x100) sp->regs[SP_STATUS_REG] |= SP_STATUS_INTR_BREAK;

    /* clear / set signal 0 */
    if ((w & 0x600) == 0x200) sp->regs[SP_STATUS_REG] &= ~SP_STATUS_SIG0;
    if ((w & 0x600) == 0x400) sp->regs[SP_STATUS_REG] |= SP_STATUS_SIG0;

    /* clear / set signal 1 */
    if ((w & 0x1800) == 0x800) sp->regs[SP_STATUS_REG] &= ~SP_STATUS_SIG1;
    if ((w & 0x1800) == 0x1000) sp->regs[SP_STATUS_REG] |= SP_STATUS_SIG1;

    /* clear / set signal 2 */
    if ((w & 0x6000) == 0x2000) sp->regs[SP_STATUS_REG] &= ~SP_STATUS_SIG2;
    if ((w & 0x6000) == 0x4000) sp->regs[SP_STATUS_REG] |= SP_STATUS_SIG2;

    /* clear / set signal 3 */
    if ((w & 0x18000) == 0x8000) sp->regs[SP_STATUS_REG] &= ~SP_STATUS_SIG3;
    if ((w & 0x18000) == 0x10000) sp->regs[SP_STATUS_REG] |= SP_STATUS_SIG3;

    /* clear / set signal 4 */
    if ((w & 0x60000) == 0x20000) sp->regs[SP_STATUS_REG] &= ~SP_STATUS_SIG4;
    if ((w & 0x60000) == 0x40000) sp->regs[SP_STATUS_REG] |= SP_STATUS_SIG4;

    /* clear / set signal 5 */
    if ((w & 0x180000) == 0x80000) sp->regs[SP_STATUS_REG] &= ~SP_STATUS_SIG5;
    if ((w & 0x180000) == 0x100000) sp->regs[SP_STATUS_REG] |= SP_STATUS_SIG5;

    /* clear / set signal 6 */
    if ((w & 0x600000) == 0x200000) sp->regs[SP_STATUS_REG] &= ~SP_STATUS_SIG6;
    if ((w & 0x600000) == 0x400000) sp->regs[SP_STATUS_REG] |= SP_STATUS_SIG6;

    /* clear / set signal 7 */
    if ((w & 0x1800000) == 0x800000) sp->regs[SP_STATUS_REG] &= ~SP_STATUS_SIG7;
    if ((w & 0x1800000) == 0x1000000) sp->regs[SP_STATUS_REG] |= SP_STATUS_SIG7;

    if (sp->rsp_task_locked && (get_event(&sp->mi->r4300->cp0.q, SP_INT))) return;
    if (!((w & 0x3) == 1) && !(w & 0x4) && !sp->rsp_task_locked)
        return;

    if (!(sp->regs[SP_STATUS_REG] & SP_STATUS_HALT))
        do_SP_Task(sp);
}

/* Graphics frame pacing.
 *
 * The emulator renders a display list in (almost) zero emulated time, while
 * the real RDP can need several VI periods for it. Games which advance their
 * animations by a fixed step per rendered frame therefore run too fast.
 * For ROMs with "GfxFrameVIs=N" in mupen64plus.ini the DP interrupt of a new
 * frame is raised no sooner than (N - 0.5) VI periods after the retrace which
 * follows the previous one, so a game which swaps buffers on retrace gets one
 * frame per N VIs. Frames which already take that long are not affected.
 *
 * On a real console the RDP load, and therefore N, differs from scene to
 * scene. For the intros of a few ROMs the value of N was measured per scene
 * on an NTSC console; the scene is recognised by the width of the picture and
 * the size of the display list. Everywhere else N comes from the database.
 * Values are kept in half VIs, so that 9 means frames of 4 and 5 VIs. */
#define DP_INT_DEFAULT_DELAY 4000

#define PACING_CONFIRM_FRAMES 4
#define PACING_LOST_FRAMES 150
#define PACING_TITLE_MIN_FRAMES 30
#define PACING_TITLE_EXIT_FRAMES 90
#define PACING_MENU_OPEN_FRAMES 90
#define PACING_PAUSE_VIS 30

enum { PACING_PROFILE_NONE, PACING_PROFILE_KNIFE_EDGE, PACING_PROFILE_TGR2 };

struct pacing_scene
{
    uint16_t min_size;
    uint16_t max_size;
    uint8_t half_vis;
    uint16_t min_frames; /* the scene is not left before this many frames */
};

/* Knife Edge attract mode, 320 pixel wide part, in the order of playback.
 * The first entry means "not in the intro". */
static const struct pacing_scene l_knife_scenes[] =
{
    {    0,    0, 0,   0 },
    { 2000, 2560, 2, 120 }, /* stars and sun */
    { 3850, 4160, 4,  60 }, /* planets */
    { 4200, 4400, 6, 300 }, /* space station */
    { 1150, 1700, 4, 360 }, /* leaving the station */
    { 2080, 3100, 6, 300 }, /* landing */
    { 1900, 2130, 4, 300 }, /* canyon */
    {  900, 1130, 4,   0 }  /* story text */
};

#define KNIFE_SCENE_COUNT (sizeof(l_knife_scenes) / sizeof(l_knife_scenes[0]))

static unsigned int l_profile;
static unsigned int l_scene;
static unsigned int l_scene_frames;
static unsigned int l_next_count;
static unsigned int l_lost_count;
static unsigned int l_title_count;
static unsigned int l_since_title;
static int l_seen_letters;
static unsigned int l_half_vi_carry;
static unsigned int l_menu_open_frames;
static int l_seen_menu;
static int l_long_pause;

static uint32_t l_paced_retrace_count;
static uint32_t l_paced_vi_origin;
static int l_paced_frame_valid;

static void reset_pacing(void)
{
    static const char* const knife[] = {
        "8043D829FCD4F8F72DD81E5C6DDE916F", /* U */
        "436BA873E9466AAB237D9429348A5F70"  /* J */
    };
    static const char* const tgr2[] = {
        "1FA409FCAC007DDECCC4CF439A0D8DAE", /* U */
        "B10D781EC625CA45713FD34E5096C24A"  /* J */
    };
    unsigned int i;

    l_profile = PACING_PROFILE_NONE;
    for (i = 0; i < 2; ++i)
    {
        if (!strcmp(ROM_SETTINGS.MD5, knife[i]))
            l_profile = PACING_PROFILE_KNIFE_EDGE;
        if (!strcmp(ROM_SETTINGS.MD5, tgr2[i]))
            l_profile = PACING_PROFILE_TGR2;
    }

    l_scene = 0;
    l_next_count = l_lost_count = 0;
    l_title_count = l_since_title = 0;
    l_seen_letters = 0;
    l_half_vi_carry = 0;
    l_menu_open_frames = 0;
    l_seen_menu = 0;
    l_long_pause = 0;
    l_paced_frame_valid = 0;
}

static int in_scene(unsigned int scene, uint32_t size)
{
    return scene < KNIFE_SCENE_COUNT
        && size >= l_knife_scenes[scene].min_size
        && size <= l_knife_scenes[scene].max_size;
}

static void set_knife_scene(unsigned int scene)
{
    l_scene = scene;
    l_scene_frames = 0;
    l_next_count = l_lost_count = 0;
}

static uint32_t knife_half_vis(uint32_t size, uint32_t width, uint32_t base)
{
    if (width == 640)
    {
        if (l_scene != 0)
        {
            set_knife_scene(0);
            l_title_count = 0;
        }

        if (size == 536) /* title picture */
        {
            ++l_title_count;
            l_since_title = 0;
            return 12;
        }

        if (++l_since_title > PACING_TITLE_EXIT_FRAMES)
            l_title_count = 0;

        if (size == 400) /* flying letters */
        {
            l_seen_letters = 1;
            return 6;
        }

        /* the same size is used by the publisher logo and, after the
         * letters, by the title picture before its subtitle appears */
        if (size == 528)
            return l_seen_letters ? 12 : 5;

        return base;
    }

    if (width != 320)
        return base;

    l_seen_letters = 0;

    if (l_scene == 0)
    {
        /* only the title screen may lead into the intro, never a menu */
        if (l_title_count >= PACING_TITLE_MIN_FRAMES && in_scene(1, size))
        {
            l_title_count = 0;
            set_knife_scene(1);
        }
        else
        {
            if (++l_since_title > PACING_TITLE_EXIT_FRAMES)
                l_title_count = 0;
            return base;
        }
    }
    else if (++l_scene_frames, in_scene(l_scene, size))
    {
        l_next_count = l_lost_count = 0;
    }
    else
    {
        l_next_count = (l_scene_frames > l_knife_scenes[l_scene].min_frames
                        && in_scene(l_scene + 1, size)) ? l_next_count + 1 : 0;

        if (l_next_count >= PACING_CONFIRM_FRAMES)
            set_knife_scene(l_scene + 1);
        else if (++l_lost_count > PACING_LOST_FRAMES)
        {
            set_knife_scene(0);
            return base;
        }
    }

    return l_knife_scenes[l_scene].half_vis;
}

/* Top Gear Rally 2: the waving flag behind the main menu. While the menu is
 * sliding in, its display list is still shorter than that of the complete menu,
 * so those frames are recognised by what comes before them: the last company
 * logo at boot and, once the menu has been shown, a different video mode, a
 * much longer display list or a long pause (attract race, leaving it). */
static uint32_t tgr2_half_vis(uint32_t size, uint32_t width, uint32_t base)
{
    if (l_seen_menu && (width != 1280 || size > 10240 || l_long_pause))
        l_menu_open_frames = PACING_MENU_OPEN_FRAMES;

    if (width != 1280)
    {
        if (!l_seen_menu)
            l_menu_open_frames = 0;
        return base;
    }

    if (size >= 3840 && size <= 3904) /* Saffire logo */
    {
        l_menu_open_frames = PACING_MENU_OPEN_FRAMES;
        return base;
    }

    if (size >= 8192 && size <= 10240) /* complete main menu */
    {
        l_seen_menu = 1;
        l_menu_open_frames = 0;
        return 9;
    }

    if (l_menu_open_frames > 0)
    {
        --l_menu_open_frames;
        if (size > 3904 && size < 8192)
            return 9;
    }

    return base;
}

/* minimum length of the current frame in half VIs */
static uint32_t frame_half_vis(uint32_t size, uint32_t width)
{
    uint32_t base = 2 * ROM_PARAMS.gfxframevis;

    /* the measured values assume the database default */
    if (ROM_PARAMS.gfxframevis != 2)
        return base;

    if (l_profile == PACING_PROFILE_KNIFE_EDGE)
        return knife_half_vis(size, width, base);

    if (l_profile == PACING_PROFILE_TGR2)
        return tgr2_half_vis(size, width, base);

    return base;
}

static uint32_t next_dp_int_delay(struct rsp_core* sp, uint32_t list_size)
{
    const uint32_t* cp0_regs = r4300_cp0_regs(&sp->mi->r4300->cp0);
    const unsigned int* next_vi;
    uint32_t now, origin, vi_period, period, retrace, half_vis, vis;
    uint32_t delay = DP_INT_DEFAULT_DELAY;
    int32_t remaining;

    /* netplay peers must have identical timing, so keep the stock behaviour */
    if (ROM_PARAMS.gfxframevis == 0 || netplay_is_init())
        return delay;

    /* Pace once per displayed frame: a game may submit several graphics
     * tasks between two buffer swaps. */
    origin = g_dev.vi.regs[VI_ORIGIN_REG];
    if (l_paced_frame_valid && origin == l_paced_vi_origin)
        return delay;

    vi_period = (uint32_t)g_dev.vi.delay;
    next_vi = get_event(&sp->mi->r4300->cp0.q, VI_INT);
    if (vi_period == 0 || next_vi == NULL)
        return delay;

    now = cp0_regs[CP0_COUNT_REG];
    l_long_pause = l_paced_frame_valid
        && (int32_t)(now - l_paced_retrace_count) > (int32_t)(PACING_PAUSE_VIS * vi_period);
    half_vis = frame_half_vis(list_size, g_dev.vi.regs[VI_WIDTH_REG]) + l_half_vi_carry;
    vis = half_vis / 2;
    l_half_vi_carry = half_vis % 2;
    period = vi_period / 2 * (2 * vis - 1);

    if (l_paced_frame_valid)
    {
        remaining = (int32_t)(l_paced_retrace_count + period - now);

        /* larger values are stale (e.g. after loading a savestate) */
        if (remaining > (int32_t)delay && (uint32_t)remaining <= period + vi_period)
            delay = (uint32_t)remaining;
    }

    /* remember the first retrace after this DP interrupt */
    retrace = *next_vi;
    while ((int32_t)(now + delay - retrace) >= 0)
        retrace += vi_period;

    l_paced_retrace_count = retrace;
    l_paced_vi_origin = origin;
    l_paced_frame_valid = 1;

    return delay;
}

void init_rsp(struct rsp_core* sp,
              uint32_t* sp_mem,
              struct mi_controller* mi,
              struct rdp_core* dp,
              struct ri_controller* ri)
{
    sp->mem = sp_mem;
    sp->mi = mi;
    sp->dp = dp;
    sp->ri = ri;
}

void poweron_rsp(struct rsp_core* sp)
{
    memset(sp->mem, 0, SP_MEM_SIZE);
    memset(sp->regs, 0, SP_REGS_COUNT*sizeof(uint32_t));
    memset(sp->regs2, 0, SP_REGS2_COUNT*sizeof(uint32_t));
    memset(sp->fifo, 0, SP_DMA_FIFO_SIZE*sizeof(struct sp_dma));

    reset_pacing();

    sp->rsp_task_locked = 0;
    sp->mi->r4300->cp0.interrupt_unsafe_state &= ~INTR_UNSAFE_RSP;
    sp->regs[SP_STATUS_REG] = 1;
    sp->regs[SP_RD_LEN_REG] = 0xff8;
    sp->regs[SP_WR_LEN_REG] = 0xff8;
}


void read_rsp_mem(void* opaque, uint32_t address, uint32_t* value)
{
    struct rsp_core* sp = (struct rsp_core*)opaque;
    uint32_t addr = rsp_mem_address(address);

    *value = sp->mem[addr];
}

void write_rsp_mem(void* opaque, uint32_t address, uint32_t value, uint32_t mask)
{
    struct rsp_core* sp = (struct rsp_core*)opaque;
    uint32_t addr = rsp_mem_address(address);

    masked_write(&sp->mem[addr], value, mask);
}


void read_rsp_regs(void* opaque, uint32_t address, uint32_t* value)
{
    struct rsp_core* sp = (struct rsp_core*)opaque;
    uint32_t reg = rsp_reg(address);

    *value = sp->regs[reg];

    if (reg == SP_SEMAPHORE_REG)
    {
        sp->regs[SP_SEMAPHORE_REG] = 1;
    }
}

void write_rsp_regs(void* opaque, uint32_t address, uint32_t value, uint32_t mask)
{
    struct rsp_core* sp = (struct rsp_core*)opaque;
    uint32_t reg = rsp_reg(address);

    switch(reg)
    {
    case SP_STATUS_REG:
        update_sp_status(sp, value & mask);
    case SP_DMA_FULL_REG:
    case SP_DMA_BUSY_REG:
        return;
    }

    masked_write(&sp->regs[reg], value, mask);

    switch(reg)
    {
    case SP_RD_LEN_REG:
        fifo_push(sp, SP_DMA_WRITE);
        break;
    case SP_WR_LEN_REG:
        fifo_push(sp, SP_DMA_READ);
        break;
    case SP_SEMAPHORE_REG:
        sp->regs[SP_SEMAPHORE_REG] = 0;
        break;
    }
}


void read_rsp_regs2(void* opaque, uint32_t address, uint32_t* value)
{
    struct rsp_core* sp = (struct rsp_core*)opaque;
    uint32_t reg = rsp_reg2(address);

    if (reg < SP_REGS2_COUNT)
        *value = sp->regs2[reg];

    if (reg == SP_PC_REG)
        *value &= 0xffc;
}

void write_rsp_regs2(void* opaque, uint32_t address, uint32_t value, uint32_t mask)
{
    struct rsp_core* sp = (struct rsp_core*)opaque;
    uint32_t reg = rsp_reg2(address);

    if (reg == SP_PC_REG)
        mask &= 0xffc;

    if (reg < SP_REGS2_COUNT)
        masked_write(&sp->regs2[reg], value, mask);
}

void do_SP_Task(struct rsp_core* sp)
{
    uint32_t save_pc = sp->regs2[SP_PC_REG] & ~0xfff;

    uint32_t sp_delay_time;

    if (sp->mem[0xfc0/4] == 1)
    {
        /* OSTask data_size, read before the task runs */
        uint32_t list_size = sp->mem[0xff4/4];

        unprotect_framebuffers(&sp->dp->fb);

        //gfx.processDList();
        sp->regs2[SP_PC_REG] &= 0xfff;
#if defined(PROFILE)
        timed_section_start(TIMED_SECTION_GFX);
#endif
        rsp.doRspCycles(0xffffffff);
#if defined(PROFILE)
        timed_section_end(TIMED_SECTION_GFX);
#endif
        sp->regs2[SP_PC_REG] |= save_pc;
        new_frame();

        if (sp->mi->regs[MI_INTR_REG] & MI_INTR_DP)
        {
            sp->mi->regs[MI_INTR_REG] &= ~MI_INTR_DP;
            if (sp->dp->dpc_regs[DPC_STATUS_REG] & DPC_STATUS_FREEZE) {
                sp->dp->do_on_unfreeze |= DELAY_DP_INT;
            } else {
                cp0_update_count(sp->mi->r4300);
                add_interrupt_event(&sp->mi->r4300->cp0, DP_INT, next_dp_int_delay(sp, list_size));
            }
        }
        sp_delay_time = 1000;

        protect_framebuffers(&sp->dp->fb);
    }
    else if (sp->mem[0xfc0/4] == 2)
    {
        //audio.processAList();
        sp->regs2[SP_PC_REG] &= 0xfff;
#if defined(PROFILE)
        timed_section_start(TIMED_SECTION_AUDIO);
#endif
        rsp.doRspCycles(0xffffffff);
#if defined(PROFILE)
        timed_section_end(TIMED_SECTION_AUDIO);
#endif
        sp->regs2[SP_PC_REG] |= save_pc;

        sp_delay_time = 4000;
    }
    else
    {
        sp->regs2[SP_PC_REG] &= 0xfff;
        rsp.doRspCycles(0xffffffff);
        sp->regs2[SP_PC_REG] |= save_pc;

        sp_delay_time = 0;
    }

    sp->rsp_task_locked = 0;
    sp->mi->r4300->cp0.interrupt_unsafe_state &= ~INTR_UNSAFE_RSP;
    if ((sp->regs[SP_STATUS_REG] & (SP_STATUS_HALT | SP_STATUS_BROKE)) == 0)
    {
        sp->rsp_task_locked = 1;
        sp->mi->r4300->cp0.interrupt_unsafe_state |= INTR_UNSAFE_RSP;
        sp->mi->regs[MI_INTR_REG] |= MI_INTR_SP;
    }
    if (sp->mi->regs[MI_INTR_REG] & MI_INTR_SP)
    {
        cp0_update_count(sp->mi->r4300);
        add_interrupt_event(&sp->mi->r4300->cp0, SP_INT, sp_delay_time);
        sp->mi->regs[MI_INTR_REG] &= ~MI_INTR_SP;
    }

    sp->regs[SP_STATUS_REG] &=
        ~(SP_STATUS_TASKDONE | SP_STATUS_BROKE | SP_STATUS_HALT);
}

void rsp_interrupt_event(void* opaque)
{
    struct rsp_core* sp = (struct rsp_core*)opaque;

    if (!sp->rsp_task_locked)
    {
        sp->regs[SP_STATUS_REG] |=
            SP_STATUS_TASKDONE | SP_STATUS_BROKE | SP_STATUS_HALT;
    }

    if ((sp->regs[SP_STATUS_REG] & SP_STATUS_INTR_BREAK) != 0)
    {
        raise_rcp_interrupt(sp->mi, MI_INTR_SP);
    }
}

void rsp_end_of_dma_event(void* opaque)
{
    struct rsp_core* sp = (struct rsp_core*)opaque;
    fifo_pop(sp);
}
