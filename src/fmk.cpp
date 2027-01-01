/*
 * Adplug - Replayer for many OPL2/OPL3 audio file formats.
 * Copyright (C) 1999 - 2007 Simon Peter, <dn.tlp@gmx.net>, et al.
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2.1 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301  USA
 *
 * fmk.cpp - FM-Kingtracker v1.06 (.FMK) player
 *           by Dmitry Smagin <dmitry.s.smagin@gmail.com>
 *           fixes and enhancements by Ceroler Gray <cerolergray@gmail.com>
 * 
 * NOTES:
 * The player is based on the documentation provided with FMKING.EXE and
 * developed through ai-assisted reverse engineering
 * 
 * REFERENCES:
 * FM-Kingtracker (freeware) Copyright (c) 1998,1999 Sami Wilenius
 * https://web.archive.org/web/20050905064338/http://www.kolumbus.fi/sami.wilenius/
 *
 */

#include <stdlib.h>
#include <string.h>

#include "fmk.h"
#include "debug.h"

/* FMKING.EXE indexes F-num tables by the raw note nibble. */
static const uint16_t g_fnum_tab[32] = {
    0x0056, 0x0159, 0x016D, 0x0183, 0x019A, 0x01B3, 0x01CC, 0x01E8,
    0x0205, 0x0223, 0x0244, 0x0267, 0x028B, 0x0159, 0x016D, 0x0183,
    0x019A, 0x01B3, 0x01CC, 0x01E8, 0x0205, 0x0223, 0x0244, 0x0267,
    0x028B, 0x0159, 0x016D, 0x0183, 0x019A, 0x01B3, 0x0000, 0x3001
};

static uint16_t fnum_from_nibble(uint8_t nibble)
{
    return g_fnum_tab[nibble & 0x1F];
}

static void note_to_fb(uint8_t note, uint16_t *fnum, uint8_t *block)
{
    *fnum = fnum_from_nibble(note & 0x0F);
    *block = (uint8_t)((note >> 4) & 0x07);
}

/* Signed sine LFO and phase-increment tables, shared by vibrato and tremolo. */
static const signed char g_lfo_sine[256] = {
     1,    4,    7,   10,   13,   16,   20,   23,   26,   29,   32,   35,   38,   41,   44,   47,
    49,   52,   55,   58,   61,   63,   66,   69,   71,   74,   76,   79,   81,   84,   86,   88,
    90,   93,   95,   97,   99,  101,  103,  104,  106,  108,  109,  111,  112,  114,  115,  116,
   118,  119,  120,  121,  122,  123,  123,  124,  125,  125,  126,  126,  126,  127,  127,  127,
   127,  127,  127,  127,  126,  126,  125,  125,  124,  124,  123,  122,  121,  120,  119,  118,
   117,  116,  114,  113,  112,  110,  108,  107,  105,  103,  101,  100,   98,   96,   93,   91,
    89,   87,   85,   82,   80,   77,   75,   72,   70,   67,   65,   62,   59,   56,   53,   51,
    48,   45,   42,   39,   36,   33,   30,   27,   24,   21,   18,   15,   12,    8,    5,    2,
    -1,   -4,   -7,  -10,  -13,  -16,  -20,  -23,  -26,  -29,  -32,  -35,  -38,  -41,  -44,  -47,
   -49,  -52,  -55,  -58,  -61,  -63,  -66,  -69,  -71,  -74,  -76,  -79,  -81,  -84,  -86,  -88,
   -90,  -93,  -95,  -97,  -99, -101, -103, -104, -106, -108, -109, -111, -112, -114, -115, -116,
  -118, -119, -120, -121, -122, -123, -123, -124, -125, -125, -126, -126, -126, -127, -127, -127,
  -127, -127, -127, -127, -126, -126, -125, -125, -124, -124, -123, -122, -121, -120, -119, -118,
  -117, -116, -114, -113, -112, -110, -108, -107, -105, -103, -101, -100,  -98,  -96,  -93,  -91,
   -89,  -87,  -85,  -82,  -80,  -77,  -75,  -72,  -70,  -67,  -65,  -62,  -59,  -56,  -53,  -51,
   -48,  -45,  -42,  -39,  -36,  -33,  -30,  -27,  -24,  -21,  -18,  -15,  -12,   -8,   -5,   -2,
};

static const uint8_t g_speedtab[17] = {
    0, 1, 3, 5, 7, 9, 11, 13, 15, 17, 19, 21, 23, 25, 27, 29, 31
};

/* N0x alternate LFO tables from FMKING.EXE. */
static const signed char g_lfo_saw[256] = {
     127,  126,  125,  124,  123,  122,  121,  120,  119,  118,  117,  116,  115,  114,  113,  112,
     111,  110,  109,  108,  107,  106,  105,  104,  103,  102,  101,  100,   99,   98,   97,   96,
      95,   94,   93,   92,   91,   90,   89,   88,   87,   86,   85,   84,   83,   82,   81,   80,
      79,   78,   77,   76,   75,   74,   73,   72,   71,   70,   69,   68,   67,   66,   65,   64,
      63,   62,   61,   60,   59,   58,   57,   56,   55,   54,   53,   52,   51,   50,   49,   48,
      47,   46,   45,   44,   43,   42,   41,   40,   39,   38,   37,   36,   35,   34,   33,   32,
      31,   30,   29,   28,   27,   26,   25,   24,   23,   22,   21,   20,   19,   18,   17,   16,
      15,   14,   13,   12,   11,   10,    9,    8,    7,    6,    5,    4,    3,    2,    1,    0,
      -1,   -2,   -3,   -4,   -5,   -6,   -7,   -8,   -9,  -10,  -11,  -12,  -13,  -14,  -15,  -16,
     -17,  -18,  -19,  -20,  -21,  -22,  -23,  -24,  -25,  -26,  -27,  -28,  -29,  -30,  -31,  -32,
     -33,  -34,  -35,  -36,  -37,  -38,  -39,  -40,  -41,  -42,  -43,  -44,  -45,  -46,  -47,  -48,
     -49,  -50,  -51,  -52,  -53,  -54,  -55,  -56,  -57,  -58,  -59,  -60,  -61,  -62,  -63,  -64,
     -65,  -66,  -67,  -68,  -69,  -70,  -71,  -72,  -73,  -74,  -75,  -76,  -77,  -78,  -79,  -80,
     -81,  -82,  -83,  -84,  -85,  -86,  -87,  -88,  -89,  -90,  -91,  -92,  -93,  -94,  -95,  -96,
     -97,  -98,  -99, -100, -101, -102, -103, -104, -105, -106, -107, -108, -109, -110, -111, -112,
    -113, -114, -115, -116, -117, -118, -119, -120, -121, -122, -123, -124, -125, -126, -127, -127,
};
static const signed char g_lfo_sqr[256] = {
     127,  127,  127,  127,  127,  127,  127,  127,  127,  127,  127,  127,  127,  127,  127,  127,
     127,  127,  127,  127,  127,  127,  127,  127,  127,  127,  127,  127,  127,  127,  127,  127,
     127,  127,  127,  127,  127,  127,  127,  127,  127,  127,  127,  127,  127,  127,  127,  127,
     127,  127,  127,  127,  127,  127,  127,  127,  127,  127,  127,  127,  127,  127,  127,  127,
     127,  127,  127,  127,  127,  127,  127,  127,  127,  127,  127,  127,  127,  127,  127,  127,
     127,  127,  127,  127,  127,  127,  127,  127,  127,  127,  127,  127,  127,  127,  127,  127,
     127,  127,  127,  127,  127,  127,  127,  127,  127,  127,  127,  127,  127,  127,  127,  127,
     127,  127,  127,  127,  127,  127,  127,  127,  127,  127,  127,  127,  127,  127,  127, -127,
    -127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127,
    -127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127,
    -127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127,
    -127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127,
    -127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127,
    -127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127,
    -127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127,
    -127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127,
};
static const signed char g_lfo_w4[256] = {
       3,    6,    9,   12,   16,   19,   22,   25,   28,   31,   34,   37,   40,   43,   46,   49,
      51,   54,   57,   60,   63,   65,   68,   71,   73,   76,   78,   81,   83,   85,   88,   90,
      92,   94,   96,   98,  100,  102,  104,  106,  107,  109,  111,  112,  113,  115,  116,  117,
     118,  120,  121,  122,  122,  123,  124,  125,  125,  126,  126,  126,  127,  127,  127,  127,
     127,  127,  127,  126,  126,  126,  125,  125,  124,  123,  122,  122,  121,  120,  118,  117,
     116,  115,  113,  112,  111,  109,  107,  106,  104,  102,  100,   98,   96,   94,   92,   90,
      88,   85,   83,   81,   78,   76,   73,   71,   68,   65,   63,   60,   57,   54,   51,   49,
      46,   43,   40,   37,   34,   31,   28,   25,   22,   19,   16,   12,    9,    6,    3,    0,
       3,    6,    9,   12,   16,   19,   22,   25,   28,   31,   34,   37,   40,   43,   46,   49,
      51,   54,   57,   60,   63,   65,   68,   71,   73,   76,   78,   81,   83,   85,   88,   90,
      92,   94,   96,   98,  100,  102,  104,  106,  107,  109,  111,  112,  113,  115,  116,  117,
     118,  120,  121,  122,  122,  123,  124,  125,  125,  126,  126,  126,  127,  127,  127,  127,
     127,  127,  127,  126,  126,  126,  125,  125,  124,  123,  122,  122,  121,  120,  118,  117,
     116,  115,  113,  112,  111,  109,  107,  106,  104,  102,  100,   98,   96,   94,   92,   90,
      88,   85,   83,   81,   78,   76,   73,   71,   68,   65,   63,   60,   57,   54,   51,   49,
      46,   43,   40,   37,   34,   31,   28,   25,   22,   19,   16,   12,    9,    6,    3,    0,
};
static const signed char g_lfo_w5[256] = {
       1,    4,    7,   10,   13,   16,   20,   23,   26,   29,   32,   35,   38,   41,   44,   47,
      49,   52,   55,   58,   61,   63,   66,   69,   71,   74,   76,   79,   81,   84,   86,   88,
      90,   93,   95,   97,   99,  101,  103,  104,  106,  108,  109,  111,  112,  114,  115,  116,
     118,  119,  120,  121,  122,  123,  123,  124,  125,  125,  126,  126,  126,  127,  127,  127,
       1,    4,    7,   10,   13,   16,   20,   23,   26,   29,   32,   35,   38,   41,   44,   47,
      49,   52,   55,   58,   61,   63,   66,   69,   71,   74,   76,   79,   81,   84,   86,   88,
      90,   93,   95,   97,   99,  101,  103,  104,  106,  108,  109,  111,  112,  114,  115,  116,
     118,  119,  120,  121,  122,  123,  123,  124,  125,  125,  126,  126,  126,  127,  127,  127,
       1,    4,    7,   10,   13,   16,   20,   23,   26,   29,   32,   35,   38,   41,   44,   47,
      49,   52,   55,   58,   61,   63,   66,   69,   71,   74,   76,   79,   81,   84,   86,   88,
      90,   93,   95,   97,   99,  101,  103,  104,  106,  108,  109,  111,  112,  114,  115,  116,
     118,  119,  120,  121,  122,  123,  123,  124,  125,  125,  126,  126,  126,  127,  127,  127,
       1,    4,    7,   10,   13,   16,   20,   23,   26,   29,   32,   35,   38,   41,   44,   47,
      49,   52,   55,   58,   61,   63,   66,   69,   71,   74,   76,   79,   81,   84,   86,   88,
      90,   93,   95,   97,   99,  101,  103,  104,  106,  108,  109,  111,  112,  114,  115,  116,
     118,  119,  120,  121,  122,  123,  123,  124,  125,  125,  126,  126,  126,  127,  127,  127,
};

static const signed char *lfo_table(uint8_t wave)
{
    switch (wave) {
    case 2: return g_lfo_saw;
    case 3: return g_lfo_sqr;
    case 4: return g_lfo_w4;
    case 5: return g_lfo_w5;
    default: return g_lfo_sine;
    }
}

static int lfo_value(uint8_t wave, uint8_t phase, int divisor)
{
    if (divisor < 1) divisor = 1;
    return (int)lfo_table(wave)[phase] / divisor;
}

static uint16_t rd16(const uint8_t *p) { return (uint16_t)(p[0] | (p[1] << 8)); }
static uint32_t rd32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
                  ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static void cpy_name(char *dst, const uint8_t *src, int n)
{
    int i, len;

    for (i = 0; i < n; i++) {
        uint8_t ch = src[i];
        if (ch == 0) break;                      /* NUL-terminated variant */
        if (ch < 0x20 || ch == 0x7F) {           /* not a text field */
            dst[0] = '\0';
            return;
        }
        dst[i] = (char)ch;
    }
    len = i;
    while (len > 0 && dst[len - 1] == ' ') len--;
    dst[len] = '\0';
}

static uint8_t pan_bits(uint8_t pan)
{
    /* Pan 0/1/2 -> stereo bits 0x20/0x30/0x10. */
    if (pan == 0) return 0x20;
    if (pan == 2) return 0x10;
    return 0x30;
}

uint8_t CfmkPlayer::chan_b0(const fmk_chan_t *c, uint16_t fnum, uint8_t keyon)
{
    uint8_t block = (uint8_t)((c->cur_note & 0x70) >> 2);
    return (uint8_t)(((fnum >> 8) & 0x03) | block | (keyon ? 0x20 : 0x00));
}

/* Slides keep the F-Number inside the one-octave window [0x156, 0x2AC]; on
   leaving it the value wraps by a CONSTANT +/-0x156 and the octave steps by
   one.  Deliberately not a x2 rescale, which would round differently. */
#define FMK_FNUM_LO 0x156
#define FMK_FNUM_HI 0x2AC

/*** public methods **************************************/

CPlayer *CfmkPlayer::factory(Copl *newopl)
{
    return new CfmkPlayer(newopl);
}

CfmkPlayer::CfmkPlayer(Copl *newopl)
    : CPlayer(newopl), m_data(0), m_size(0)
{
    m_song_name[0] = 0;
    m_composer[0] = 0;

    /* Song header defaults; parse() overwrites these from the file. */
    m_file_type = 0;
    m_global = 0;
    m_init_speed = 0;
    m_order_len = 0;
    m_num_instrs = 0;
    m_num_patterns = 0;
    m_num_tracks = 0;
    m_song_msg = 0;

    memset(m_track_pan, 0, sizeof(m_track_pan));
    memset(m_track_type, 0, sizeof(m_track_type));
    memset(m_track_opl, 0, sizeof(m_track_opl));
    memset(m_order, 0xFF, sizeof(m_order));
    memset(m_pat_ptr, 0, sizeof(m_pat_ptr));
    memset(m_instr_ptr, 0, sizeof(m_instr_ptr));
    memset(m_instrs, 0, sizeof(m_instrs));

    /* Replayer state; rewind() resets all of this again before playback. */
    m_pos_order = 0;
    m_cur_pattern = 0;
    m_row = 0;
    m_speed = 7;
    m_speed_count = 7;
    m_opl3 = 0;
    m_stereo = 0;
    m_div5 = 0;
    m_div5_count = 5;
    m_first_tick = 0;
    m_row_live = 0;
    m_jump = 0;
    m_playing = 0;
    m_song_end = 0;
    m_cur_chip = -1;

    memset(m_ch, 0, sizeof(m_ch));
    memset(m_cells, 0, sizeof(m_cells));
    memset(m_pat_cache, 0, sizeof(m_pat_cache));
    memset(m_pat_loaded, 0, sizeof(m_pat_loaded));
}

CfmkPlayer::~CfmkPlayer()
{
    if (m_data) free(m_data);
}

bool CfmkPlayer::load(const std::string &filename, const CFileProvider &fp)
{
    binistream *f = fp.open(filename);
    if (!f) return false;

    if (!fp.extension(filename, ".fmk")) {
        AdPlug_LogWrite("CfmkPlayer::load(\"%s\"): Not an FMK file!\n", filename.c_str());
        fp.close(f);
        return false;
    }

    unsigned long fsize = fp.filesize(f);
    if (fsize < 64 || fsize > (1UL << 20)) {
        fp.close(f);
        return false;
    }

    if (m_data) { free(m_data); m_data = 0; }
    m_data = (uint8_t *)malloc(fsize);
    if (!m_data) { fp.close(f); return false; }
    for (unsigned long i = 0; i < fsize; i++)
        m_data[i] = (uint8_t)f->readInt(1);
    m_size = (size_t)fsize;
    fp.close(f);

    if (!parse()) {
        free(m_data); m_data = 0; m_size = 0;
        return false;
    }

    rewind(0);
    return true;
}

std::string CfmkPlayer::getdesc()
{
    if (!m_data || !m_song_msg || m_song_msg >= m_size)
        return std::string();

    uint8_t rows = m_data[m_song_msg];
    if (rows > FMK_MSG_ROWS)
        return std::string();
    if ((size_t)m_song_msg + 1 + (size_t)rows * FMK_MSG_COLS > m_size)
        return std::string();

    std::string text;
    for (unsigned int i = 0; i < rows; i++) {
        char row[FMK_MSG_COLS];
        const uint8_t *src = m_data + m_song_msg + 1 + i * FMK_MSG_COLS;
        for (unsigned int c = 0; c < FMK_MSG_COLS; c++)
            row[c] = src[c] ? (char)src[c] : ' ';
        unsigned int n = FMK_MSG_COLS;
        while (n > 0 && row[n - 1] == ' ')
            n--;
        if (i)
            text += '\n';
        text.append(row, n);
    }
    return text;
}

/* Parse the FMK header, order list, instrument/pattern pointers and
   instruments into the member state.  Returns false on a bad signature. */
bool CfmkPlayer::parse()
{
    const uint8_t *d = m_data;

    if (m_size < 77) return false;
    if (memcmp(d, "FMK!", 4) != 0) return false;
    if (d[60] != 0xF4) return false;

    /* header text fields, each 28 bytes, space-padded */
    cpy_name(m_song_name, d + 4, 28);
    cpy_name(m_composer, d + 32, 28);

    m_file_type    = d[61];
    m_global       = d[62];
    /* FMKING.EXE ignores the header rhythm bit (global bit 2), so we do the same. */
    /* FMKING.EXE never reads header byte 63; playback stays at 50 Hz. */
    m_init_speed   = d[64];
    m_order_len    = d[74];
    m_num_instrs   = d[75];
    m_num_patterns = d[76];

    m_num_tracks = (m_file_type >= 2) ? 18 : 20;

    if (m_size < (size_t)(82 + m_num_tracks)) return false;

    /* track pan: 5 bytes hold 4 tracks each */
    size_t p = 77;
    for (int i = 0; i < m_num_tracks; i++) {
        uint8_t b = d[p + i / 4];
        int shift = (i % 4) * 2;
        m_track_pan[i] = (b >> shift) & 0x03;
    }

    /* track settings: one byte per track, starting at offset 82 */
    p = 82;
    for (int i = 0; i < m_num_tracks; i++) {
        uint8_t v = d[p + i];
        m_track_type[i] = v & 0x07;
        m_track_opl[i]  = (v >> 3) & 0x1F;
    }
    p = 82 + m_num_tracks;

    /* FMKING.EXE ends the order list at any byte > 0x3F. */
    memset(m_order, 0xFF, sizeof(m_order));
    if (p + m_order_len + 2 > m_size) return false;
    for (int i = 0; i < m_order_len && i < 255; i++)
        m_order[i] = d[p + i];
    p += m_order_len;

    /* song message pointer (word); 0 = none */
    m_song_msg = rd16(d + p);
    p += 2;

    /* instrument pointers */
    if (p + (size_t)m_num_instrs * 2 > m_size) return false;
    for (int i = 0; i < m_num_instrs && (unsigned)i < FMK_MAX_INSTRS; i++) {
        m_instr_ptr[i] = rd16(d + p);
        p += 2;
    }

    /* pattern pointers (long) */
    if (p + (size_t)m_num_patterns * 4 > m_size) return false;
    for (int i = 0; i < m_num_patterns && (unsigned)i < FMK_MAX_PATTERNS; i++) {
        m_pat_ptr[i] = rd32(d + p);
        p += 4;
    }

    /* load instruments */
    memset(m_instrs, 0, sizeof(m_instrs));
    for (int i = 0; i < m_num_instrs && (unsigned)i < FMK_MAX_INSTRS; i++) {
        uint32_t off = m_instr_ptr[i];
        if (off == 0 || off + 50 > m_size) continue;
        const uint8_t *id = d + off;
        fmk_instr_t *ins = &m_instrs[i];
        /* instrument name fields, 12 and 27 bytes accordingly, space-padded */
        cpy_name(ins->filename, id, 12);
        cpy_name(ins->name, id + 12, 27);
        for (int r = 0; r < (int)FMK_INST_REGS; r++)
            ins->regs[r] = id[39 + r];  // 39..49: 20h,23h,40h,43h,60h,63h,80h,83h,E0h,E3h,C0h
    }

    return true;
}

/* Route an OPL register write through AdPlug's Copl: FMK addresses the second
   register set with bank bit 0x100, AdPlug selects it with setchip(). */
void CfmkPlayer::oplwrite(uint16_t reg, uint8_t val)
{
    int bank = (reg >> 8) & 1;
    int r = reg & 0xFF;
    if (bank != m_cur_chip) {
        opl->setchip(bank);
        m_cur_chip = bank;
    }
    opl->write(r, val);
}

int CfmkPlayer::track_to_chan(int track, uint8_t *opl_ch, uint8_t *is_4op)
{
    /* FMKING.EXE plays tracks 1..18 even when a type-1 header stores 20. */
    if (track < 0 || track >= (int)FMK_MAX_CH)
        return 0;
    uint8_t o = m_track_opl[track];
    if (o == 21 || o == 0) return 0;
    uint8_t ch = o - 1;             /* 1..18 -> 0..17 */
    uint8_t t = m_track_type[track];
    *is_4op = (t == 6) ? 1 : 0;
    *opl_ch = ch;
    return 1;
}

int CfmkPlayer::track_keys_on(int track)
{
    /* Types 0 and 6 key-on; rhythm types write pitch only. */
    uint8_t ty = m_track_type[track];
    return (ty == 0 || ty == 6);
}

uint8_t CfmkPlayer::track_pan_bits(uint8_t pan) const
{
    if (!m_stereo)
        return 0x30;
    return pan_bits(pan);
}

void CfmkPlayer::write_op_reg_ch(uint8_t ch, uint8_t slot, uint8_t base, uint8_t val)
{
    uint8_t bank = (ch >= 9) ? 1 : 0;
    uint8_t c = ch % 9;
    uint8_t off;
    if (c < 3)      off = (uint8_t)(c + slot);
    else if (c < 6) off = (uint8_t)(8 + (c - 3) + slot);
    else            off = (uint8_t)(16 + (c - 6) + slot);
    uint16_t reg = (uint16_t)(base + off);
    if (bank) reg |= 0x100;
    oplwrite(reg, val);
}

void CfmkPlayer::write_op_reg(uint8_t opl_ch, uint8_t op, uint8_t base, uint8_t val)
{
    write_op_reg_ch(opl_ch, (op == 1) ? 3 : 0, base, val);
}

void CfmkPlayer::write_chan_reg(uint8_t opl_ch, uint8_t base, uint8_t val)
{
    uint8_t bank = (opl_ch >= 9) ? 1 : 0;
    uint8_t ch = opl_ch % 9;
    uint16_t reg = (uint16_t)(base + ch);
    if (bank) reg |= 0x100;
    oplwrite(reg, val);
}

/* Write the raw 1-based instrument patch; caller applies volume. */
void CfmkPlayer::apply_instrument(int ci, uint8_t inst_idx)
{
    fmk_chan_t *c = &m_ch[ci];
    if (inst_idx == 0 || inst_idx > m_num_instrs) return;
    const fmk_instr_t *ins = &m_instrs[inst_idx - 1];
    uint8_t opl_ch = c->opl_ch;

    /* Every track (including type-6 4-op tracks) is programmed as a plain 2-op
       voice on its own channel; the two channels of a 4-op pair are combined in
       hardware via reg 0x104. */
    write_op_reg(opl_ch, 0, 0x20, ins->regs[0]);
    write_op_reg(opl_ch, 1, 0x20, ins->regs[1]);
    write_op_reg(opl_ch, 0, 0x40, ins->regs[2]);
    write_op_reg(opl_ch, 1, 0x40, ins->regs[3]);
    write_op_reg(opl_ch, 0, 0x60, ins->regs[4]);
    write_op_reg(opl_ch, 1, 0x60, ins->regs[5]);
    write_op_reg(opl_ch, 0, 0x80, ins->regs[6]);
    write_op_reg(opl_ch, 1, 0x80, ins->regs[7]);
    write_op_reg(opl_ch, 0, 0xE0, ins->regs[8]);
    write_op_reg(opl_ch, 1, 0xE0, ins->regs[9]);

    /* C0 keeps the live pan shadow. */
    write_chan_reg(opl_ch, 0xC0, (uint8_t)(c->pan_shadow | (ins->regs[10] & 0x0F)));

    memcpy(c->inst_regs, ins->regs, FMK_INST_REGS);
    c->sh20m = ins->regs[0]; c->sh20c = ins->regs[1];
    c->sh40m = ins->regs[2]; c->sh40c = ins->regs[3];
    c->sh60m = ins->regs[4]; c->sh60c = ins->regs[5];
    c->sh80m = ins->regs[6]; c->sh80c = ins->regs[7];
    c->she0m = ins->regs[8]; c->she0c = ins->regs[9];
    c->shfee = ins->regs[10];
}

/* Step the channel's octave, keeping the note byte's octave nibble in sync.
   FMKING rewrites only that nibble and leaves the semitone nibble stale, which
   a later Gxx direction test then reads -- so mirror it exactly. */
void CfmkPlayer::slide_set_block(fmk_chan_t *c, int block)
{
    c->cur_block = (uint8_t)(block & 0x07);
    c->cur_note  = (uint8_t)((c->cur_note & 0x0F) | ((block & 0x07) << 4));
}

void CfmkPlayer::write_freq(int ci, uint16_t fnum, uint8_t block, uint8_t keyon)
{
    fmk_chan_t *c = &m_ch[ci];
    uint8_t opl_ch = c->opl_ch;
    uint8_t b0 = (uint8_t)(fnum & 0xFF);
    uint8_t b1 = (uint8_t)(((fnum >> 8) & 0x03) | ((block & 0x07) << 2) | (keyon ? 0x20 : 0x00));
    write_chan_reg(opl_ch, 0xA0, b0);
    write_chan_reg(opl_ch, 0xB0, b1);
}

/* The FMK volume column stores an OPL *attenuation* directly (0=loudest,
   63=silent) and FMKING ADDS it to BOTH operators' instrument base levels
   (Mle/Cle), clamped to 63. */
void CfmkPlayer::apply_volume_amount(int ci, uint8_t vol)
{
    fmk_chan_t *c = &m_ch[ci];
    uint8_t opl_ch = c->opl_ch;
    if (vol > 63) vol = 63;
    int m = (c->inst_regs[2] & 0x3F) + vol; if (m > 63) m = 63;
    int cr = (c->inst_regs[3] & 0x3F) + vol; if (cr > 63) cr = 63;
    /* Keep live KSL bits. */
    c->sh40m = (uint8_t)((c->sh40m & 0xC0) | m);
    c->sh40c = (uint8_t)((c->sh40c & 0xC0) | cr);
    write_op_reg(opl_ch, 0, 0x40, c->sh40m);
    write_op_reg(opl_ch, 1, 0x40, c->sh40c);
}

void CfmkPlayer::apply_volume(int ci)
{
    uint8_t vol = m_ch[ci].cur_vol;
    if (vol > 0x3F) vol = 0;
    apply_volume_amount(ci, vol);
}

/* 0xFF restores instrument operator levels. */
void CfmkPlayer::restore_levels(int ci)
{
    fmk_chan_t *c = &m_ch[ci];
    c->sh40m = c->inst_regs[2];
    c->sh40c = c->inst_regs[3];
    write_op_reg(c->opl_ch, 0, 0x40, c->sh40m);
    write_op_reg(c->opl_ch, 1, 0x40, c->sh40c);
    c->cur_vol = 0xFF;
}

void CfmkPlayer::clear_cells()
{
    for (int t = 0; t < (int)FMK_MAX_TRACKS; t++) {
        m_cells[t].note = 0xFF;
        m_cells[t].instr = 0xFF;
        m_cells[t].volume = 0xFF;
        m_cells[t].cmd = 0;
        m_cells[t].infobyte = 0;
    }
}

/* Decompress a packed pattern into m_pat_cache[pat]. */
void CfmkPlayer::decompress_pattern(uint8_t pat)
{
    if (pat >= m_num_patterns) {
        clear_cells();
        return;
    }
    if (m_pat_loaded[pat])
        return;

    uint32_t off = m_pat_ptr[pat];
    if (off == 0 || off + 2 > m_size) {
        clear_cells();
        return;
    }
    const uint8_t *pd = m_data + off;
    uint16_t plen = rd16(pd);
    const uint8_t *end = pd + 2 + plen;
    if (end > m_data + m_size) end = m_data + m_size;
    const uint8_t *p = pd + 2;

    uint8_t row_cells[FMK_MAX_TRACKS * FMK_CELL_SIZE];
    int row = 0;
    while (p < end && row < (int)FMK_MAX_ROWS) {
        /* Empty cells are note/instr/vol 0xFF, cmd/info 0. */
        for (int ti = 0; ti < (int)FMK_MAX_TRACKS; ti++) {
            uint8_t *cl = &row_cells[ti * FMK_CELL_SIZE];
            cl[0] = 0xFF; cl[1] = 0xFF; cl[2] = 0xFF;
            cl[3] = 0; cl[4] = 0;
        }
        for (;;) {
            if (p >= end) break;
            uint8_t b = *p++;
            if (b == 0) break;              /* row done */
            int track = (b & 0x1F);         /* 1..20 */
            int need = ((b & 0x20) ? 2 : 0) + ((b & 0x40) ? 1 : 0) + ((b & 0x80) ? 2 : 0);
            if (p + need > end) { p = end; break; }
            if (track < 1 || track > (int)FMK_MAX_CH) {
                /* Pattern storage is 18 tracks. Consume tracks 19/20 so the
                   packed stream stays in sync, matching the header skip. */
                p += need;
                continue;
            }
            int ti = track - 1;
            uint8_t *cl = &row_cells[ti * FMK_CELL_SIZE];
            if (b & 0x20) {
                cl[0] = *p++; cl[1] = *p++;
            }
            if (b & 0x40) {
                cl[2] = *p++;
            }
            if (b & 0x80) {
                uint8_t cmd = *p++;
                uint8_t info = *p++;
                /* Commands >= 0x16 are discarded. */
                if (cmd < 0x16)
                    cl[3] = cmd;
                cl[4] = info;
            }
        }
        memcpy(m_pat_cache[pat][row], row_cells, sizeof(row_cells));
        row++;
    }
    for (; row < (int)FMK_MAX_ROWS; row++) {
        memset(row_cells, 0, sizeof(row_cells));
        for (int ti = 0; ti < (int)FMK_MAX_TRACKS; ti++) {
            uint8_t *cl = &row_cells[ti * FMK_CELL_SIZE];
            cl[0] = 0xFF; cl[1] = 0xFF; cl[2] = 0xFF;
        }
        memcpy(m_pat_cache[pat][row], row_cells, sizeof(row_cells));
    }
    m_pat_loaded[pat] = 1;
}

void CfmkPlayer::load_row_cells()
{
    if (m_cur_pattern >= FMK_MAX_PATTERNS ||
        m_cur_pattern >= m_num_patterns ||
        !m_pat_loaded[m_cur_pattern] ||
        m_row >= FMK_MAX_ROWS) {
        clear_cells();
        return;
    }
    const uint8_t *rc = m_pat_cache[m_cur_pattern][m_row];
    for (int t = 0; t < (int)FMK_MAX_TRACKS; t++) {
        const uint8_t *cl = &rc[t * FMK_CELL_SIZE];
        fmk_cell_t *c = &m_cells[t];
        c->note = cl[0];
        c->instr = cl[1];
        c->volume = cl[2];
        c->cmd = cl[3];
        c->infobyte = cl[4];
    }
}

void CfmkPlayer::handle_row()
{
    m_first_tick = 1;

    for (int t = 0; t < (int)FMK_MAX_CH; t++) {
        fmk_cell_t *cl = &m_cells[t];
        uint8_t opl_ch, is4op;
        if (!track_to_chan(t, &opl_ch, &is4op)) continue;
        if (opl_ch >= 0x12) continue;
        int ci = opl_ch;
        fmk_chan_t *c = &m_ch[ci];
        c->opl_ch = opl_ch;
        c->is_4op = is4op;
        c->active = 1;

        /* Reload instrument only on a new number < 0xFD. */
        if (cl->instr < 0xFD && cl->instr != c->cur_instr) {
            uint8_t inst = cl->instr;
            if (inst > 99) inst = 1;
            c->note_on = 1;
            c->cur_instr = inst;
            c->arp_count = 0;
            apply_instrument(ci, inst);
            /* Volume > 0x3F applies as 0 with the patch. */
            uint8_t applied = (cl->volume > 0x3F) ? 0 : cl->volume;
            apply_volume_amount(ci, applied);
            c->cur_vol = applied;
            /* Keep the command; copy info only if nonzero. */
            c->cur_cmd = cl->cmd;
            if (cl->infobyte) c->cur_info = cl->infobyte;
        }

        /* Note < 0xF0 latches the Gxx target; Gxx keeps cur_note. */
        if (cl->note < 0xF0) {
            c->lfo_phase = 0;
            c->port_pending = cl->note;
            if (cl->cmd != 7) {
                uint16_t fn; uint8_t bl;
                c->cur_note = cl->note;
                note_to_fb(cl->note, &fn, &bl);
                c->cur_fnum = fn;
                c->cur_block = bl;
            }
        }

        /* Command stage. */
        if (cl->cmd != 0) {
            c->cur_cmd = cl->cmd;
            if (cl->infobyte) {
                c->cur_info = cl->infobyte;
                /* FMKING.EXE leaves info_was_zero set until a later row
                   carries no command. */
            } else {
                c->info_was_zero = 1;
            }
        } else {
            c->info_was_zero = 0;
            if (c->effect_ran) {
                if (track_keys_on(t))
                    write_freq(ci, c->cur_fnum, c->cur_block, c->note_on);
                c->effect_ran = 0;
                c->cur_cmd = 0;
            }
        }

        /* Gxx rows skip note trigger. */
        if (cl->cmd != 7) {
            if (cl->note < 0xFD) {
                c->arp_count = 0;
                c->note_on = 1;
                write_chan_reg(opl_ch, 0xB0, 0x1C);
                c->cur_note = cl->note;
                uint16_t fn; uint8_t bl;
                note_to_fb(cl->note, &fn, &bl);
                c->cur_fnum = fn;
                c->cur_block = bl;
                if (track_keys_on(t))
                    write_freq(ci, fn, bl, 1);
                else
                    write_freq(ci, fn, bl, 0);
            } else if (cl->note == 0xFE && track_keys_on(t)) {
                uint16_t fn; uint8_t bl;
                note_to_fb(c->cur_note, &fn, &bl);
                uint8_t b0 = (uint8_t)(((fn >> 8) & 0x03) |
                                       ((c->cur_note & 0xF0) >> 2));
                write_chan_reg(opl_ch, 0xB0, (uint8_t)(b0 & 0xDF));
                c->note_on = 0;
            }
        }

        /* Volume stage. */
        if (cl->volume != c->cur_vol) {
            if (cl->volume < 0x40) {
                c->cur_vol = cl->volume;
                apply_volume_amount(ci, cl->volume);
            } else if (cl->volume == 0xFF && cl->instr < 0x64) {
                restore_levels(ci);
            }
        }
    }
}

void CfmkPlayer::handle_tick_effects()
{
    /* Dispatch live commands on every tick, including the row tick. */
    for (int t = 0; t < (int)FMK_MAX_CH; t++) {
        uint8_t opl_ch, is4op;
        if (!track_to_chan(t, &opl_ch, &is4op)) continue;
        fmk_chan_t *c = &m_ch[opl_ch];
        if (!c->active || c->cur_cmd == 0) continue;
        handle_effect(opl_ch, c->cur_cmd, m_first_tick);
    }
}

void CfmkPlayer::select_order()
{
    uint8_t pat = m_order[m_pos_order];
    if (pat > 0x3F) {
        wrap_or_stop();
        return;
    }
    m_cur_pattern = pat;
    decompress_pattern(m_cur_pattern);
}

/* Order bytes > 0x3F are the "---" end marker.  A normal song wraps to
   order 0 like FMKING.EXE; an empty order list stops.  Either way songend
   is set so songlength() and playertest finish one pass.  The wrap itself
   remains, so a later update() can keep looping. */
void CfmkPlayer::wrap_or_stop()
{
    m_song_end = 1;
    m_pos_order = 0;
    m_row = 0;
    /* Wrap restores header pan into the shadow. */
    for (int t = 0; t < (int)FMK_MAX_CH; t++) {
        uint8_t opl_ch, is4op;
        if (track_to_chan(t, &opl_ch, &is4op))
            m_ch[opl_ch].pan_shadow = track_pan_bits(m_track_pan[t]);
    }
    if (m_order[0] > 0x3F) {
        m_playing = 0;
        return;
    }
    m_speed = m_init_speed ? m_init_speed : 6;
    m_cur_pattern = m_order[0];
    decompress_pattern(m_cur_pattern);
    /* Next update() must load row 0 instead of advancing past it. */
    m_row_live = 0;
}

/* Advance after the sounding row has finished its ticks.  Bxx/Pxx already
   chose the destination order/row, so a pending jump only clears the flag. */
void CfmkPlayer::advance_row()
{
    if (m_jump) {
        m_jump = 0;
        return;
    }
    m_row++;
    if (m_row < FMK_MAX_ROWS) return;
    m_row = 0;
    if (m_pos_order < 255)
        m_pos_order++;
    if (m_pos_order >= 255 || m_order[m_pos_order] > 0x3F) {
        wrap_or_stop();
        return;
    }
    select_order();
}

bool CfmkPlayer::update()
{
    if (!m_playing) return false;

    /* Previous call reported the loop or end point. Keep looping if playing. */
    if (m_song_end)
        m_song_end = 0;

    /* 5-tick flag rises when the counter wraps. */
    if (m_div5_count > 0) m_div5_count--;
    if (m_div5_count == 0) {
        m_div5_count = 5;
        m_div5 = 1;
    } else {
        m_div5 = 0;
    }

    m_first_tick = 0;
    if (m_speed_count > 0) m_speed_count--;
    if (m_speed_count == 0) {
        if (m_row_live) {
            advance_row();
            if (m_song_end) return false;
        }
        m_row_live = 1;
        m_speed_count = m_speed;
        load_row_cells();
        handle_row();
    }
    handle_tick_effects();
    return m_song_end ? false : true;
}

void CfmkPlayer::rewind(int)
{
    m_opl3   = (m_global & 0x02) ? 1 : 0;
    m_stereo = (m_global & 0x01) ? 1 : 0;
    m_speed  = m_init_speed ? m_init_speed : 6;

    m_pos_order = 0;
    m_row = 0;
    /* ISR countdown stays 7 so the first row is delayed. */
    m_speed_count = 7;
    /* FMKING.EXE init sets the 5-tick divider to 5. */
    m_div5_count = 5;
    m_div5 = 0;
    m_first_tick = 0;
    m_row_live = 0;
    m_jump = 0;
    m_playing = 1;
    m_song_end = 0;

    memset(m_ch, 0, sizeof(m_ch));
    memset(m_pat_loaded, 0, sizeof(m_pat_loaded));
    memset(m_cells, 0, sizeof(m_cells));

    /* channel mapping: pans */
    for (int t = 0; t < (int)FMK_MAX_CH; t++) {
        uint8_t opl_ch, is4op;
        if (track_to_chan(t, &opl_ch, &is4op)) {
            m_ch[opl_ch].opl_ch = opl_ch;
            m_ch[opl_ch].is_4op = is4op;
            m_ch[opl_ch].cur_vol = 0;
            m_ch[opl_ch].cur_instr = 99;
            m_ch[opl_ch].cur_note = 1;
            m_ch[opl_ch].lfo_wave = 1;
            m_ch[opl_ch].active = 1;
            m_ch[opl_ch].pan_shadow = track_pan_bits(m_track_pan[t]);
            m_ch[opl_ch].shfee = 1;
            m_ch[opl_ch].port_pending = 1;
            m_ch[opl_ch].port_target_note = 0;
            m_ch[opl_ch].port_dir = 0;
        }
    }

    opl->init();
    m_cur_chip = -1;
    opl_init();

    m_cur_pattern = (m_order_len > 0) ? m_order[0] : 0;
    decompress_pattern(m_cur_pattern);
    /* An empty order list is a true stop: play nothing and stay ended. */
    if (m_order[0] > 0x3F) {
        m_playing = 0;
        m_song_end = 1;
    }
}

/* Program the OPL exactly as FMKING does at song load. */
void CfmkPlayer::opl_init()
{
    if (m_opl3)
        oplwrite(0x105, 0x01);                 /* OPL3 mode (NEW bit) */
    oplwrite(0x01, 0x20);                     /* WSE: enable waveform select */
    oplwrite(0x02, 0x00);
    oplwrite(0x03, 0x00);
    oplwrite(0x04, 0x00);
    oplwrite(0x08, 0x40);                     /* NTS: note-select */

    /* FMKING.EXE writes only the deep vibrato/tremolo bits to 0xBD. */
    {
        uint8_t bd = 0x00;
        if (m_global & 0x10) bd |= 0x40;        /* DVB deep vibrato */
        if (m_global & 0x08) bd |= 0x80;        /* DAM deep tremolo */
        oplwrite(0xBD, bd);
    }

    /* FMKING default-patches only the 9 bank-0 channels; bank-1 voices are left
       at power-on zero until a note actually plays on them. */
    for (int ch = 0; ch < 9; ch++) {
        for (int slot = 0; slot <= 3; slot += 3) {
            /* The carrier's TL genuinely differs from the modulator's: FMKING's
               init loop pushes 0x10 for the mod-TL write but 0x00 for the
               car-TL write. */
            uint8_t mod_tl = (slot == 0) ? 0x10 : 0x00;
            write_op_reg_ch((uint8_t)ch, (uint8_t)slot, 0x20, 0x01);
            write_op_reg_ch((uint8_t)ch, (uint8_t)slot, 0x40, mod_tl);
            write_op_reg_ch((uint8_t)ch, (uint8_t)slot, 0x60, 0xF0);
            write_op_reg_ch((uint8_t)ch, (uint8_t)slot, 0x80, 0x77);
            write_op_reg_ch((uint8_t)ch, (uint8_t)slot, 0xE0, 0x01);
        }
        write_chan_reg((uint8_t)ch, 0xC0, 0x01);
    }

    /* enable 4-op pairs in reg 0x104 */
    if (m_opl3) {
        uint8_t nv = 0;
        for (int i = 0; i < (int)FMK_MAX_CH; i++) {
            if (m_ch[i].is_4op) {
                uint8_t c = m_ch[i].opl_ch;
                if (c >= 3 && c <= 5) c = (uint8_t)(c - 3);
                else if (c >= 12 && c <= 14) c = (uint8_t)(c - 3);
                uint8_t bit = (c < 3) ? c : (uint8_t)(c - 6);
                nv |= (uint8_t)(1 << bit);
            }
        }
        oplwrite(0x104, nv);
    }
}

/*** effects *********************************************/

void CfmkPlayer::apply_cm_param(int ci, uint8_t info, int carrier)
{
    fmk_chan_t *c = &m_ch[ci];
    uint8_t x = (uint8_t)(info >> 4);
    uint8_t y = (uint8_t)(info & 0x0F);
    uint8_t op = carrier ? 1 : 0;
    uint8_t *sh20 = carrier ? &c->sh20c : &c->sh20m;
    uint8_t *sh40 = carrier ? &c->sh40c : &c->sh40m;
    uint8_t *sh60 = carrier ? &c->sh60c : &c->sh60m;
    uint8_t *sh80 = carrier ? &c->sh80c : &c->sh80m;
    uint8_t *she0 = carrier ? &c->she0c : &c->she0m;

    switch (x) {
    case 1:
        *sh20 = (uint8_t)((*sh20 & 0xF0) | y);
        write_op_reg(c->opl_ch, op, 0x20, *sh20);
        break;
    case 2:
        *sh40 = (uint8_t)((*sh40 & 0x3F) | ((y & 0x03) << 6));
        write_op_reg(c->opl_ch, op, 0x40, *sh40);
        break;
    case 3:
        *sh60 = (uint8_t)((*sh60 & 0x0F) | (y << 4));
        write_op_reg(c->opl_ch, op, 0x60, *sh60);
        break;
    case 4:
        *sh60 = (uint8_t)((*sh60 & 0xF0) | y);
        write_op_reg(c->opl_ch, op, 0x60, *sh60);
        break;
    case 5:
        *sh80 = (uint8_t)((*sh80 & 0x0F) | (y << 4));
        write_op_reg(c->opl_ch, op, 0x80, *sh80);
        break;
    case 6:
        *sh80 = (uint8_t)((*sh80 & 0xF0) | y);
        write_op_reg(c->opl_ch, op, 0x80, *sh80);
        break;
    case 7:
        *she0 = (uint8_t)((*she0 & 0xF8) | (y & 0x07));
        write_op_reg(c->opl_ch, op, 0xE0, *she0);
        break;
    case 8:
        c->shfee = (uint8_t)((c->shfee & 0x01) | ((y & 0x07) << 1));
        write_chan_reg(c->opl_ch, 0xC0,
                       (uint8_t)(c->pan_shadow | (c->shfee & 0x0F)));
        break;
    default:
        break;
    }
}

void CfmkPlayer::handle_effect(int ci, uint8_t cmd, uint8_t rowtick)
{
    fmk_chan_t *c = &m_ch[ci];

    /* FMKING raises its "an effect ran on this channel" flag on dispatcher
       entry; the row loader's pitch restore keys off it. */
    c->effect_ran = 1;

    switch (cmd) {
    case 1: /* Axx set speed */
        if (rowtick) {
            m_speed_count = c->cur_info;
            m_speed = c->cur_info;
        }
        break;
    case 2: /* Bxx jump to order */
        if (rowtick) {
            uint8_t dest = c->cur_info;
            uint8_t old_order = m_pos_order;
            if (dest > 0xFE) dest = 0;
            if (c->info_was_zero) dest = 0;
            m_pos_order = dest;
            m_row = 0;
            m_jump = 1;
            if (dest < 255 && m_order[dest] < 0x40) {
                m_cur_pattern = m_order[dest];
                decompress_pattern(m_cur_pattern);
            }
            /* A backward jump is the loop point. Report songend so
               songlength() stops after one pass; the jump itself remains. */
            if (dest <= old_order)
                m_song_end = 1;
        }
        break;
    case 16: /* Pxx break to row xx */
        if (rowtick && m_pos_order < 0xFE) {
            uint8_t dest;
            m_pos_order++;
            m_jump = 1;
            /* Break past the end marker stops instead of looping. */
            if (m_pos_order >= 255 || m_order[m_pos_order] > 0x3F) {
                m_song_end = 1;
                m_playing = 0;
            } else {
                m_cur_pattern = m_order[m_pos_order];
                decompress_pattern(m_cur_pattern);
            }
            dest = c->cur_info;
            if (dest == 0xFF || c->info_was_zero) dest = 0;
            if (dest < 0x3F)
                m_row = dest;
        }
        break;
    case 4: { /* Dxx volume slide: fine on row tick, normal on 5-tick flag. */
        uint8_t raw = c->cur_info;
        int fine = ((raw & 0xF0) == 0xF0) || ((raw & 0x0F) == 0x0F);
        int v;
        if (fine && !rowtick) break;
        if (c->cur_vol == 0xFF) c->cur_vol = 0;
        if (c->cur_vol > 0x3F) c->cur_vol = 0x3F;
        v = 0;
        if ((raw & 0x0F) != 0x0F && (raw & 0x0F) != 0)
            v = (int)c->cur_vol + (raw & 0x0F);
        if ((raw & 0xF0) != 0xF0 && (raw & 0xF0) != 0)
            v = ((int)c->cur_vol - (raw >> 4)) | v;
        if (v < 0) v = 0;
        if (v > 63) v = 63;
        if (!m_div5 && !fine) break;
        c->cur_vol = (uint8_t)v;
        apply_volume(ci);
        break;
    }
    case 5:
    case 6: { /* Exx/Fxx: Fn steps once on the row tick. */
        int step;
        int fnum;
        if ((c->cur_info & 0xF0) == 0xF0) {
            if (!rowtick) break;
            step = c->cur_info & 0x0F;
        } else {
            step = c->cur_info;
        }
        fnum = (int)c->cur_fnum + ((cmd == 6) ? step : -step);
        if (cmd == 5 && fnum < FMK_FNUM_LO) {
            int delta = FMK_FNUM_LO - fnum;
            if (c->cur_block > 0) {
                fnum = FMK_FNUM_HI - delta;
                slide_set_block(c, c->cur_block - 1);
            } else {
                fnum = FMK_FNUM_LO;
            }
        } else if (cmd == 6 && fnum > FMK_FNUM_HI) {
            int delta = fnum - FMK_FNUM_HI;
            if (c->cur_block < 7) {
                fnum = FMK_FNUM_LO + delta;
                slide_set_block(c, c->cur_block + 1);
            } else {
                fnum = FMK_FNUM_HI;
            }
        }
        c->cur_fnum = (uint16_t)fnum;
        write_freq(ci, c->cur_fnum, c->cur_block, c->note_on);
        break;
    }
    case 7: { /* Gxx tone portamento.
                 Runs on every tick; the row's note is a slide TARGET and never
                 retriggers the voice (handle_row defers it to port_pending). */
        if (c->port_pending < 0xF0) {
            uint8_t n = c->port_pending;
            uint16_t fn; uint8_t bl;
            note_to_fb(n, &fn, &bl);
            c->port_target = fn;
            c->port_target_note = n;
            /* Direction is latched here by comparing NOTE BYTES (unsigned),
               not by a signed difference of frequencies re-evaluated per
               tick; equal notes count as "down". */
            unsigned cur_oct = (unsigned)(c->cur_note & 0xF0) >> 4;
            unsigned tgt_oct = (unsigned)(n & 0xF0) >> 4;
            if (tgt_oct < cur_oct)      c->port_dir = 0;
            else if (tgt_oct > cur_oct) c->port_dir = 1;
            else c->port_dir = ((n & 0x0F) > (c->cur_note & 0x0F)) ? 1 : 0;
            c->port_pending = 0xFF;
        }

        {
            int fnum = (int)c->cur_fnum;
            if (c->port_dir) {
                fnum += c->cur_info;
                if (fnum >= (int)c->port_target) {
                    /* Snap to the target only once the octave matches; until then
                       the F-Number is deliberately allowed past it so the wrap
                       below can carry the octave. */
                    if ((c->cur_note & 0xF0) == (c->port_target_note & 0xF0))
                        fnum = (int)c->port_target;
                    if (fnum > FMK_FNUM_HI) {
                        int excess = fnum - FMK_FNUM_HI;
                        if (c->cur_block < 7) {
                            fnum = FMK_FNUM_LO + excess;
                            slide_set_block(c, c->cur_block + 1);
                        } else {
                            fnum = FMK_FNUM_HI;
                        }
                    }
                }
            } else {
                /* Asymmetry in the original: a 0xFx info freezes a downward
                   portamento but not an upward one. */
                if ((c->cur_info & 0xF0) != 0xF0)
                    fnum -= c->cur_info;
                if (fnum <= (int)c->port_target &&
                    (c->cur_note & 0xF0) == (c->port_target_note & 0xF0))
                    fnum = (int)c->port_target;
                if (fnum < FMK_FNUM_LO) {
                    int deficit = FMK_FNUM_LO - fnum;
                    if (c->cur_block > 0) {
                        fnum = FMK_FNUM_HI - deficit;
                        slide_set_block(c, c->cur_block - 1);
                    } else {
                        fnum = FMK_FNUM_LO;
                    }
                }
            }
            c->cur_fnum = (uint16_t)fnum;
            /* Key-on is forced here, unlike Exx/Fxx which preserve the stored
               key state.  OPL retriggers only on a 0->1 edge, so a sounding note
               is not restarted. */
            write_freq(ci, c->cur_fnum, c->cur_block, 1);
        }
        break;
    }
    case 8: { /* Hxy vibrato (x=speed, y=depth); H00 continues unchanged.
                 FMKING.EXE samples the current phase, advances it, then writes
                 A0/B0.  The pitch still uses the pre-advance sample. */
        uint8_t depth = (uint8_t)(c->cur_info & 0x0F);
        uint8_t speed = (uint8_t)(c->cur_info >> 4);
        int off = lfo_value(c->lfo_wave, c->lfo_phase, 16 - (int)depth);
        uint16_t fnum = (uint16_t)((int)c->cur_fnum + off);
        c->lfo_phase = (uint8_t)(c->lfo_phase + g_speedtab[speed]);
        write_chan_reg(c->opl_ch, 0xA0, (uint8_t)(fnum & 0xFF));
        write_chan_reg(c->opl_ch, 0xB0, chan_b0(c, fnum, c->note_on));
        break;
    }
    case 9: { /* Ixx retrigger; shares arp_count. */
        uint8_t period = (uint8_t)(c->cur_info & 0x7F);
        uint8_t b0 = chan_b0(c, c->cur_fnum, 0);
        if ((c->arp_count & 0x80) == 0) {
            c->arp_count = (uint8_t)(c->arp_count + 1);
            if ((int8_t)(c->arp_count & 0x7F) > (int8_t)(period - 1)) {
                c->arp_count = 0x80;
                write_chan_reg(c->opl_ch, 0xB0, (uint8_t)(b0 & 0xDF));
            }
        } else {
            c->arp_count = (uint8_t)(c->arp_count + 1);
            if ((int8_t)(c->arp_count & 0x7F) > (int8_t)(period - 1)) {
                c->arp_count = 0;
                write_chan_reg(c->opl_ch, 0xB0, (uint8_t)(b0 | 0x20));
            }
        }
        break;
    }
    case 10: { /* Jxy arpeggio */
        int add, nibble, bump = 0;
        uint16_t fn;
        uint8_t b0;
        c->arp_count = (uint8_t)(c->arp_count + 1);
        if (c->arp_count > 2) c->arp_count = 0;
        add = (c->arp_count == 0) ? 0
            : (c->arp_count == 1 ? (c->cur_info >> 4) : (c->cur_info & 0x0F));
        nibble = (c->cur_note & 0x0F) + add;
        if (nibble > 12) bump = 4;
        if (nibble > 24) bump = 8;
        fn = fnum_from_nibble((uint8_t)nibble);
        write_chan_reg(c->opl_ch, 0xA0, (uint8_t)(fn & 0xFF));
        b0 = (uint8_t)((((c->cur_note & 0x70) >> 2) + bump) | ((fn >> 8) & 0x03) | 0x20);
        write_chan_reg(c->opl_ch, 0xB0, b0);
        break;
    }
    case 3: /* Cxy carrier param */
        if (rowtick) apply_cm_param(ci, c->cur_info, 1);
        break;
    case 13: /* Mxy modulator param */
        if (rowtick) apply_cm_param(ci, c->cur_info, 0);
        break;
    case 14: /* N0x selects the LFO table */
        if (rowtick) {
            if (c->cur_info >= 1 && c->cur_info <= 5)
                c->lfo_wave = c->cur_info;
        }
        break;
    case 18: { /* Rxx tremolo */
        uint8_t depth = (uint8_t)(c->cur_info & 0x0F);
        uint8_t speed = (uint8_t)(c->cur_info >> 4);
        int delta = lfo_value(c->lfo_wave, c->lfo_phase, 17 - (int)depth);
        int result = (int)c->cur_vol + delta;
        uint8_t inc = g_speedtab[speed];
        c->lfo_phase = (uint8_t)(c->lfo_phase + inc);
        if (c->cur_vol > 0x3F) c->cur_vol = 0;
        if (depth != 0x0F) {
            delta = lfo_value(c->lfo_wave, c->lfo_phase, 49 - 3 * (int)depth);
            result = (int)c->cur_vol + delta;
        }
        c->lfo_phase = (uint8_t)(c->lfo_phase + inc);
        if (result < 0) result = 0;
        if (result > 63) result = 63;
        {
            /* result is clamped to 0..63, so these sums stay non-negative. */
            int car = ((c->sh40c & 0xC0) | (c->inst_regs[3] & 0x3F)) + result;
            int mod = ((c->sh40m & 0xC0) | (c->inst_regs[2] & 0x3F)) + result;
            write_op_reg(c->opl_ch, 1, 0x40, (uint8_t)car);
            write_op_reg(c->opl_ch, 0, 0x40, (uint8_t)mod);
        }
        break;
    }
    case 19: /* S1/S2/S3 pan */
        if (rowtick) {
            uint8_t bits = 0;
            if (c->cur_info == 1) bits = 0x20;
            else if (c->cur_info == 2) bits = 0x30;
            else if (c->cur_info == 3) bits = 0x10;
            if (bits) {
                if (!m_stereo) bits = 0x30;
                c->pan_shadow = bits;
                write_chan_reg(c->opl_ch, 0xC0,
                               (uint8_t)((c->shfee & 0x0F) | bits));
            }
        }
        break;
    case 20: /* Txx modulator level */
        if (rowtick) {
            c->sh40m = (uint8_t)((c->sh40m & 0xC0) | ((~c->cur_info) & 0x3F));
            write_op_reg(c->opl_ch, 0, 0x40, c->sh40m);
        }
        break;
    case 21: /* Uxx carrier level */
        if (rowtick) {
            c->sh40c = (uint8_t)((c->sh40c & 0xC0) | ((~c->cur_info) & 0x3F));
            write_op_reg(c->opl_ch, 1, 0x40, c->sh40c);
        }
        break;
    default:
        break;
    }
}
