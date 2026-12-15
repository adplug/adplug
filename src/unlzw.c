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
 * unlzw.c - Custom LZW decompression routine from Adlib Tracker II
 *           Adapted by Dmitry Smagin <dmitry.s.smagin@gmail.com>
 *           Originally by Stanislav Baranec <subz3ro.altair@gmail.com>
 *
 * REFERENCES:
 * https://github.com/ijsf/at2
 * http://www.adlibtracker.net/
 *
 */

#include <stdlib.h>
#include <stdint.h>
#include "unlzw.h"
#include "debug.h"

#define WORK_PTR_SIZE     65636u
#define WORK_MAX_ENTRY    ((WORK_PTR_SIZE - 3u) / 3u)   /* 21877 */

static uint16_t bitshift;
static uint32_t prevbitstring;

static uint16_t bitmask[6] = { 0x1ff, 0x3ff, 0x7ff, 0xfff, 0x1fff, 0x3fff };

static unsigned char *input_ptr;
static int input_size;
static unsigned char *output_ptr;
static unsigned int output_maxsize;
static int output_size;
static int input_error;

static int nextcode()
{
    int input_idx;
    uint32_t bitstring;

    input_idx = prevbitstring >> 3;
    if (input_idx < 0 || input_idx >= input_size) {
        AdPlug_LogWrite("unlzw: unexpected end of input at bit offset %u\n",
                        prevbitstring);
        input_error = 1;
        return 0x101;
    }

    bitstring = input_ptr[input_idx];
    if (input_idx + 1 < input_size)
        bitstring |= (uint32_t)input_ptr[input_idx + 1] << 8;
    if (input_idx + 2 < input_size)
        bitstring |= (uint32_t)input_ptr[input_idx + 2] << 16;

    bitstring >>= prevbitstring & 7;

    if (prevbitstring > UINT32_MAX - bitshift) {
        AdPlug_LogWrite("unlzw: bit stream position overflow\n");
        input_error = 1;
        return 0x101;
    }
    prevbitstring += bitshift;

    return bitstring & bitmask[bitshift - 9];
}

static void LZW_decode()
{
    uint8_t *stack = calloc(1, WORK_PTR_SIZE);
    uint8_t *work_ptr = calloc(1, WORK_PTR_SIZE);

    uint8_t le76, le77;
    uint16_t le6a, le6c, le6e, le70, le74;
    int stringlength;

    int code;
    int output_idx;

    int sp = 65536 - 1;

    if (!stack || !work_ptr) {
        AdPlug_LogWrite("unlzw: out of memory allocating decode tables\n");
        free(stack);
        free(work_ptr);
        output_size = 0;
        return;
    }

    stringlength = 0;
    bitshift = 9;
    le70 = 0x102;
    le74 = 0x200;
    output_idx = 0;
    code = 0;
    le6a = 0;
    le6c = 0;
    le6e = 0;
    le76 = 0;
    le77 = 0;
    prevbitstring = 0;
    input_error = 0;

    for (;;) {
        if (input_error) break;
        code = nextcode();
        if (code == 0x101)
            break;

        if (code == 0x100) {
            bitshift = 9;
            le74 = 0x200;
            le70 = 0x102;
            code = nextcode();
            if (code == 0x101 || input_error)
                break;
            le6a = code;
            le6c = code;
            le77 = code;
            le76 = code;

	    if (output_idx >= output_maxsize) {
                AdPlug_LogWrite("unlzw: output buffer full after clear code, stopping\n");
                goto error_out;
            }
            output_ptr[output_idx++] = code;
            continue;
        }

        le6a = code;
        le6e = code;

        if (code >= le70) {
            code = le6c;
            le6a = code;
            code = (code & 0xff00) + le76;
            if (sp <= 0) {
                AdPlug_LogWrite("unlzw: stack underflow expanding code %u\n", le6a);
                goto error_out;
            }
            sp--;
            stack[sp] = code;
            stringlength++;
        }

        while (le6a > 0xff) {
            if (le6a >= le70) {
                AdPlug_LogWrite("unlzw: invalid back-reference %u (dictionary size %u)\n",
                                le6a, le70);
                goto error_out;
            }
            code = (code & 0xff00) + work_ptr[(le6a * 3) + 2];
            if (sp <= 0) {
                AdPlug_LogWrite("unlzw: stack underflow while following back-reference %u\n",
                                le6a);
                goto error_out;
            }
            sp--;
            stack[sp] = code;
            stringlength++;
            code = work_ptr[le6a * 3] + (work_ptr[(le6a * 3) + 1] << 8);
            le6a = code;
        }

        code = le6a;
        le76 = code;
        le77 = code;
        if (sp <= 0) {
            AdPlug_LogWrite("unlzw: stack underflow emitting literal %u\n", code);
            goto error_out;
        }
        sp--;
        stack[sp] = code;
        stringlength++;

        while (stringlength--) {
	    if (output_idx >= output_maxsize) {
                AdPlug_LogWrite("unlzw: output buffer full, stopping\n");
                goto error_out;
            }
            output_ptr[output_idx++] = stack[sp++];
        }

        stringlength = 0;

        if (le70 > WORK_MAX_ENTRY) {
            AdPlug_LogWrite("unlzw: dictionary overflow at entry %u, refusing to grow further\n",
                            le70);
            goto error_out;
        }
        work_ptr[(le70 * 3) + 0] = le6c;
        work_ptr[(le70 * 3) + 1] = le6c >> 8;
        work_ptr[(le70 * 3) + 2] = le77;
        le70++;

        code = le6e;
        le6c = code;

        if (le70 >= le74 && bitshift < 14) {
            bitshift++;
            le74 <<= 1;
        }
    }

error_out:
    output_size = output_idx;
    free(stack);
    free(work_ptr);
}

int LZW_decompress(char *source, char *dest, int source_size, int destination_size)
{
    input_ptr = (unsigned char *)source;
    input_size = source_size;
    output_ptr = (unsigned char *)dest;
    output_maxsize = (destination_size > 0) ? (unsigned int)destination_size : 0;

    LZW_decode();

    return output_size;
}
