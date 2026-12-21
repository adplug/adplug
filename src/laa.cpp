/*
 * Adplug - Replayer for many OPL2/OPL3 audio file formats.
 * Copyright (C) 1999 - 2008 Simon Peter, <dn.tlp@gmx.net>, et al.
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
 * laa.cpp - LucasArts AdLib player
 *
 * Accepts SCUMM Revisited dumps of LucasArts AdLib resources:
 *   - "ADL " (MI2 / Indy4 / DOTT)
 *   - little-endian size dword + "AD" (MI1 / Indy3)
 *
 * Old AD dumps are converted to an ADL resource on load, then both
 * families play through an iMUSE/AdLib OPL2 engine.
 *
 * The replayer is based on the iMUSE player engine from
 * https://github.com/scummvm/scummvm
 *
 * Differences from ScummVM's iMUSE player:
 *   - One song player and the first MTrk only; no shared 32-part pool,
 *     music/SFX mixing, triggers, or markers.
 *   - AD vs ADL selects MI1/DOTT dynamic channels or MI2/Indy4 held
 *     channels. ScummVM uses the game id.
 *   - SysEx 0 stores pan, but OPL2 playback does not use pan.
 *   - Volume is the player volume. Master, music, and channel volume and
 *     fades are omitted.
 *   - Hooked SysEx 49-53, SysEx 33, 64, and 96, and conditional jumps,
 *     stay idle until a game hook is set.
 *   - SysEx 48 is ignored while seeking.
 *   - A backward jump sets songend and update() returns false, so songlength()
 *     stops at the loop point. The jump itself remains, so playback can loop.
 *   - Indy3 AD dumps play through this iMUSE path. ScummVM uses Player_AD.
 */

#include <cstring>
#include <cstdlib>

#include "laa.h"
#include "debug.h"
#include "load_helper.h"

static const unsigned char kOp1[9] = { 0, 1, 2, 8, 9, 10, 16, 17, 18 };
static const unsigned char kOp2[9] = { 3, 4, 5, 11, 12, 13, 19, 20, 21 };

struct SetParam {
    unsigned char base, shift, mask, inversion;
};

static const SetParam kSetParam[15] = {
    {0x40, 0, 63, 63},
    {0xE0, 2, 0, 0},
    {0x40, 6, 192, 0},
    {0x20, 0, 15, 0},
    {0x60, 4, 240, 15},
    {0x60, 0, 15, 15},
    {0x80, 4, 240, 15},
    {0x80, 0, 15, 15},
    {0xE0, 0, 3, 0},
    {0x20, 7, 128, 0},
    {0x20, 6, 64, 0},
    {0x20, 5, 32, 0},
    {0x20, 4, 16, 0},
    {0xC0, 0, 1, 0},
    {0xC0, 1, 14, 0}
};

static const unsigned char kParamMap[16] = {
    29, 28, 27, 0, 3, 4, 7, 8, 13, 16, 17, 20, 21, 30, 31, 0
};

static const unsigned short kMaxVal[16] = {
    0x2FF, 0x1F, 0x7, 0x3F, 0x0F, 0x0F, 0x0F, 0x3,
    0x3F, 0x0F, 0x0F, 0x0F, 0x3, 0x3E, 0x1F, 0
};

static const unsigned short kNumSteps[32] = {
    1, 2, 4, 5, 6, 7, 8, 9, 10, 12, 14, 16, 18, 21, 24, 30,
    36, 50, 64, 82, 100, 136, 160, 192, 240, 276, 340, 460,
    600, 860, 1200, 1600
};

static const unsigned char kNoteFreq[] = {
    90, 91, 92, 92, 93, 94, 94, 95, 96, 96, 97, 98, 98, 99, 100, 101,
    101, 102, 103, 104, 104, 105, 106, 107, 107, 108, 109, 110, 111, 111, 112, 113,
    114, 115, 115, 116, 117, 118, 119, 120, 121, 121, 122, 123, 124, 125, 126, 127,
    128, 129, 130, 131, 132, 132, 133, 134, 135, 136, 137, 138, 139, 140, 141, 142,
    143, 145, 146, 147, 148, 149, 150, 151, 152, 153, 154, 155, 157, 158, 159, 160,
    161, 162, 163, 165, 166, 167, 168, 169, 171, 172, 173, 174, 176, 177, 178, 180,
    181, 182, 184, 185, 186, 188, 189, 190, 192, 193, 194, 196, 197, 199, 200, 202,
    203, 205, 206, 208, 209, 211, 212, 214, 215, 217, 218, 220, 222, 223, 225, 226,
    228, 230, 231, 233, 235, 236, 238, 240, 242, 243, 245, 247, 249, 251, 252, 254
};

static const unsigned char kVolTable[64] = {
    0, 4, 7, 11, 13, 16, 18, 20, 22, 24, 26, 27, 29, 30, 31, 33,
    34, 35, 36, 37, 38, 39, 40, 41, 42, 43, 44, 44, 45, 46, 47, 47,
    48, 49, 49, 50, 51, 51, 52, 53, 53, 54, 54, 55, 55, 56, 56, 57,
    57, 58, 58, 59, 59, 60, 60, 60, 61, 61, 62, 62, 62, 63, 63, 63
};

static const ClaaPlayer::Instrument kGmInstruments[128] = {
    { 0xC2, 0xC5, 0x2B, 0x99, 0x58, 0xC2, 0x1F, 0x1E, 0xC8, 0x7C, 0x0A, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0x23 },
    { 0x22, 0x53, 0x0E, 0x8A, 0x30, 0x14, 0x06, 0x1D, 0x7A, 0x5C, 0x06, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0x00 },
    { 0x06, 0x00, 0x1C, 0x79, 0x40, 0x02, 0x00, 0x4B, 0x79, 0x58, 0x08, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0x00 },
    { 0xC2, 0x89, 0x2A, 0x89, 0x49, 0xC2, 0x16, 0x1C, 0xB8, 0x7C, 0x04, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0x23 },
    { 0xC2, 0x17, 0x3D, 0x6A, 0x00, 0xC4, 0x2E, 0x2D, 0xC9, 0x20, 0x00, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0x00 },
    { 0x06, 0x1E, 0x1C, 0x99, 0x00, 0x02, 0x3A, 0x4C, 0x79, 0x00, 0x0C, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0x00 },
    { 0x84, 0x40, 0x3B, 0x5A, 0x6F, 0x81, 0x0E, 0x3B, 0x5A, 0x7F, 0x0B, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0x00 },
    { 0x84, 0x40, 0x3B, 0x5A, 0x63, 0x81, 0x00, 0x3B, 0x5A, 0x7F, 0x01, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0x00 },
    { 0x8C, 0x80, 0x05, 0xEA, 0x59, 0x82, 0x0A, 0x3C, 0xAA, 0x64, 0x07, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0x00 },
    { 0x85, 0x40, 0x0D, 0xEC, 0x71, 0x84, 0x58, 0x3E, 0xCB, 0x7C, 0x01, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0x00 },
    { 0x8A, 0xC0, 0x0C, 0xDC, 0x50, 0x88, 0x58, 0x3D, 0xDA, 0x7C, 0x01, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0x00 },
    { 0xC9, 0x40, 0x2B, 0x78, 0x42, 0xC2, 0x04, 0x4C, 0x8A, 0x7C, 0x00, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0x1A },
    { 0x2A, 0x0E, 0x17, 0x89, 0x28, 0x22, 0x0C, 0x1B, 0x09, 0x70, 0x0A, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0x00 },
    { 0xE7, 0x9B, 0x08, 0x08, 0x26, 0xE2, 0x06, 0x0A, 0x08, 0x70, 0x0A, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0x00 },
    { 0xC5, 0x05, 0x00, 0xFC, 0x40, 0x84, 0x00, 0x00, 0xDC, 0x50, 0x08, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0x00 },
    { 0x86, 0x40, 0x5D, 0x5A, 0x41, 0x81, 0x00, 0x0B, 0x5A, 0x7F, 0x00, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0x00 },
    { 0xED, 0x00, 0x7B, 0xC8, 0x40, 0xE1, 0x99, 0x4A, 0xE9, 0x7E, 0x07, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0x00 },
    { 0xE8, 0x4F, 0x3A, 0xD7, 0x7C, 0xE2, 0x97, 0x49, 0xF9, 0x7D, 0x05, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0x00 },
    { 0xE1, 0x10, 0x2F, 0xF7, 0x7D, 0xF3, 0x45, 0x8F, 0xC7, 0x62, 0x07, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0x00 },
    { 0x01, 0x8C, 0x9F, 0xDA, 0x70, 0xE4, 0x50, 0x9F, 0xDA, 0x6A, 0x09, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0x00 },
    { 0x08, 0xD5, 0x9D, 0xA5, 0x45, 0xE2, 0x3F, 0x9F, 0xD6, 0x49, 0x07, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0x00 },
    { 0xE5, 0x0F, 0x7D, 0xB8, 0x2E, 0xA2, 0x0F, 0x7C, 0xC7, 0x61, 0x04, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0x00 },
    { 0xF2, 0x2A, 0x9F, 0xDB, 0x01, 0xE1, 0x04, 0x8F, 0xD7, 0x62, 0x0A, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0x00 },
    { 0xE4, 0x88, 0x9C, 0x50, 0x64, 0xE2, 0x18, 0x70, 0xC4, 0x7C, 0x0B, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0x00 },
    { 0x02, 0xA3, 0x0D, 0xDA, 0x01, 0xC2, 0x35, 0x5D, 0x58, 0x00, 0x06, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0x18 },
    { 0x42, 0x55, 0x3E, 0xEB, 0x24, 0xD4, 0x08, 0x0D, 0xA9, 0x71, 0x04, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0x18 },
    { 0xC2, 0x00, 0x2B, 0x17, 0x51, 0xC2, 0x1E, 0x4D, 0x97, 0x7C, 0x00, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0x19 },
    { 0xC6, 0x01, 0x2D, 0xA7, 0x44, 0xC2, 0x06, 0x0E, 0xA7, 0x79, 0x06, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0x00 },
    { 0xC2, 0x0C, 0x06, 0x06, 0x55, 0xC2, 0x3F, 0x09, 0x86, 0x7D, 0x0A, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0x0A },
    { 0xC2, 0x2E, 0x4F, 0x77, 0x00, 0xC4, 0x08, 0x0E, 0x98, 0x59, 0x0A, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0x00 },
    { 0xC2, 0x30, 0x4F, 0xCA, 0x01, 0xC4, 0x0D, 0x0E, 0xB8, 0x7F, 0x08, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0x00 },
    { 0xC4, 0x29, 0x4F, 0xCA, 0x03, 0xC8, 0x0D, 0x0C, 0xB7, 0x7D, 0x00, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0x0B },
    { 0xC2, 0x40, 0x3C, 0x96, 0x58, 0xC4, 0xDE, 0x0E, 0xC7, 0x7C, 0x00, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0x20 },
    { 0x31, 0x13, 0x2D, 0xD7, 0x3C, 0xE2, 0x18, 0x2E, 0xB8, 0x7C, 0x08, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0x00 },
    { 0x22, 0x86, 0x0D, 0xD7, 0x50, 0xE4, 0x18, 0x5E, 0xB8, 0x7C, 0x06, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0x28 },
    { 0xF2, 0x0A, 0x0D, 0xD7, 0x40, 0xE4, 0x1F, 0x5E, 0xB8, 0x7C, 0x0A, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0x00 },
    { 0xF2, 0x09, 0x4B, 0xD6, 0x48, 0xE4, 0x1F, 0x1C, 0xB8, 0x7C, 0x0A, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0x28 },
    { 0x62, 0x11, 0x0C, 0xE6, 0x3C, 0xE4, 0x1F, 0x0C, 0xC8, 0x7C, 0x0A, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0x00 },
    { 0xE2, 0x12, 0x3D, 0xE6, 0x34, 0xE4, 0x1F, 0x7D, 0xB8, 0x7C, 0x0A, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0x00 },
    { 0xE2, 0x13, 0x3D, 0xE6, 0x34, 0xE4, 0x1F, 0x5D, 0xB8, 0x7D, 0x08, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0x00 },
    { 0xA2, 0x40, 0x5D, 0xBA, 0x3F, 0xE2, 0x00, 0x8F, 0xD8, 0x79, 0x00, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0x00 },
    { 0xE2, 0x40, 0x3D, 0xDA, 0x3B, 0xE1, 0x00, 0x7E, 0xD8, 0x7A, 0x04, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0x00 },
    { 0x62, 0x00, 0x6D, 0xFA, 0x5D, 0xE2, 0x00, 0x8F, 0xC8, 0x79, 0x04, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0x00 },
    { 0xE1, 0x00, 0x4E, 0xDB, 0x4A, 0xE3, 0x18, 0x6F, 0xE9, 0x7E, 0x00, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0x00 },
    { 0xE1, 0x00, 0x4E, 0xDB, 0x66, 0xE2, 0x00, 0x7F, 0xE9, 0x7E, 0x06, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0x00 },
    { 0x02, 0x0F, 0x66, 0xAA, 0x51, 0x02, 0x64, 0x29, 0xF9, 0x7C, 0x08, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0x04 },
    { 0x16, 0x4A, 0x04, 0xBA, 0x39, 0xC2, 0x58, 0x2D, 0xCA, 0x7C, 0x0A, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0x03 },
    { 0x02, 0x00, 0x01, 0x7A, 0x79, 0x02, 0x3F, 0x28, 0xEA, 0x7C, 0x08, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0x02 },
    { 0x62, 0x53, 0x9C, 0xBA, 0x31, 0x62, 0x5B, 0xAD, 0xC9, 0x55, 0x04, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0x00 },
    { 0xF2, 0x40, 0x6E, 0xDA, 0x49, 0xE2, 0x13, 0x8F, 0xF9, 0x7D, 0x08, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0x00 },
    { 0xE2, 0x40, 0x8F, 0xFA, 0x50, 0xF2, 0x04, 0x7F, 0xFA, 0x7D, 0x0A, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0x00 },
    { 0xE4, 0xA0, 0xCE, 0x5B, 0x02, 0xE2, 0x32, 0x7F, 0xFB, 0x3D, 0x04, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0x00 },
    { 0xE6, 0x80, 0x9C, 0x99, 0x42, 0xE2, 0x04, 0x7D, 0x78, 0x60, 0x04, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0x00 },
    { 0xEA, 0xA0, 0xAC, 0x67, 0x02, 0xE2, 0x00, 0x7C, 0x7A, 0x7C, 0x06, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0x00 },
    { 0xE7, 0x94, 0xAD, 0xB7, 0x03, 0xE2, 0x00, 0x7C, 0xBA, 0x7C, 0x00, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0x00 },
    { 0xC3, 0x3F, 0x4B, 0xE9, 0x7E, 0xC1, 0x3F, 0x9B, 0xF9, 0x7F, 0x0B, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0x06 },
    { 0xB2, 0x20, 0xAD, 0xE9, 0x00, 0x62, 0x05, 0x8F, 0xC8, 0x68, 0x0E, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0x00 },
    { 0xF2, 0x00, 0x8F, 0xFB, 0x50, 0xF6, 0x47, 0x8F, 0xE9, 0x68, 0x08, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0x00 },
    { 0xF2, 0x00, 0xAF, 0x88, 0x58, 0xF2, 0x54, 0x6E, 0xC9, 0x7C, 0x0A, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0x00 },
    { 0xF2, 0x2A, 0x9F, 0x98, 0x01, 0xE2, 0x84, 0x4E, 0x78, 0x6C, 0x0E, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0x00 },
    { 0xE2, 0x02, 0x9F, 0xB8, 0x48, 0x22, 0x89, 0x9F, 0xE8, 0x7C, 0x00, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0x00 },
    { 0xE2, 0x2A, 0x7F, 0xB8, 0x01, 0xE4, 0x00, 0x0D, 0xC5, 0x7C, 0x0C, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0x00 },
    { 0xE4, 0x28, 0x8E, 0xE8, 0x01, 0xF2, 0x00, 0x4D, 0xD6, 0x7D, 0x0C, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0x00 },
    { 0x62, 0x23, 0x8F, 0xEA, 0x00, 0xF2, 0x00, 0x5E, 0xD9, 0x7C, 0x0C, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0x00 },
    { 0xB4, 0x26, 0x6E, 0x98, 0x01, 0x62, 0x00, 0x7D, 0xC8, 0x7D, 0x00, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0x00 },
    { 0xE2, 0x2E, 0x20, 0xD9, 0x01, 0xF2, 0x0F, 0x90, 0xF8, 0x78, 0x0E, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0x00 },
    { 0xE4, 0x28, 0x7E, 0xF8, 0x01, 0xE2, 0x23, 0x8E, 0xE8, 0x7D, 0x08, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0x00 },
    { 0xB8, 0x28, 0x9E, 0x98, 0x01, 0x62, 0x00, 0x3D, 0xC8, 0x7D, 0x08, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0x00 },
    { 0x62, 0x00, 0x8E, 0xC9, 0x3D, 0xE6, 0x00, 0x7E, 0xD8, 0x68, 0x0A, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0x00 },
    { 0xE2, 0x00, 0x5F, 0xF9, 0x48, 0xE6, 0x98, 0x8F, 0xF8, 0x7D, 0x08, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0x00 },
    { 0x62, 0x0C, 0x6E, 0xD8, 0x3D, 0x2A, 0x06, 0x7D, 0xD8, 0x58, 0x04, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0x00 },
    { 0xE4, 0x00, 0x7E, 0x89, 0x38, 0xE6, 0x84, 0x80, 0xF8, 0x68, 0x0C, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0x00 },
    { 0xE4, 0x80, 0x6C, 0xD9, 0x30, 0xE2, 0x00, 0x8D, 0xC8, 0x7C, 0x00, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0x00 },
    { 0xE2, 0x80, 0x88, 0x48, 0x40, 0xE2, 0x0A, 0x7D, 0xA8, 0x7C, 0x08, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0x00 },
    { 0xE4, 0x00, 0x77, 0xC5, 0x54, 0xE2, 0x00, 0x9E, 0xD7, 0x70, 0x06, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0x00 },
    { 0xE4, 0x80, 0x86, 0xB9, 0x64, 0xE2, 0x05, 0x9F, 0xD7, 0x78, 0x0A, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0x00 },
    { 0xE2, 0x00, 0x68, 0x68, 0x56, 0xE2, 0x08, 0x9B, 0xB3, 0x7C, 0x08, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0x00 },
    { 0xE4, 0x00, 0xA6, 0x87, 0x41, 0xE2, 0x0A, 0x7E, 0xC9, 0x7C, 0x06, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0x00 },
    { 0xE4, 0x80, 0x9A, 0xB8, 0x48, 0xE2, 0x00, 0x9E, 0xF9, 0x60, 0x09, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0x00 },
    { 0xE2, 0x80, 0x8E, 0x64, 0x68, 0xE2, 0x28, 0x6F, 0x73, 0x7C, 0x01, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0x00 },
    { 0xE8, 0x00, 0x7D, 0x99, 0x54, 0xE6, 0x80, 0x80, 0xF8, 0x7C, 0x0C, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0x00 },
    { 0xE6, 0x00, 0x9F, 0xB9, 0x6D, 0xE1, 0x00, 0x8F, 0xC8, 0x7D, 0x02, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0x00 },
    { 0xE4, 0x00, 0x09, 0x68, 0x4A, 0xE2, 0x2B, 0x9E, 0xF3, 0x7C, 0x0E, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0x00 },
    { 0xC4, 0x00, 0x99, 0xE8, 0x3B, 0xE2, 0x25, 0x6F, 0x93, 0x7C, 0x0E, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0x00 },
    { 0xE6, 0x00, 0x6F, 0xDA, 0x69, 0xE2, 0x05, 0x2F, 0xD8, 0x6A, 0x08, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0x00 },
    { 0xEC, 0x60, 0x9D, 0xC7, 0x00, 0xE2, 0x21, 0x7F, 0xC9, 0x7C, 0x06, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0x00 },
    { 0xE3, 0x00, 0x0F, 0xF7, 0x7D, 0xE1, 0x3F, 0x0F, 0xA7, 0x01, 0x0D, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0x00 },
    { 0xE4, 0xA9, 0x0F, 0xA8, 0x02, 0xE2, 0x3C, 0x5F, 0xDA, 0x3C, 0x0E, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0x00 },
    { 0xE8, 0x40, 0x0D, 0x89, 0x7D, 0xE2, 0x17, 0x7E, 0xD9, 0x7C, 0x07, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0x00 },
    { 0xE1, 0x00, 0xDF, 0x8A, 0x56, 0xE2, 0x5E, 0xCF, 0xBA, 0x7E, 0x08, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0x00 },
    { 0xE2, 0x00, 0x0B, 0x68, 0x60, 0xE2, 0x01, 0x9E, 0xB8, 0x7C, 0x0A, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0x00 },
    { 0xEA, 0x00, 0xAE, 0xAB, 0x49, 0xE2, 0x00, 0xAE, 0xBA, 0x6C, 0x08, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0x00 },
    { 0xEB, 0x80, 0x8C, 0xCB, 0x3A, 0xE2, 0x86, 0xAF, 0xCA, 0x7C, 0x08, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0x00 },
    { 0xE5, 0x40, 0xDB, 0x3B, 0x3C, 0xE2, 0x80, 0xBE, 0xCA, 0x71, 0x00, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0x00 },
    { 0xE4, 0x00, 0x9E, 0xAA, 0x3D, 0xE1, 0x43, 0x0F, 0xBA, 0x7E, 0x04, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0x00 },
    { 0xE7, 0x40, 0xEC, 0xCA, 0x44, 0xE2, 0x03, 0xBF, 0xBA, 0x66, 0x02, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0x00 },
    { 0xEA, 0x00, 0x68, 0xB8, 0x48, 0xE2, 0x0A, 0x8E, 0xB8, 0x7C, 0x0C, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0x00 },
    { 0x61, 0x00, 0xBE, 0x99, 0x7E, 0xE3, 0x40, 0xCF, 0xCA, 0x7D, 0x09, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0x00 },
    { 0xCD, 0x00, 0x0B, 0x00, 0x48, 0xC2, 0x58, 0x0C, 0x00, 0x7C, 0x0C, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0x1C },
    { 0xE2, 0x00, 0x0E, 0x00, 0x52, 0xE2, 0x58, 0x5F, 0xD0, 0x7D, 0x08, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0x00 },
    { 0xCC, 0x00, 0x7D, 0xDA, 0x40, 0xC2, 0x00, 0x5E, 0x9B, 0x58, 0x0C, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0x00 },
    { 0xE9, 0xC0, 0xEE, 0xD8, 0x43, 0xE2, 0x05, 0xDD, 0xAA, 0x70, 0x06, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0x00 },
    { 0xDA, 0x00, 0x8F, 0xAC, 0x4A, 0x22, 0x05, 0x8D, 0x8A, 0x75, 0x02, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0x00 },
    { 0x62, 0x8A, 0xCB, 0x7A, 0x74, 0xE6, 0x56, 0xAF, 0xDB, 0x70, 0x02, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0x00 },
    { 0xC2, 0x41, 0xAC, 0x5B, 0x5B, 0xC2, 0x80, 0x0D, 0xCB, 0x7D, 0x0A, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0x12 },
    { 0x75, 0x00, 0x0E, 0xCB, 0x5A, 0xE2, 0x1E, 0x0A, 0xC9, 0x7D, 0x0A, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0x10 },
    { 0x41, 0x00, 0x0E, 0xEA, 0x53, 0xC2, 0x00, 0x08, 0xCA, 0x7C, 0x08, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0x07 },
    { 0xC1, 0x40, 0x0C, 0x59, 0x6A, 0xC2, 0x80, 0x3C, 0xAB, 0x7C, 0x08, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0x0D },
    { 0x4B, 0x00, 0x0A, 0xF5, 0x61, 0xC2, 0x19, 0x0C, 0xE9, 0x7C, 0x08, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0x07 },
    { 0x62, 0x00, 0x7F, 0xD8, 0x54, 0xEA, 0x00, 0x8F, 0xD8, 0x7D, 0x0A, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0x00 },
    { 0xE1, 0x00, 0x7F, 0xD9, 0x56, 0xE1, 0x00, 0x8F, 0xD8, 0x7E, 0x06, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0x00 },
    { 0xE1, 0x00, 0x7F, 0xD9, 0x56, 0xE1, 0x00, 0x8F, 0xD8, 0x7E, 0x06, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0x00 },
    { 0xCF, 0x40, 0x09, 0xEA, 0x54, 0xC4, 0x00, 0x0C, 0xDB, 0x64, 0x08, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0x02 },
    { 0xCF, 0x40, 0x0C, 0xAA, 0x54, 0xC4, 0x00, 0x18, 0xF9, 0x64, 0x0C, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0x02 },
    { 0xC9, 0x0E, 0x88, 0xD9, 0x3E, 0xC2, 0x08, 0x1A, 0xEA, 0x6C, 0x0C, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0x05 },
    { 0x03, 0x00, 0x15, 0x00, 0x64, 0x02, 0x00, 0x08, 0x00, 0x7C, 0x09, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0x02 },
    { 0x01, 0x00, 0x47, 0xD7, 0x6C, 0x01, 0x3F, 0x0C, 0xFB, 0x7C, 0x0A, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0x04 },
    { 0x00, 0x00, 0x36, 0x67, 0x7C, 0x01, 0x3F, 0x0E, 0xFA, 0x7C, 0x00, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0x05 },
    { 0x02, 0x00, 0x36, 0x68, 0x7C, 0x01, 0x3F, 0x0E, 0xFA, 0x7C, 0x00, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0x05 },
    { 0xCB, 0x00, 0xAF, 0x00, 0x7E, 0xC0, 0x00, 0xC0, 0x06, 0x7F, 0x0E, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0x0F },
    { 0x05, 0x0D, 0x80, 0xA6, 0x7F, 0x0B, 0x38, 0xA9, 0xD8, 0x00, 0x0E, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0x04 },
    { 0x0F, 0x00, 0x90, 0xFA, 0x68, 0x06, 0x00, 0xA7, 0x39, 0x54, 0x0E, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0x06 },
    { 0xC9, 0x15, 0xDD, 0xFF, 0x7C, 0x00, 0x00, 0xE7, 0xFC, 0x6C, 0x0E, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0x38 },
    { 0x48, 0x3C, 0x30, 0xF6, 0x03, 0x0A, 0x38, 0x97, 0xE8, 0x00, 0x0E, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0x04 },
    { 0x07, 0x80, 0x0B, 0xC8, 0x65, 0x02, 0x3F, 0x0C, 0xEA, 0x7C, 0x0F, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0x05 },
    { 0x00, 0x21, 0x66, 0x40, 0x03, 0x00, 0x3F, 0x47, 0x00, 0x00, 0x0E, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0x02 },
    { 0x08, 0x00, 0x0B, 0x3C, 0x7C, 0x08, 0x3F, 0x06, 0xF3, 0x00, 0x0E, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0x02 },
    { 0x00, 0x3F, 0x4C, 0xFB, 0x00, 0x00, 0x3F, 0x0A, 0xE9, 0x7C, 0x0E, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0, { 0, 0, 0, 0, 0, 0, 0, 0 }, 0x05 }
};

static const unsigned char kAdlibInstrHack[95] = {
    0x00, 0xf0, 0x14, 0x7d, 0x00,
    0x00, 0x00, 0x03,
    0x00, 0x00, 0x07, 0x0f, 0x00, 0x00, 0x08, 0x00,
    0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0xf7,
    0x00, 0xf0, 0x41, 0x7d, 0x10,
    0x00, 0x01,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0xf7,
    0x00, 0xb0, 0x07, 0x64
};

static unsigned long be32(const unsigned char *p)
{
    return ((unsigned long)p[0] << 24) | ((unsigned long)p[1] << 16) |
                  ((unsigned long)p[2] << 8) | p[3];
}

static void put_be32(unsigned char *p, unsigned long v)
{
    p[0] = (unsigned char)((v >> 24) & 0xff);
    p[1] = (unsigned char)((v >> 16) & 0xff);
    p[2] = (unsigned char)((v >> 8) & 0xff);
    p[3] = (unsigned char)(v & 0xff);
}

static unsigned char *write_vlq(unsigned char *ptr, int value)
{
    if (value > 0x7f) {
        if (value > 0x3fff) {
            *ptr++ = (unsigned char)((value >> 14) | 0x80);
            value &= 0x3fff;
        }
        *ptr++ = (unsigned char)((value >> 7) | 0x80);
        value &= 0x7f;
    }
    *ptr++ = (unsigned char)value;
    return ptr;
}

CPlayer *ClaaPlayer::factory(Copl *newopl)
{
    return new ClaaPlayer(newopl);
}

ClaaPlayer::ClaaPlayer(Copl *newopl)
    : CPlayer(newopl), data(0), flen(0), type(TYPE_NONE), oldAdlib(false),
    playing(false), seeking(false), jumped(false), songend(false),
    track(0), trackLen(0), dynamicChanAllocation(false), waitingCount(0),
    hangingCount(0)
{
    memset(regCache, 0, sizeof(regCache));
    createLookup();
}

ClaaPlayer::~ClaaPlayer()
{
    if (data)
        delete [] data;
}

bool ClaaPlayer::load(const std::string &filename, const CFileProvider &fp)
{
    binistream *f = fp.open(filename);
    unsigned char hdr[12];
    unsigned long size;

    if (!f)
        return false;

    size = fp.filesize(f);
    if (size < 6) {
        AdPlug_LogWrite("ClaaPlayer::load(\"%s\"): Truncated header!\n", filename.c_str());
        fp.close(f);
        return false;
    }

    memset(hdr, 0, sizeof(hdr));
    f->readString((char *)hdr, size < 12 ? size : 12);

    type = TYPE_NONE;
    if (hdr[0] == 'A' && hdr[1] == 'D' && hdr[2] == 'L' && hdr[3] == ' ') {
        if (size < 12 || memcmp(hdr + 8, "MDhd", 4) != 0) {
            AdPlug_LogWrite("ClaaPlayer::load(\"%s\"): Truncated ADL header!\n", filename.c_str());
            fp.close(f);
            return false;
        }
        type = TYPE_ADL;
    } else if (u32_unaligned(hdr) == size &&
                          hdr[4] == 'A' && hdr[5] == 'D') {
        if (size < 16) {
            AdPlug_LogWrite("ClaaPlayer::load(\"%s\"): Truncated AD header!\n", filename.c_str());
            fp.close(f);
            return false;
        }
        type = TYPE_AD;
    }

    if (type == TYPE_NONE) {
        AdPlug_LogWrite("ClaaPlayer::load(\"%s\"): Not a LucasArts AD/ADL file!\n",
                                        filename.c_str());
        fp.close(f);
        return false;
    }

    unsigned char *raw = new unsigned char[size];
    f->seek(0);
    f->readString((char *)raw, size);
    fp.close(f);

    unsigned char *song = raw;
    unsigned long songSize = size;
    oldAdlib = false;

    if (type == TYPE_AD) {
        unsigned char *converted = 0;
        unsigned long convertedSize = 0;
        /* ScummVM sees the AD resource after the 4-byte size and 2-byte tag. */
        if (!convertAD(raw + 6, size - 6, &converted, &convertedSize)) {
            delete [] raw;
            AdPlug_LogWrite("ClaaPlayer::load(\"%s\"): AD conversion failed!\n", filename.c_str());
            return false;
        }
        delete [] raw;
        song = converted;
        songSize = convertedSize;
        oldAdlib = true;
    }

    if (data)
        delete [] data;
    data = song;
    flen = songSize;

    if (!loadSong(data, flen)) {
        AdPlug_LogWrite("ClaaPlayer::load(\"%s\"): Invalid ADL song data!\n", filename.c_str());
        return false;
    }

    rewind(0);
    return true;
}

bool ClaaPlayer::convertAD(const unsigned char *src, unsigned long size,
                                                      unsigned char **out, unsigned long *outSize)
{
    const int ppqn = 480;
    const unsigned long midiHeader = 46;
    unsigned long total;
    unsigned char *buf, *ptr;
    const unsigned char *res, *channel, *instr, *trackBytes, *end;
    unsigned char ticks, playOnce, numInstr;
    unsigned long dw;
    unsigned long trackSize;
    int i, ch;
    bool indy3;

    if (size < 4)
        return false;

    /* Dump bytes after "AD": MI1 uses 7F 00, Indy3 uses C8 00. */
    indy3 = (src[0] == 0xc8);
    res = src + 2;
    size -= 2;
    if (size < 0x91 || res[0] != 0x80)
        return false;

    ticks = res[1];
    playOnce = res[2];
    numInstr = res[8];
    if (!ticks)
        ticks = 1;
    if (numInstr > 8)
        numInstr = 8;

    channel = res + 9;
    instr = res + 0x11;
    trackBytes = res + 0x11 + 8 * 16;
    trackSize = size - (0x11 + 8 * 16);

    total = midiHeader + 7 + 8 * sizeof(kAdlibInstrHack) + trackSize + 24;
    buf = new unsigned char[total];
    memset(buf, 0, total);
    ptr = buf;

    put_be32(ptr + 4, total);
    memcpy(ptr, "ADL ", 4); ptr += 4;
    ptr += 4;
    memcpy(ptr, "MDhd", 4); ptr += 4;
    ptr[3] = 8; ptr += 4;
    ptr += 8;
    memcpy(ptr, "MThd", 4); ptr += 4;
    ptr[3] = 6; ptr += 4;
    ptr[1] = 0; ptr[3] = 1; ptr += 4;
    *ptr++ = (unsigned char)(ppqn >> 8);
    *ptr++ = (unsigned char)(ppqn & 0xff);
    memcpy(ptr, "MTrk", 4); ptr += 4;
    put_be32(ptr, total); ptr += 4;

    if (indy3)
        dw = 500000UL * 256 / 473 * ppqn / ticks;
    else
        dw = 500000UL * 256 / ticks;

    memcpy(ptr, "\x00\xff\x51\x03", 4); ptr += 4;
    *ptr++ = (unsigned char)((dw >> 16) & 0xff);
    *ptr++ = (unsigned char)((dw >> 8) & 0xff);
    *ptr++ = (unsigned char)(dw & 0xff);

    for (i = 0; i < numInstr; i++) {
        const unsigned char *in = instr + i * 16;
        ch = channel[i] - 1;
        if (ch < 0 || ch > 15)
            continue;
        memcpy(ptr, kAdlibInstrHack, sizeof(kAdlibInstrHack));
        ptr[5] = (unsigned char)(ptr[5] + ch);
        ptr[28] = (unsigned char)(ptr[28] + ch);
        ptr[92] = (unsigned char)(ptr[92] + ch);

        ptr[30 + 0] = (in[3] >> 4) & 0xf;
        ptr[30 + 1] = in[3] & 0xf;
        ptr[30 + 2] = (in[4] >> 4) & 0xf;
        ptr[30 + 3] = in[4] & 0xf;
        ptr[30 + 4] = ((~in[5]) >> 4) & 0xf;
        ptr[30 + 5] = (~in[5]) & 0xf;
        ptr[30 + 6] = ((~in[6]) >> 4) & 0xf;
        ptr[30 + 7] = (~in[6]) & 0xf;
        ptr[30 + 8] = (in[7] >> 4) & 0xf;
        ptr[30 + 9] = in[7] & 0xf;
        ptr[30 + 10] = (in[8] >> 4) & 0xf;
        ptr[30 + 11] = in[8] & 0xf;
        ptr[30 + 12] = (in[9] >> 4) & 0xf;
        ptr[30 + 13] = in[9] & 0xf;
        ptr[30 + 14] = ((~in[10]) >> 4) & 0xf;
        ptr[30 + 15] = (~in[10]) & 0xf;
        ptr[30 + 16] = ((~in[11]) >> 4) & 0xf;
        ptr[30 + 17] = (~in[11]) & 0xf;
        ptr[30 + 18] = (in[12] >> 4) & 0xf;
        ptr[30 + 19] = in[12] & 0xf;
        ptr[30 + 20] = (in[2] >> 4) & 0xf;
        ptr[30 + 21] = in[2] & 0xf;
        ptr += sizeof(kAdlibInstrHack);
    }

    ptr = write_vlq(ptr, ppqn / 3);
    memcpy(ptr, trackBytes, trackSize);
    ptr += trackSize;

    if (!playOnce) {
        unsigned char *scan = ptr - trackSize;
        end = ptr;
        while (scan + 1 < end) {
            if (scan[0] == 0xff && scan[1] == 0x2f)
                break;
            scan++;
        }
        if (scan + 1 >= end || (unsigned long)(scan - buf) + 21 > total) {
            delete [] buf;
            return false;
        }
        /* Overwrite the end-of-track marker. The preceding delta stays in place. */
        {
            int jumpOffset = ppqn / 3;
            memcpy(scan, "\xf0\x13\x7d\x30\x00", 5); scan += 5;
            memcpy(scan, "\x00\x00", 2); scan += 2;
            memcpy(scan, "\x00\x00\x00\x00", 4); scan += 4;
            memcpy(scan, "\x00\x00\x00\x01", 4); scan += 4;
            *scan++ = (unsigned char)((jumpOffset >> 12) & 0x0f);
            *scan++ = (unsigned char)((jumpOffset >> 8) & 0x0f);
            *scan++ = (unsigned char)((jumpOffset >> 4) & 0x0f);
            *scan++ = (unsigned char)(jumpOffset & 0x0f);
            memcpy(scan, "\x00\xf7", 2); scan += 2;
            ptr = scan;
        }
    }

    *outSize = (unsigned long)(ptr - buf);
    put_be32(buf + 4, *outSize);
    put_be32(buf + 42, *outSize - 46);
    *out = buf;
    return true;
}

bool ClaaPlayer::loadSong(const unsigned char *buf, unsigned long size)
{
    unsigned long pos = 0;
    unsigned long mdhd;

    if (size < 24 || memcmp(buf, "ADL ", 4) != 0)
        return false;

    mdhd = 8;
    if (memcmp(buf + mdhd, "MDhd", 4) != 0)
        return false;

    pos = 24;
    while (pos + 8 <= size && memcmp(buf + pos, "MThd", 4) != 0)
        pos++;
    if (pos + 14 > size)
        return false;
    ppqn = (unsigned short)((buf[pos + 12] << 8) | buf[pos + 13]);
    if (!ppqn)
        ppqn = 480;

    pos += 8 + be32(buf + pos + 4);
    if (pos + 8 > size || memcmp(buf + pos, "MTrk", 4) != 0)
        return false;
    track = buf + pos + 8;
    trackLen = be32(buf + pos + 4);
    /* Keep the declared length inside the song buffer. Adding pos + 8 to a
     * file-derived length can wrap, so compare against the remaining bytes. */
    if (trackLen == 0 || trackLen > size - (pos + 8))
        trackLen = size - (pos + 8);
    /* MI1 and DOTT reassign channels by priority. MI2 and Indy4 keep a
     * channel until the part is shut down, and those dumps start with
     * part-allocation SysEx. Converted AD tracks also contain that SysEx,
     * so the old-header flag selects the MI1 rule directly. */
    dynamicChanAllocation = oldAdlib || !trackHasPartAlloc();
    return trackLen > 0;
}

void ClaaPlayer::rewind(int)
{
    resetEngine();
    startSong();
}

float ClaaPlayer::getrefresh()
{
    return 250.0f;
}

std::string ClaaPlayer::gettype()
{
    if (type == TYPE_ADL)
        return std::string("LucasArts AdLib (ADL)");
    if (type == TYPE_AD)
        return std::string("LucasArts AdLib (AD)");
    return std::string("LucasArts AdLib");
}

bool ClaaPlayer::update()
{
    if (!playing)
        return false;

    onMusicTimer();
    onAdlibTimer();
    if (!playing)
        songend = true;
    return playing && !songend;
}

void ClaaPlayer::createLookup()
{
    int i, j, sum;
    for (i = 0; i < 64; i++) {
        sum = i;
        for (j = 0; j < 32; j++) {
            volLookup[i][j] = (unsigned char)(sum >> 5);
            sum += i;
        }
    }
    for (i = 0; i < 64; i++)
        volLookup[i][0] = 0;
}

void ClaaPlayer::resetEngine()
{
    int i;

    opl->init();
    memset(regCache, 0, sizeof(regCache));
    smallHeader = oldAdlib;
    waitingCount = 0;
    timerCounter = 0;
    timerIncrease = smallHeader ? 473 : 0xD69;
    timerThreshold = smallHeader ? 1000 : 0x411B;
    voiceIndex = -1;
    randSeed = 1;
    memset(curNote, 0, sizeof(curNote));
    memset(chanPitch, 0, sizeof(chanPitch));
    memset(voices, 0, sizeof(voices));
    memset(parts, 0, sizeof(parts));
    memset(globals, 0, sizeof(globals));
    memset(globalValid, 0, sizeof(globalValid));

    for (i = 0; i < 9; i++) {
        voices[i].channel = (unsigned char)i;
        voices[i].part = -1;
    }
    for (i = 0; i < 32; i++) {
        adlib[i].allocated = false;
        adlib[i].channel = (unsigned char)(i + (i >= 9 ? 1 : 0));
        adlib[i].pitchBend = 0;
        adlib[i].pitchBendFactor = 2;
        adlib[i].transpose = 0;
        adlib[i].volume = 0;
        adlib[i].detune = 0;
        adlib[i].modWheel = 0;
        adlib[i].pedal = false;
        adlib[i].priority = 127;
        adlib[i].pan = 64;
        adlib[i].voices = 0;
        partProgramGM(&adlib[i], 0);
    }

    adlibWrite(8, 0x40);
    adlibWrite(0xBD, 0x00);
    adlibWrite(1, 0x20);

    playerVol = 127;
    playerVolEff = 127;
    playerPri = 0x80;
    playerPan = 0;
    playerTranspose = 0;
    playerDetune = 0;
    speed = 128;
    loopCount = 0;
    memset(activeNotes, 0, sizeof(activeNotes));
    memset(hanging, 0, sizeof(hanging));
    hangingCount = 0;
    playing = false;
    seeking = false;
    jumped = false;
    songend = false;
}

void ClaaPlayer::startSong()
{
    const unsigned char *mdhd;

    if (!data || !track)
        return;

    mdhd = data + 8;
    if (be32(mdhd + 4) && (mdhd[10] | mdhd[11] | mdhd[15])) {
        playerPri = mdhd[10];
        playerVol = mdhd[11];
        playerPan = (signed char)mdhd[12];
        playerTranspose = (signed char)mdhd[13];
        playerDetune = (signed char)mdhd[14];
        speed = mdhd[15] ? mdhd[15] : 128;
    }
    playerVolEff = playerVol;
    setSpeed(speed);
    setTempo(500000);

    trackPos = 0;
    running = 0;
    playTick = lastTick = 0;
    playTime = lastTime = 0;
    haveEvent = false;
    playing = readEvent();
}

void ClaaPlayer::adlibWrite(int reg, int val)
{
    if (reg < 0 || reg > 255)
        return;
    if (regCache[reg] == (unsigned char)val)
        return;
    regCache[reg] = (unsigned char)val;
    opl->write(reg, val);
}

unsigned char ClaaPlayer::adlibGet(int reg) const
{
    if (reg < 0 || reg > 255)
        return 0;
    return regCache[reg];
}

int ClaaPlayer::lookupVolume(int a, int b) const
{
    if (b == 0)
        return 0;
    if (b == 31)
        return a;
    if (a < -63 || a > 63)
        return b * (a + 1) >> 5;
    if (b < 0) {
        if (a < 0)
            return volLookup[-a][-b];
        return -volLookup[a][-b];
    }
    if (a < 0)
        return -volLookup[-a][b];
    return volLookup[a][b];
}

int ClaaPlayer::randomNr(int a)
{
    if (randSeed & 1) {
        randSeed >>= 1;
        randSeed ^= 0xB8;
    } else {
        randSeed >>= 1;
    }
    return randSeed * a >> 8;
}

void ClaaPlayer::onAdlibTimer()
{
    int i;
    timerCounter += timerIncrease;
    while (timerCounter >= timerThreshold) {
        timerCounter -= timerThreshold;
        for (i = 0; i < 9; i++) {
            Voice *v = &voices[i];
            if (v->part < 0)
                continue;
            if (v->duration && (v->duration -= 0x11) <= 0) {
                voiceOff(v);
                return;
            }
            if (v->envA.active)
                incEnvelope(v, &v->envA, &v->ctlA);
            if (v->envB.active)
                incEnvelope(v, &v->envB, &v->ctlB);
        }
    }
}

void ClaaPlayer::onMusicTimer()
{
    unsigned long endTime;
    unsigned long eventTime;
    unsigned long eventTick;
    unsigned int beat, tick;
    int guard = 0;

    if (!playing || !haveEvent)
        return;

    updateHangingNotes();

    beat = (unsigned int)(playTick / 480 + 1);
    tick = (unsigned int)(playTick % 480);
    if (loopCount && (beat > loopFromBeat ||
                                        (beat == loopFromBeat && tick >= loopFromTick))) {
        unsigned long target = (loopToBeat ? loopToBeat - 1 : 0) * 480 + loopToTick;
        unsigned long source = playTick;

        loopCount--;
        jumpToTick(target);
        if (target <= source)
            songend = true;
        return;
    }

    endTime = playTime + timerRate;
    while (playing && haveEvent && guard++ < 4096) {
        eventTick = lastTick + nextDelta;
        eventTime = lastTime + (eventTick - lastTick) * usecPerTick;

        if (eventTime > endTime)
            break;

        jumped = false;
        processEvent(true);
        if (!playing)
            return;
        if (jumped)
            return;

        playTime = lastTime = eventTime;
        playTick = lastTick = eventTick;
        if (!readEvent()) {
            playing = false;
            return;
        }
    }

    if (playing) {
        playTime = endTime;
        if (usecPerTick)
            playTick = lastTick + (endTime - lastTime) / usecPerTick;
    }
}

unsigned char ClaaPlayer::readByte()
{
    if (trackPos >= trackLen)
        return 0;
    return track[trackPos++];
}

unsigned long ClaaPlayer::readVLQ()
{
    unsigned long value = 0;
    int i;
    for (i = 0; i < 4; i++) {
        unsigned char b = readByte();
        value = (value << 7) | (b & 0x7f);
        if (!(b & 0x80))
            break;
    }
    return value;
}

bool ClaaPlayer::readEvent()
{
    unsigned char b;
    haveEvent = false;
    if (trackPos >= trackLen)
        return false;

    nextDelta = readVLQ();
    if (trackPos >= trackLen)
        return false;
    b = track[trackPos];
    if (b & 0x80) {
        nextEvent = b;
        trackPos++;
    } else {
        nextEvent = running;
    }
    if (nextEvent < 0x80)
        return false;
    if (nextEvent < 0xf0)
        running = nextEvent;
    haveEvent = true;
    return true;
}

void ClaaPlayer::processEvent(bool fire)
{
    unsigned char cmd = nextEvent & 0xf0;
    unsigned char p1 = 0, p2 = 0;
    unsigned long len;
    const unsigned char *ext;

    if (nextEvent == 0xf0 || nextEvent == 0xf7) {
        len = readVLQ();
        if (trackPos + len > trackLen)
            len = trackLen - trackPos;
        ext = track + trackPos;
        trackPos += len;
        if (fire && len) {
            if (ext[len - 1] == 0xf7)
                handleSysex(ext, (unsigned short)(len - 1));
            else
                handleSysex(ext, (unsigned short)len);
        }
        return;
    }

    if (nextEvent == 0xff) {
        unsigned char meta = readByte();
        len = readVLQ();
        if (trackPos + len > trackLen)
            len = trackLen - trackPos;
        ext = track + trackPos;
        trackPos += len;
        if (meta == 0x2f) {
            playing = false;
            songend = true;
            return;
        }
        if (meta == 0x51 && len >= 3)
            setTempo(((unsigned long)ext[0] << 16) | ((unsigned long)ext[1] << 8) | ext[2]);
        return;
    }

    switch (cmd) {
    case 0xc0:
    case 0xd0:
        p1 = readByte();
        break;
    default:
        p1 = readByte();
        p2 = readByte();
        break;
    }

    if (!fire)
        return;
    if (cmd == 0x90 && p2 == 0)
        midiMessage((unsigned char)(0x80 | (nextEvent & 0x0f)), p1, 0);
    else
        midiMessage(nextEvent, p1, p2);
}

void ClaaPlayer::decodeSysex(const unsigned char *src, unsigned char *dst, int len)
{
    while (len >= 0) {
        *dst++ = (unsigned char)(((src[0] << 4) & 0xff) | (src[1] & 0x0f));
        src += 2;
        len -= 2;
    }
}

void ClaaPlayer::handleSysex(const unsigned char *msg, unsigned short len)
{
    unsigned char buf[128];
    unsigned char code, chan, slot;
    Part *part;
    int i;

    if (len < 2 || msg[0] != 0x7d)
        return;
    msg++;
    len--;
    code = *msg++;
    len--;

    switch (code) {
    case 0:
        if (len < 17)
            return;
        chan = msg[0] & 0x0f;
        part = getPart(chan);
        if (!part)
            return;
        decodeSysex(msg + 1, buf + 1, len - 1);
        partSetOnOff(part, (buf[1] & 0x01) != 0);
        part->pri = buf[2];
        part->priEff = (unsigned char)(buf[2] + playerPri);
        part->vol = buf[3];
        partVolume(part);
        part->pan = (signed char)buf[4];
        part->transpose = (signed char)buf[5];
        partApplyTranspose(part);
        partSetDetune(part, (signed char)buf[6]);
        part->pitchBendFactor = buf[7];
        if (buf[8] < 32) {
            if (globalValid[buf[8]]) {
                part->instr = globals[buf[8]];
                part->instrValid = true;
                part->unassigned = false;
            } else {
                memset(&part->instr, 0, sizeof(part->instr));
                part->instrValid = true;
                part->unassigned = false;
            }
        }
        /* Early drivers assign the channel here. Dynamic reallocation can
         * fail to hand one out, so SysEx 0 keeps the older path. */
        if (part->adlib < 0) {
            part->adlib = allocateChannel(part->priEff);
            if (part->adlib < 0)
                suspendPart(part);
            else
                removeSuspendedPart(part);
        }
        partSendAll(part);
        break;

    case 1:
        if (!len)
            return;
        part = getPart(msg[0]);
        if (part)
            partUninit(part);
        break;

    case 2:
        if (!dynamicChanAllocation)
            uninitParts();
        break;

    case 16:
        if (len < 2)
            return;
        chan = msg[0] & 0x0f;
        part = getPart(chan);
        if (!part)
            return;
        if (len == 62 || len == 48) {
            decodeSysex(msg + 2, buf, len - 2);
            memcpy(&part->instr, buf, sizeof(Instrument));
            part->instrValid = true;
            part->unassigned = false;
            sendInstrument(part);
        }
        break;

    case 17:
        if (len < 3)
            return;
        slot = msg[2];
        if (slot < 32 && (len == 63 || len == 49)) {
            decodeSysex(msg + 3, buf, len - 3);
            memcpy(&globals[slot], buf, sizeof(Instrument));
            globalValid[slot] = true;
        }
        break;

    case 48:
        if (seeking || len < 2)
            return;
        decodeSysex(msg + 1, buf, len - 1);
        maybeJump(buf[0],
                            ((unsigned int)buf[1] << 8) | buf[2],
                            ((unsigned int)buf[3] << 8) | buf[4],
                            ((unsigned int)buf[5] << 8) | buf[6]);
        break;

    case 49:
        if (len < 2)
            return;
        decodeSysex(msg + 1, buf, len - 1);
        maybeSetTranspose(buf);
        break;

    case 50:
        if (len < 2)
            return;
        buf[0] = msg[0] & 0x0f;
        decodeSysex(msg + 1, buf + 1, len - 1);
        maybePartOnOff(buf);
        break;

    case 51:
        if (len < 2)
            return;
        buf[0] = msg[0] & 0x0f;
        decodeSysex(msg + 1, buf + 1, len - 1);
        maybeSetVolume(buf);
        break;

    case 80:
        if (len < 2)
            return;
        decodeSysex(msg + 1, buf, len - 1);
        loopToBeat = (unsigned short)(((unsigned int)buf[2] << 8) | buf[3]);
        loopToTick = (unsigned short)(((unsigned int)buf[4] << 8) | buf[5]);
        loopFromBeat = (unsigned short)(((unsigned int)buf[6] << 8) | buf[7]);
        loopFromTick = (unsigned short)(((unsigned int)buf[8] << 8) | buf[9]);
        if (loopToBeat + 1 < loopFromBeat) {
            if (!loopToBeat)
                loopToBeat = 1;
            loopCount = (unsigned short)(((unsigned int)buf[0] << 8) | buf[1]);
        }
        break;

    case 81:
        loopCount = 0;
        break;

    default:
        break;
    }
    (void)i;
}

void ClaaPlayer::midiMessage(unsigned char status, unsigned char p1, unsigned char p2)
{
    unsigned char cmd = status & 0xf0;
    unsigned char chan = status & 0x0f;
    Part *part = getPart(chan);

    switch (cmd) {
    case 0x80:
        if (p1 < 128)
            activeNotes[p1] &= (unsigned short)~(1u << chan);
        if (part)
            partNoteOff(part, p1);
        break;
    case 0x90:
        if (p1 < 128)
            activeNotes[p1] |= (unsigned short)(1u << chan);
        if (part)
            partNoteOn(part, p1, p2);
        break;
    case 0xb0:
        part = (p1 == 123) ? getActivePart(chan) : getPart(chan);
        if (!part)
            return;
        switch (p1) {
        case 1: part->modWheel = p2; if (part->adlib >= 0) partControl(&adlib[part->adlib], 1, p2); break;
        case 7: part->vol = p2; partVolume(part); break;
        case 10: part->pan = (signed char)(p2 - 0x40); break;
        case 16: part->pitchBendFactor = p2; if (part->adlib >= 0) adlib[part->adlib].pitchBendFactor = p2; break;
        case 17:
            part->detune = (signed char)(p2 - 0x40);
            part->detuneEff = (signed char)(part->detune + playerDetune);
            if (part->adlib >= 0) {
                adlib[part->adlib].detune = part->detuneEff;
            }
            break;
        case 18:
            part->pri = (signed char)(p2 - 0x40);
            part->priEff = (unsigned char)(part->pri + playerPri);
            if (part->adlib >= 0)
                adlib[part->adlib].priority = part->priEff;
            reallocateMidiChannels();
            break;
        case 64:
            part->pedal = p2 != 0;
            if (part->adlib >= 0)
                partControl(&adlib[part->adlib], 64, p2);
            break;
        case 123:
            if (part->adlib >= 0) {
                while (adlib[part->adlib].voices)
                    voiceOff(adlib[part->adlib].voices);
            }
            break;
        default:
            break;
        }
        break;
    case 0xc0:
        if (part && p1 < 32) {
            if (globalValid[p1]) {
                part->instr = globals[p1];
                part->instrValid = true;
            } else {
                memset(&part->instr, 0, sizeof(part->instr));
                part->instrValid = true;
            }
            part->unassigned = false;
            sendInstrument(part);
        }
        break;
    case 0xe0:
        if (part) {
            part->pitchBend = (short)(((p2 << 7) | p1) - 0x2000);
            if (part->adlib >= 0)
                partPitchBend(&adlib[part->adlib], part->pitchBend);
        }
        break;
    default:
        break;
    }
}

ClaaPlayer::Part *ClaaPlayer::getActivePart(unsigned char chan)
{
    if (chan > 15 || !parts[chan].used)
        return 0;
    return &parts[chan];
}

ClaaPlayer::Part *ClaaPlayer::getPart(unsigned char chan)
{
    Part *part;

    if (chan > 15)
        return 0;
    part = &parts[chan];
    if (!part->used) {
        memset(part, 0, sizeof(*part));
        part->used = true;
        part->chan = chan;
        part->on = true;
        part->vol = 127;
        part->pri = 0;
        part->priEff = playerPri;
        part->volEff = playerVolEff;
        part->pan = playerPan;
        part->panEff = playerPan;
        part->transpose = 0;
        part->transposeEff = playerTranspose;
        part->detune = 0;
        part->detuneEff = playerDetune;
        part->pitchBendFactor = 2;
        part->unassigned = true;
        part->instrValid = false;
        part->adlib = -1;
    }
    return part;
}

int ClaaPlayer::allocateChannel(unsigned char pri)
{
    int i;
    Part *best = 0;

    for (i = 0; i < 32; i++) {
        if (!adlib[i].allocated) {
            adlib[i].allocated = true;
            return i;
        }
    }

    for (i = 0; i < 16; i++) {
        if (parts[i].used && parts[i].adlib >= 0 && parts[i].priEff <= pri) {
            pri = parts[i].priEff;
            best = &parts[i];
        }
    }

    if (best) {
        partOff(best, true);
        suspendPart(best);
        for (i = 0; i < 32; i++) {
            if (!adlib[i].allocated) {
                adlib[i].allocated = true;
                return i;
            }
        }
    }
    return -1;
}

void ClaaPlayer::releaseChannel(int idx)
{
    if (idx >= 0 && idx < 32)
        adlib[idx].allocated = false;
}

bool ClaaPlayer::reassignChannelAndResume(int idx)
{
    while (waitingCount > 0) {
        unsigned char chan = waitingChan[0];
        int i;
        for (i = 1; i < waitingCount; i++)
            waitingChan[i - 1] = waitingChan[i];
        waitingCount--;
        if (chan < 16 && parts[chan].used) {
            parts[chan].adlib = idx;
            partSendAll(&parts[chan]);
            return true;
        }
    }
    return false;
}

void ClaaPlayer::suspendPart(Part *part)
{
    int i;

    if (!part || waitingCount >= 16)
        return;
    for (i = 0; i < waitingCount; i++) {
        if (waitingChan[i] == part->chan)
            return;
    }
    for (i = 0; i < waitingCount; i++) {
        if (parts[waitingChan[i]].priEff <= part->priEff) {
            int j;
            for (j = waitingCount; j > i; j--)
                waitingChan[j] = waitingChan[j - 1];
            waitingChan[i] = part->chan;
            waitingCount++;
            return;
        }
    }
    waitingChan[waitingCount++] = part->chan;
}

void ClaaPlayer::removeSuspendedPart(Part *part)
{
    int i;

    if (!part)
        return;
    for (i = 0; i < waitingCount; i++) {
        if (waitingChan[i] == part->chan) {
            int j;
            for (j = i + 1; j < waitingCount; j++)
                waitingChan[j - 1] = waitingChan[j];
            waitingCount--;
            return;
        }
    }
}

void ClaaPlayer::reallocateMidiChannels()
{
    int i;

    if (!dynamicChanAllocation)
        return;

    while (true) {
        Part *hipart = 0;
        Part *lopart = 0;
        unsigned char hipri = 0;
        unsigned char lopri = 255;

        for (i = 0; i < 16; i++) {
            if (parts[i].used && parts[i].on && parts[i].adlib < 0 &&
                parts[i].priEff >= hipri) {
                hipri = parts[i].priEff;
                hipart = &parts[i];
            }
        }
        if (!hipart)
            return;

        hipart->adlib = -1;
        for (i = 0; i < 32; i++) {
            if (!adlib[i].allocated) {
                adlib[i].allocated = true;
                hipart->adlib = i;
                break;
            }
        }
        if (hipart->adlib < 0) {
            for (i = 0; i < 16; i++) {
                if (parts[i].used && parts[i].adlib >= 0 && parts[i].priEff <= lopri) {
                    lopri = parts[i].priEff;
                    lopart = &parts[i];
                }
            }
            if (!lopart || lopri >= hipri)
                return;
            partOff(lopart, true);
            for (i = 0; i < 32; i++) {
                if (!adlib[i].allocated) {
                    adlib[i].allocated = true;
                    hipart->adlib = i;
                    break;
                }
            }
            if (hipart->adlib < 0)
                return;
        }
        removeSuspendedPart(hipart);
        partSendAll(hipart);
    }
}

bool ClaaPlayer::clearToTransmit(Part *part)
{
    if (part->adlib >= 0)
        return true;
    if (part->instrValid)
        reallocateMidiChannels();
    return false;
}

void ClaaPlayer::partOff(Part *part, bool dropChannel)
{
    AdlibPart *ap;

    if (!part || part->adlib < 0)
        return;
    ap = &adlib[part->adlib];
    ap->pedal = false;
    while (ap->voices)
        voiceOff(ap->voices);
    if (!dropChannel)
        return;
    releaseChannel(part->adlib);
    part->adlib = -1;
}

void ClaaPlayer::partUninit(Part *part)
{
    int mc;

    if (!part || !part->used)
        return;
    partOff(part, false);
    mc = part->adlib;
    part->adlib = -1;
    if (mc >= 0 && !reassignChannelAndResume(mc))
        releaseChannel(mc);
    removeSuspendedPart(part);
    part->used = false;
}

void ClaaPlayer::uninitParts()
{
    int i;

    for (i = 0; i < 16; i++) {
        if (parts[i].used)
            partUninit(&parts[i]);
    }
    reallocateMidiChannels();
}

void ClaaPlayer::partSetOnOff(Part *part, bool on)
{
    if (!part || part->on == on)
        return;
    part->on = on;
    if (!on)
        partOff(part, dynamicChanAllocation);
    reallocateMidiChannels();
}

static int transposeClamp(int value, int low, int high)
{
    if (low > value)
        value += (low - value + 11) / 12 * 12;
    if (high < value)
        value -= (value - high + 11) / 12 * 12;
    return value;
}

void ClaaPlayer::retunePart(Part *part)
{
    Voice *v;
    AdlibPart *ap;

    if (!part || part->adlib < 0)
        return;
    ap = &adlib[part->adlib];
    for (v = ap->voices; v; v = v->next)
        noteOnFreq(v->channel, (unsigned char)(v->note + ap->transpose),
                   (ap->pitchBend * ap->pitchBendFactor >> 6) + ap->detune);
}

void ClaaPlayer::partSetDetune(Part *part, signed char detune)
{
    int value;

    if (!part)
        return;
    value = detune + playerDetune;
    if (value > 127)
        value = 127;
    if (value < -128)
        value = -128;
    part->detune = detune;
    part->detuneEff = (signed char)value;
    if (part->adlib >= 0) {
        adlib[part->adlib].detune = part->detuneEff;
        retunePart(part);
    }
}

void ClaaPlayer::partApplyTranspose(Part *part)
{
    int lim;

    if (!part)
        return;
    lim = (dynamicChanAllocation && !oldAdlib) ? 12 : 24;
    if (part->transpose == -128)
        part->transposeEff = 0;
    else
        part->transposeEff = (signed char)transposeClamp(part->transpose + playerTranspose, -lim, lim);
    if (part->adlib >= 0) {
        adlib[part->adlib].transpose = part->transposeEff;
        retunePart(part);
    }
}

void ClaaPlayer::setPlayerTranspose(unsigned char relative, signed char value)
{
    int i;

    if (value > 24 || value < -24 || relative > 1)
        return;
    if (relative)
        value = (signed char)transposeClamp(playerTranspose + value, -7, 7);
    playerTranspose = value;
    for (i = 0; i < 16; i++) {
        if (parts[i].used)
            partApplyTranspose(&parts[i]);
    }
}

void ClaaPlayer::maybeSetTranspose(const unsigned char *buf)
{
    if (buf[0])
        return;
    setPlayerTranspose(buf[1], (signed char)buf[2]);
}

void ClaaPlayer::maybePartOnOff(const unsigned char *buf)
{
    Part *part;

    if (buf[1])
        return;
    part = getPart(buf[0]);
    if (part)
        partSetOnOff(part, buf[2] != 0);
}

void ClaaPlayer::maybeSetVolume(const unsigned char *buf)
{
    Part *part;

    if (buf[1])
        return;
    part = getPart(buf[0]);
    if (part) {
        part->vol = buf[2];
        partVolume(part);
    }
}

bool ClaaPlayer::trackHasPartAlloc() const
{
    unsigned long pos = 0;
    unsigned long limit;
    unsigned char running = 0;

    if (!track || !data || track < data ||
        (unsigned long)(track - data) > flen)
        return false;
    limit = flen - (unsigned long)(track - data);
    if (trackLen < limit)
        limit = trackLen;
    if (!limit)
        return false;

    while (pos < limit) {
        unsigned char status, cmd;
        unsigned long len = 0;
        int n;

        for (n = 0; n < 4 && pos < limit; n++) {
            unsigned char b = track[pos++];
            if (!(b & 0x80))
                break;
        }
        if (pos >= limit)
            break;
        status = track[pos];
        if (status & 0x80) {
            pos++;
            if (status < 0xf0)
                running = status;
        } else {
            status = running;
        }
        if (status < 0x80)
            break;

        if (status == 0xff) {
            if (pos >= limit)
                break;
            pos++;
            for (n = 0; n < 4 && pos < limit; n++) {
                unsigned char b = track[pos++];
                len = (len << 7) | (b & 0x7f);
                if (!(b & 0x80))
                    break;
            }
            if (len > limit - pos)
                break;
            pos += len;
            continue;
        }
        if (status == 0xf0 || status == 0xf7) {
            for (n = 0; n < 4 && pos < limit; n++) {
                unsigned char b = track[pos++];
                len = (len << 7) | (b & 0x7f);
                if (!(b & 0x80))
                    break;
            }
            if (len > limit - pos)
                break;
            if (pos + 1 < limit && len >= 2 &&
                track[pos] == 0x7d && track[pos + 1] == 0x00)
                return true;
            pos += len;
            continue;
        }

        cmd = status & 0xf0;
        if (cmd == 0xc0 || cmd == 0xd0) {
            if (pos >= limit)
                break;
            pos++;
        } else {
            if (limit - pos < 2)
                break;
            pos += 2;
        }
    }
    return false;
}

void ClaaPlayer::sendInstrument(Part *part)
{
    if (!part)
        return;
    if (part->adlib >= 0)
        partCustomInstr(&adlib[part->adlib], (unsigned char *)&part->instr);
    else
        clearToTransmit(part);
}

void ClaaPlayer::partVolume(Part *part)
{
    unsigned short vol = (unsigned short)((part->vol + 1) * playerVolEff);
    part->volEff = (unsigned char)(vol >> 7);
    if (part->adlib >= 0)
        partControl(&adlib[part->adlib], 7, part->volEff);
}

void ClaaPlayer::partSendAll(Part *part)
{
    AdlibPart *ap;
    if (!clearToTransmit(part))
        return;
    ap = &adlib[part->adlib];
    ap->pitchBendFactor = part->pitchBendFactor;
    ap->transpose = part->transposeEff;
    ap->detune = part->detuneEff;
    ap->pitchBend = part->pitchBend;
    partVolume(part);
    ap->pedal = part->pedal;
    ap->modWheel = part->modWheel;
    ap->priority = part->priEff;
    if (part->instrValid)
        partCustomInstr(ap, (unsigned char *)&part->instr);
}

void ClaaPlayer::partNoteOn(Part *part, unsigned char note, unsigned char vel)
{
    if (!part->on)
        return;
    if (part->unassigned && !part->instrValid)
        return;
    if (part->adlib >= 0 && part->instrValid)
        partKeyOn(&adlib[part->adlib], note, vel);
}

void ClaaPlayer::partNoteOff(Part *part, unsigned char note)
{
    if (part->adlib >= 0)
        partKeyOff(&adlib[part->adlib], note);
}

void ClaaPlayer::setSpeed(unsigned char spd)
{
    speed = spd;
    timerRate = ((4000UL * speed) >> 7);
    if (!timerRate)
        timerRate = 4000;
}

void ClaaPlayer::setTempo(unsigned long tmp)
{
    tempo = tmp ? tmp : 500000;
    usecPerTick = (tempo + (ppqn >> 2)) / ppqn;
    if (!usecPerTick)
        usecPerTick = 1;
}

bool ClaaPlayer::jumpToTick(unsigned long tick)
{
    unsigned long guard = 0;
    unsigned long oldTick = lastTick;
    unsigned long oldPos = trackPos;
    unsigned char oldRunning = running;

    if (haveEvent && lastTick + nextDelta > oldTick)
        oldTick = lastTick + nextDelta;
    if (playTick > oldTick)
        oldTick = playTick;
    unsigned short saved[128];

    memcpy(saved, activeNotes, sizeof(saved));
    trackPos = 0;
    running = 0;
    playTick = lastTick = 0;
    playTime = lastTime = 0;
    haveEvent = false;
    playing = true;
    seeking = true;
    jumped = true;
    if (!readEvent()) {
        seeking = false;
        playing = false;
        return false;
    }

    while (haveEvent && guard++ < 200000) {
        unsigned long eventTick = lastTick + nextDelta;
        if (eventTick >= tick) {
            playTime = lastTime + (tick - lastTick) * usecPerTick;
            playTick = tick;
            seeking = false;
            hangActiveNotes(saved, oldTick, oldPos, oldRunning);
            turnOffPedals();
            return true;
        }
        processEvent(true);
        lastTime += (eventTick - lastTick) * usecPerTick;
        lastTick = eventTick;
        playTick = eventTick;
        playTime = lastTime;
        if (!playing) {
            seeking = false;
            return false;
        }
        if (!readEvent()) {
            seeking = false;
            playing = false;
            return false;
        }
    }
    seeking = false;
    return false;
}

void ClaaPlayer::addHangingNote(unsigned char chan, unsigned char note, unsigned long timeLeft)
{
    int i;
    int freeSlot = -1;

    if (!timeLeft)
        timeLeft = 1;
    for (i = 0; i < 32; i++) {
        if (hanging[i].timeLeft && hanging[i].channel == chan && hanging[i].note == note) {
            hanging[i].timeLeft = timeLeft;
            return;
        }
        if (!hanging[i].timeLeft && freeSlot < 0)
            freeSlot = i;
    }
    if (freeSlot < 0)
        return;
    hanging[freeSlot].channel = chan;
    hanging[freeSlot].note = note;
    hanging[freeSlot].timeLeft = timeLeft;
    hangingCount++;
}

void ClaaPlayer::hangActiveNotes(const unsigned short *saved, unsigned long oldTick,
                                unsigned long oldPos, unsigned char oldRunning)
{
    unsigned short left[128];
    unsigned long pos = oldPos;
    unsigned long tick = oldTick;
    unsigned char run = oldRunning;
    int remain = 0;
    int i, chan;

    memcpy(left, saved, sizeof(left));
    for (i = 0; i < 128; i++) {
        if (left[i])
            remain++;
    }

    while (remain && pos < trackLen) {
        unsigned long delta = 0;
        unsigned char status, cmd, p1;
        int n;

        for (n = 0; n < 4 && pos < trackLen; n++) {
            unsigned char b = track[pos++];
            delta = (delta << 7) | (b & 0x7f);
            if (!(b & 0x80))
                break;
        }
        tick += delta;
        if (pos >= trackLen)
            break;
        status = track[pos];
        if (status & 0x80) {
            pos++;
            if (status < 0xf0)
                run = status;
        } else {
            status = run;
        }
        if (status < 0x80)
            break;
        if (status == 0xff) {
            unsigned char meta;
            unsigned long len = 0;
            if (pos >= trackLen)
                break;
            meta = track[pos++];
            for (n = 0; n < 4 && pos < trackLen; n++) {
                unsigned char b = track[pos++];
                len = (len << 7) | (b & 0x7f);
                if (!(b & 0x80))
                    break;
            }
            pos += len;
            if (meta == 0x2f)
                break;
            continue;
        }
        if (status == 0xf0 || status == 0xf7) {
            unsigned long len = 0;
            for (n = 0; n < 4 && pos < trackLen; n++) {
                unsigned char b = track[pos++];
                len = (len << 7) | (b & 0x7f);
                if (!(b & 0x80))
                    break;
            }
            pos += len;
            continue;
        }
        cmd = status & 0xf0;
        chan = status & 0x0f;
        if (cmd == 0xc0 || cmd == 0xd0) {
            pos++;
            continue;
        }
        if (pos + 1 >= trackLen)
            break;
        p1 = track[pos];
        if ((cmd == 0x80 || (cmd == 0x90 && track[pos + 1] == 0)) && p1 < 128 &&
            (left[p1] & (1u << chan))) {
            unsigned long dt = tick > oldTick ? tick - oldTick : 0;
            addHangingNote((unsigned char)chan, p1, dt * usecPerTick);
            left[p1] &= (unsigned short)~(1u << chan);
            if (!left[p1])
                remain--;
        }
        pos += 2;
    }

    for (i = 0; i < 128; i++) {
        for (chan = 0; chan < 16; chan++) {
            if (left[i] & (1u << chan))
                midiMessage((unsigned char)(0x80 | chan), (unsigned char)i, 0);
        }
    }
}

void ClaaPlayer::updateHangingNotes()
{
    int i;

    if (!hangingCount)
        return;
    for (i = 0; i < 32; i++) {
        if (!hanging[i].timeLeft)
            continue;
        if (hanging[i].timeLeft <= timerRate) {
            midiMessage((unsigned char)(0x80 | hanging[i].channel), hanging[i].note, 0);
            hanging[i].timeLeft = 0;
            hangingCount--;
        } else {
            hanging[i].timeLeft -= timerRate;
        }
    }
}

void ClaaPlayer::turnOffPedals()
{
    int i;

    for (i = 0; i < 16; i++) {
        if (parts[i].used && parts[i].pedal) {
            parts[i].pedal = false;
            if (parts[i].adlib >= 0)
                partControl(&adlib[parts[i].adlib], 64, 0);
        }
    }
}

void ClaaPlayer::maybeJump(unsigned char cmd, unsigned int trk, unsigned int beat, unsigned int tick)
{
    unsigned long target;
    unsigned long source;
    (void)trk;
    if (cmd)
        return;
    if (!beat)
        beat = 1;
    target = (beat - 1) * 480 + tick;
    source = lastTick + nextDelta;
    if (playTick > source)
        source = playTick;
    jumpToTick(target);
    /* A backward jump is the loop point. Report songend so songlength()
     * stops after one pass, while the jump itself keeps the loop intact. */
    if (target <= source)
        songend = true;
}

void ClaaPlayer::allNotesOff()
{
    int i;
    for (i = 0; i < 9; i++) {
        if (voices[i].part >= 0)
            voiceOff(&voices[i]);
    }
}

void ClaaPlayer::partProgramGM(AdlibPart *p, unsigned char program)
{
    if (program < 128)
        p->instr = kGmInstruments[program];
}

void ClaaPlayer::partCustomInstr(AdlibPart *p, const unsigned char *instr)
{
    memcpy(&p->instr, instr, sizeof(Instrument));
}

void ClaaPlayer::partControl(AdlibPart *p, unsigned char ctrl, unsigned char val)
{
    Voice *v;
    switch (ctrl) {
    case 1:
        p->modWheel = val;
        for (v = p->voices; v; v = v->next) {
            if (v->envA.active && v->ctlA.flag0x40)
                v->envA.modWheel = (signed char)(val >> 2);
            if (v->envB.active && v->ctlB.flag0x40)
                v->envB.modWheel = (signed char)(val >> 2);
        }
        break;
    case 7:
        p->volume = val;
        for (v = p->voices; v; v = v->next) {
            int c = p->volume >> 2;
            if (!smallHeader) {
                setParam(v->channel, 0, kVolTable[volLookup[v->vol2][c]]);
                if (v->twoChan)
                    setParam(v->channel, 13, kVolTable[volLookup[v->vol1][c]]);
            }
        }
        break;
    case 64:
        p->pedal = val != 0;
        if (!p->pedal) {
            v = p->voices;
            while (v) {
                Voice *n = v->next;
                if (v->waitPedal)
                    voiceOff(v);
                v = n;
            }
        }
        break;
    default:
        break;
    }
}

void ClaaPlayer::partPitchBend(AdlibPart *p, short bend)
{
    Voice *v;
    p->pitchBend = bend;
    for (v = p->voices; v; v = v->next)
        noteOnFreq(v->channel, (unsigned char)(v->note + p->transpose),
                              (p->pitchBend * p->pitchBendFactor >> 6) + p->detune);
}

void ClaaPlayer::partKeyOn(AdlibPart *p, unsigned char note, unsigned char vel)
{
    Voice *v = allocateVoice(p->priority);
    if (!v)
        return;
    linkVoice(p, v);
    voiceKeyOn(v, &p->instr, note, vel);
}

void ClaaPlayer::partKeyOff(AdlibPart *p, unsigned char note)
{
    Voice *v = p->voices;
    while (v) {
        Voice *n = v->next;
        if (v->note == note) {
            if (p->pedal)
                v->waitPedal = 1;
            else
                voiceOff(v);
        }
        v = n;
    }
}

ClaaPlayer::Voice *ClaaPlayer::allocateVoice(unsigned char pri)
{
    int i;
    Voice *best = 0;
    unsigned char bestPri = pri;

    for (i = 0; i < 9; i++) {
        Voice *ac;
        if (++voiceIndex >= 9)
            voiceIndex = 0;
        ac = &voices[voiceIndex];
        if (ac->part < 0)
            return ac;
        if (!ac->next && ac->part >= 0 && adlib[ac->part].priority <= bestPri) {
            bestPri = adlib[ac->part].priority;
            best = ac;
        }
    }
    if (smallHeader)
        return 0;
    if (best)
        voiceOff(best);
    return best;
}

void ClaaPlayer::linkVoice(AdlibPart *p, Voice *v)
{
    int idx = (int)(p - adlib);
    v->part = idx;
    v->next = p->voices;
    p->voices = v;
    v->prev = 0;
    if (v->next)
        v->next->prev = v;
}

void ClaaPlayer::voiceOff(Voice *v)
{
    Voice *tmp;
    if (v->part < 0)
        return;
    keyOff(v->channel);
    tmp = v->prev;
    if (v->next)
        v->next->prev = tmp;
    if (tmp)
        tmp->next = v->next;
    else
        adlib[v->part].voices = v->next;
    v->part = -1;
    v->next = v->prev = 0;
}

void ClaaPlayer::voiceKeyOn(Voice *v, const Instrument *instr, unsigned char note, unsigned char vel)
{
    AdlibPart *part = &adlib[v->part];
    unsigned char vol1, vol2;

    v->twoChan = instr->feedback & 1;
    v->note = note;
    v->waitPedal = 0;
    v->duration = instr->duration;
    if (v->duration)
        v->duration = (short)(v->duration * 63);

    if (!smallHeader)
        vol1 = (unsigned char)((instr->modScal & 0x3f) + volLookup[vel >> 1][instr->modWave >> 2]);
    else
        vol1 = (unsigned char)(0x3f - (instr->modScal & 0x3f));
    if (vol1 > 0x3f)
        vol1 = 0x3f;
    v->vol1 = vol1;

    if (!smallHeader)
        vol2 = (unsigned char)((instr->carScal & 0x3f) + volLookup[vel >> 1][instr->carWave >> 2]);
    else
        vol2 = (unsigned char)(0x3f - (instr->carScal & 0x3f));
    if (vol2 > 0x3f)
        vol2 = 0x3f;
    v->vol2 = vol2;

    if (!smallHeader) {
        int c = part->volume >> 2;
        vol2 = kVolTable[volLookup[vol2][c]];
        if (v->twoChan)
            vol1 = kVolTable[volLookup[vol1][c]];
    }

    setupChannel(v->channel, instr, vol1, vol2);
    noteOnFreqEx(v->channel, (unsigned char)(note + part->transpose),
                              part->detune + (part->pitchBend * part->pitchBendFactor >> 6));

    v->ctlA.env = &v->envB;
    v->ctlB.env = &v->envA;
    if (instr->flagsA & 0x80)
        initEnvelope(v, &v->envA, &v->ctlA, instr->flagsA, &instr->extraA);
    else
        v->envA.active = 0;
    if (instr->flagsB & 0x80)
        initEnvelope(v, &v->envB, &v->ctlB, instr->flagsB, &instr->extraB);
    else
        v->envB.active = 0;
}

void ClaaPlayer::setupChannel(int chan, const Instrument *instr, unsigned char vol1, unsigned char vol2)
{
    int op = kOp1[chan];
    adlibWrite(op + 0x20, instr->modChar);
    adlibWrite(op + 0x40, (instr->modScal | 0x3f) - vol1);
    adlibWrite(op + 0x60, 0xff & ~instr->modAD);
    adlibWrite(op + 0x80, 0xff & ~instr->modSR);
    adlibWrite(op + 0xE0, instr->modWave);

    op = kOp2[chan];
    adlibWrite(op + 0x20, instr->carChar);
    adlibWrite(op + 0x40, (instr->carScal | 0x3f) - vol2);
    adlibWrite(op + 0x60, 0xff & ~instr->carAD);
    adlibWrite(op + 0x80, 0xff & ~instr->carSR);
    adlibWrite(op + 0xE0, instr->carWave);
    adlibWrite(chan + 0xC0, instr->feedback);
}

void ClaaPlayer::noteOnFreq(int chan, unsigned char note, int mod)
{
    int code = (note << 7) + mod;
    curNote[chan] = code;
    playNote(chan, (short)chanPitch[chan] + code);
}

void ClaaPlayer::noteOnFreqEx(int chan, unsigned char note, int mod)
{
    int code = (note << 7) + mod;
    curNote[chan] = code;
    chanPitch[chan] = 0;
    playNote(chan, code);
}

void ClaaPlayer::playNote(int chan, int note)
{
    unsigned char note2, oct, notex, old;
    int i;

    note2 = (unsigned char)((note >> 7) - 4);
    if (note2 >= 128)
        note2 = 0;
    oct = (unsigned char)(note2 / 12);
    if (oct > 7)
        oct = 7 << 2;
    else
        oct <<= 2;
    notex = (unsigned char)(note2 % 12 + 3);

    old = adlibGet(chan + 0xB0);
    if (old & 0x20) {
        old = (unsigned char)(old & ~0x20);
        if (oct > old) {
            if (notex < 6) {
                notex = (unsigned char)(notex + 12);
                oct = (unsigned char)(oct - 4);
            }
        } else if (oct < old) {
            if (notex > 11) {
                notex = (unsigned char)(notex - 12);
                oct = (unsigned char)(oct + 4);
            }
        }
    }

    i = (notex << 3) + ((note >> 4) & 0x7);
    if (i < 0)
        i = 0;
    if (i >= (int)sizeof(kNoteFreq))
        i = (int)sizeof(kNoteFreq) - 1;
    adlibWrite(chan + 0xA0, kNoteFreq[i]);
    adlibWrite(chan + 0xB0, oct | 0x20);
}

void ClaaPlayer::keyOff(int chan)
{
    unsigned char reg = (unsigned char)(chan + 0xB0);
    adlibWrite(reg, adlibGet(reg) & ~0x20);
}

void ClaaPlayer::keyOnOff(int chan)
{
    unsigned char reg = (unsigned char)(chan + 0xB0);
    unsigned char val = adlibGet(reg);
    adlibWrite(reg, val & ~0x20);
    adlibWrite(reg, val | 0x20);
}

void ClaaPlayer::setParam(int channel, unsigned char param, int value)
{
    const SetParam *as;
    int reg;

    if (param <= 12) {
        reg = kOp2[channel];
    } else if (param <= 25) {
        param = (unsigned char)(param - 13);
        reg = kOp1[channel];
    } else if (param <= 27) {
        param = (unsigned char)(param - 13);
        reg = channel;
    } else if (param == 28 || param == 29) {
        if (param == 28)
            value -= 15;
        else
            value -= 383;
        value *= 16;
        chanPitch[channel] = value;
        playNote(channel, curNote[channel] + value);
        return;
    } else {
        return;
    }

    as = &kSetParam[param];
    if (as->inversion)
        value = as->inversion - value;
    reg += as->base;
    adlibWrite(reg, (adlibGet(reg) & ~as->mask) | (((unsigned char)value) << as->shift));
}

int ClaaPlayer::getParamValue(int chan, unsigned char param)
{
    const SetParam *as;
    int channel, val;

    if (param <= 12) {
        channel = kOp2[chan];
    } else if (param <= 25) {
        param = (unsigned char)(param - 13);
        channel = kOp1[chan];
    } else if (param <= 27) {
        param = (unsigned char)(param - 13);
        channel = chan;
    } else if (param == 28) {
        return 0xF;
    } else if (param == 29) {
        return 0x17F;
    } else {
        return 0;
    }

    as = &kSetParam[param];
    val = adlibGet(channel + as->base);
    val &= as->mask;
    val >>= as->shift;
    if (as->inversion)
        val = as->inversion - val;
    return val;
}

void ClaaPlayer::initEnvelope(Voice *v, Envelope *env, EnvCtrl *ctl, unsigned char flags, const InstrExtra *ie)
{
    AdlibPart *part = &adlib[v->part];
    ctl->modifyVal = 0;
    ctl->flag0x40 = flags & 0x40;
    env->loop = flags & 0x20;
    ctl->flag0x10 = flags & 0x10;
    ctl->param = kParamMap[flags & 0x0f];
    env->maxValue = kMaxVal[flags & 0x0f];
    env->unk3 = 31;
    env->modWheel = ctl->flag0x40 ? (signed char)(part->modWheel >> 2) : 31;

    switch (ctl->param) {
    case 0: env->startValue = v->vol2; break;
    case 13: env->startValue = v->vol1; break;
    case 30:
        env->startValue = 31;
        ctl->env->modWheel = 0;
        break;
    case 31:
        env->startValue = 0;
        ctl->env->unk3 = 0;
        break;
    default:
        env->startValue = (short)getParamValue(v->channel, ctl->param);
        break;
    }

    env->active = 1;
    if (!smallHeader) {
        env->curVal = 0;
    } else {
        env->curVal = env->startValue;
        env->startValue = 0;
    }
    env->modWheelLast = 31;
    env->count = ie->a;
    if (env->count)
        env->count = (short)(env->count * 63);
    env->tableA[0] = ie->b;
    env->tableA[1] = ie->d;
    env->tableA[2] = ie->f;
    env->tableA[3] = ie->g;
    env->tableB[0] = ie->c;
    env->tableB[1] = ie->e;
    env->tableB[2] = 0;
    env->tableB[3] = ie->h;
    setupEnvelope(env);
}

void ClaaPlayer::setupEnvelope(Envelope *env)
{
    int b, c, d, e, f, g, h;
    unsigned char t;

    b = env->unk3;
    f = env->active - 1;
    t = env->tableA[f];
    e = kNumSteps[volLookup[t & 0x7f][b]];
    if (t & 0x80)
        e = randomNr(e);
    if (e == 0)
        e++;
    env->numSteps = env->speedLoMax = (unsigned short)e;

    if (f != 2) {
        c = env->maxValue;
        g = env->startValue;
        t = env->tableB[f];
        d = lookupVolume(c, (t & 0x7f) - 31);
        if (t & 0x80)
            d = randomNr(d);
        if (d + g > c)
            h = c - g;
        else {
            h = d;
            if (d + g < 0)
                h = -g;
        }
        h -= env->curVal;
    } else {
        h = 0;
    }

    env->speedHi = (short)(h / e);
    if (h < 0) {
        h = -h;
        env->direction = -1;
    } else {
        env->direction = 1;
    }
    env->speedLo = (unsigned short)(h % e);
    env->speedLoCounter = 0;
}

unsigned char ClaaPlayer::envelopeTimer(Envelope *env, EnvCtrl *ctl)
{
    unsigned char result = 0;
    int i;

    if (env->count && (env->count -= 17) <= 0) {
        env->active = 0;
        return 0;
    }

    i = env->curVal + env->speedHi;
    env->speedLoCounter = (unsigned short)(env->speedLoCounter + env->speedLo);
    if (env->speedLoCounter >= env->speedLoMax) {
        env->speedLoCounter = (unsigned short)(env->speedLoCounter - env->speedLoMax);
        i += env->direction;
    }
    if (env->curVal != i || env->modWheel != env->modWheelLast) {
        env->curVal = (short)i;
        env->modWheelLast = env->modWheel;
        i = lookupVolume(i, env->modWheelLast);
        if (i != ctl->modifyVal) {
            ctl->modifyVal = (short)i;
            result = 1;
        }
    }

    if (!--env->numSteps) {
        env->active++;
        if (env->active > 4) {
            if (env->loop) {
                env->active = 1;
                result |= 2;
                setupEnvelope(env);
            } else {
                env->active = 0;
            }
        } else {
            setupEnvelope(env);
        }
    }
    return result;
}

void ClaaPlayer::incEnvelope(Voice *v, Envelope *env, EnvCtrl *ctl)
{
    unsigned char code = envelopeTimer(env, ctl);
    AdlibPart *part = &adlib[v->part];

    if (code & 1) {
        switch (ctl->param) {
        case 0:
            v->vol2 = (unsigned char)(env->startValue + ctl->modifyVal);
            if (!smallHeader)
                setParam(v->channel, 0, kVolTable[volLookup[v->vol2][part->volume >> 2]]);
            else
                setParam(v->channel, 0, v->vol2);
            break;
        case 13:
            v->vol1 = (unsigned char)(env->startValue + ctl->modifyVal);
            if (v->twoChan && !smallHeader)
                setParam(v->channel, 13, kVolTable[volLookup[v->vol1][part->volume >> 2]]);
            else
                setParam(v->channel, 13, v->vol1);
            break;
        case 30:
            ctl->env->modWheel = (signed char)ctl->modifyVal;
            break;
        case 31:
            ctl->env->unk3 = (signed char)ctl->modifyVal;
            break;
        default:
            setParam(v->channel, ctl->param, env->startValue + ctl->modifyVal);
            break;
        }
    }
    if ((code & 2) && ctl->flag0x10)
        keyOnOff(v->channel);
}
