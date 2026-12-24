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
 *
 * MIDI & MIDI-like file player - Last Update: 10/15/2005
 *                  by Phil Hassey - www.imitationpickles.org
 *                                   philhassey@hotmail.com
 *
 * Can play the following
 *      .LAA - a raw save of a Lucas Arts Adlib music
 *             or
 *             a raw save of a LucasFilm Adlib music
 *      .MID - a "midi" save of a Lucas Arts Adlib music
 *           - or general MIDI files
 *      .CMF - Creative Music Format
 *      .SCI - the sierra "midi" format.
 *             Files must be in the form
 *             xxxNAME.sci
 *             So that the loader can load the right patch file:
 *             xxxPATCH.003  (patch.003 must be saved from the
 *                            sierra resource from each game.)
 *
 * 6/2/2000:  v1.0 released by phil hassey
 *      Status:  LAA is almost perfect
 *                      - some volumes are a bit off (instrument too quiet)
 *               MID is fine (who wants to listen to MIDI vid adlib anyway)
 *               CMF is okay (still needs the adlib rhythm mode implemented
 *                            for real)
 * 6/6/2000:
 *      Status:  SCI:  there are two SCI formats, original and advanced.
 *                    original:  (Found in SCI/EGA Sierra Adventures)
 *                               played almost perfectly, I believe
 *                               there is one mistake in the instrument
 *                               loader that causes some sounds to
 *                               not be quite right.  Most sounds are fine.
 *                    advanced:  (Found in SCI/VGA Sierra Adventures)
 *                               These are multi-track files.  (Thus the
 *                               player had to be modified to work with
 *                               them.)  This works fine.
 *                               There are also multiple tunes in each file.
 *                               I think some of them are supposed to be
 *                               played at the same time, but I'm not sure
 *                               when.
 * 8/16/2000:
 *      Status:  LAA: now EGA and VGA lucas games work pretty well
 *
 * 10/15/2005: Changes by Simon Peter
 *	Added rhythm mode support for CMF format.
 *
 * 09/13/2008: Changes by Adam Nielsen (malvineous@shikadi.net)
 *      Fixed a couple of CMF rhythm mode bugs
 *      Disabled note velocity for CMF files
 *      Added support for nonstandard CMF AM+VIB controller (for VGFM CMFs)
 *
 * Other acknowledgements:
 *  Allegro - for the midi instruments and the midi volume table
 *  SCUMM Revisited - for getting the .LAA / .MIDs out of those
 *                    LucasArts files.
 *  FreeSCI - for some information on the sci music files
 *  SD - the SCI Decoder (to get all .sci out of the Sierra files)
 */

#include "strnlen.h"
#include <stdlib.h>
#include <stdio.h>
#include <math.h>
#include <cstring>
#include <algorithm>
#include "mid.h"
#include "mididata.h"
#include "load_helper.h"

/*#define TESTING*/
#ifdef TESTING
#define midiprintf printf
#else
void CmidPlayer::midiprintf(const char *format, ...)
    {
    }
#endif

#include <stdint.h> // for uintxx_t

#define LUCAS_STYLE   1
#define CMF_STYLE     2
#define MIDI_STYLE    4
#define SIERRA_STYLE  8

// AdLib melodic and rhythm mode defines
#define ADLIB_MELODIC	0
#define ADLIB_RHYTHM	1

// File types
#define FILE_LUCAS      1
#define FILE_MIDI       2
#define FILE_CMF        3
#define FILE_SIERRA     4
#define FILE_ADVSIERRA  5
#define FILE_OLDLUCAS   6

// AdLib standard operator table
const unsigned char CmidPlayer::adlib_opadd[] = {0x00  ,0x01 ,0x02  ,0x08  ,0x09  ,0x0A  ,0x10 ,0x11  ,0x12};

// map CMF drum channels 12 - 15 to corresponding AdLib drum operators
// bass drum (channel 11) not mapped, cause it's handled like a normal instrument
const int CmidPlayer::map_chan[] = { 0x14, 0x12, 0x15, 0x11 };

// One octave with four steps per semitone (from ScummVM adlib.cpp)
static const int adlib_freq_48[48] = {
    0x157, 0x15c, 0x161, 0x166, 0x16b, 0x171, 0x176, 0x17b,
    0x181, 0x186, 0x18c, 0x192, 0x198, 0x19e, 0x1a4, 0x1aa,
    0x1b0, 0x1b6, 0x1bd, 0x1c3, 0x1ca, 0x1d0, 0x1d7, 0x1de,
    0x1e5, 0x1ec, 0x1f3, 0x1fa, 0x202, 0x209, 0x211, 0x218,
    0x220, 0x228, 0x230, 0x238, 0x241, 0x249, 0x252, 0x25a,
    0x263, 0x26c, 0x275, 0x27e, 0x287, 0x290, 0x29a, 0x2a4
};

// Map CMF drum channels 11 - 15 to corresponding AdLib drum channels
const int CmidPlayer::percussion_map[] = { 6, 7, 8, 8, 7 };

// Sierra SCI1 velocity lookup tables (from ScummVM)
static const unsigned char sierra_vel_map1[64] = {
	0x00, 0x0c, 0x0d, 0x0e, 0x0f, 0x11, 0x12, 0x13,
	0x14, 0x16, 0x17, 0x18, 0x1a, 0x1b, 0x1c, 0x1d,
	0x1f, 0x20, 0x21, 0x22, 0x23, 0x24, 0x25, 0x26,
	0x27, 0x28, 0x29, 0x2a, 0x2b, 0x2d, 0x2d, 0x2e,
	0x2f, 0x30, 0x31, 0x32, 0x32, 0x33, 0x34, 0x34,
	0x35, 0x36, 0x36, 0x37, 0x38, 0x38, 0x39, 0x3a,
	0x3b, 0x3b, 0x3b, 0x3c, 0x3c, 0x3c, 0x3d, 0x3d,
	0x3d, 0x3e, 0x3e, 0x3e, 0x3e, 0x3f, 0x3f, 0x3f
};
static const unsigned char sierra_vel_map2[64] = {
	0x00, 0x14, 0x15, 0x16, 0x17, 0x18, 0x19, 0x1a,
	0x1b, 0x1c, 0x1d, 0x1e, 0x1f, 0x20, 0x21, 0x21,
	0x22, 0x23, 0x24, 0x25, 0x26, 0x27, 0x28, 0x29,
	0x2a, 0x2b, 0x2c, 0x2d, 0x2e, 0x2f, 0x2f, 0x30,
	0x31, 0x32, 0x32, 0x33, 0x34, 0x34, 0x35, 0x36,
	0x36, 0x37, 0x38, 0x38, 0x39, 0x39, 0x3a, 0x3a,
	0x3b, 0x3b, 0x3b, 0x3c, 0x3c, 0x3c, 0x3d, 0x3d,
	0x3d, 0x3e, 0x3e, 0x3e, 0x3e, 0x3f, 0x3f, 0x3f
};

CPlayer *CmidPlayer::factory(Copl *newopl)
{
  return new CmidPlayer(newopl);
}

CmidPlayer::CmidPlayer(Copl *newopl)
  : CPlayer(newopl), author(&emptystr), title(&emptystr), remarks(&emptystr),
    emptystr('\0'), flen(0), data(0)
{
}

unsigned char CmidPlayer::datalook(unsigned long pos)
{
    if (pos >= flen) return(0);
    return(data[pos]);
}

void CmidPlayer::readString(char *dst, unsigned long num)
{
	unsigned long i;

    for (i=0; i<num; i++)
        {
        dst[i]=(char)datalook(pos); pos++;
        }
}

unsigned long CmidPlayer::getnexti(unsigned long num)
{
	unsigned long v=0;
	unsigned long i;

    for (i=0; i<num; i++)
        {
        v+=(datalook(pos)<<(8*i)); pos++;
        }
    return(v);
}

unsigned long CmidPlayer::getnext(unsigned long num)
{
	unsigned long v=0;
	unsigned long i;

    for (i=0; i<num; i++)
        {
        v<<=8;
        v+=datalook(pos); pos++;
        }
    return(v);
}

unsigned long CmidPlayer::getval()
{
	unsigned long b, v = 0;

	do {
		b = getnext(1);
		v = (v << 7) + (b & 0x7f);
	} while (b & 0x80);
	return v & 0x0fffffff; // limit value to allowed range
}

bool CmidPlayer::load_sierra_ins(const std::string &fname, const CFileProvider &fp)
{
    long i, j, l;
    unsigned char ins[28];
    binistream *f;

    size_t sep = fname.find_last_of("/\\");
    size_t base_start = (sep == std::string::npos) ? 0 : sep + 1;
    std::string dir = fname.substr(0, base_start);
    std::string prefix = fname.substr(base_start, 3);
    std::string name = prefix + "patch.003";

    f = fp.open(dir + name);
#if !defined(DOS) && !defined(WIN32)
    if (!f) {
        // for case-sensitive file systems
        std::transform(name.begin(), name.end(), name.begin(), ::toupper);
        f = fp.open(dir + name);
    }
#endif

    if (!f) return false;

    unsigned long fsize = fp.filesize(f);
    // Standalone extracted xxxPATCH.003 files have a 2-byte SCI resource header (0x89 0x00)
    if (fsize == 1346 || fsize == 2692 || fsize == 5384) {
        f->ignore(2);
        fsize -= 2;
    }

    has_rhythm_map = false;
    memset(rhythm_key_map, 0, sizeof(rhythm_key_map));

    int num_patches = 96;
    bool has_bank_sep = (fsize == 2690);
    if (fsize == 1344)
        num_patches = 48;
    else if (fsize == 5382)
        num_patches = 190;

    stins = 0;
    for (l = 0; l < num_patches; l++) {
        midiprintf("\n%2ld: ", l);
        for (j = 0; j < 28; j++)
            ins[j] = f->readInt(1);

        // Mask individual fields to match ScummVM's MidiDriver_AdLib::loadInstrument()
        myinsbank[l][0] =
            ((ins[9] ? 1 : 0) << 7) | ((ins[10] ? 1 : 0) << 6) |
            ((ins[5] ? 1 : 0) << 5) | ((ins[11] ? 1 : 0) << 4) |
            (ins[1] & 0x0f);
        myinsbank[l][1] =
            ((ins[22] ? 1 : 0) << 7) | ((ins[23] ? 1 : 0) << 6) |
            ((ins[18] ? 1 : 0) << 5) | ((ins[24] ? 1 : 0) << 4) |
            (ins[14] & 0x0f);

        myinsbank[l][2]=((ins[0] & 0x03) << 6) | (ins[8] & 0x3f);
        myinsbank[l][3]=((ins[13] & 0x03) << 6) | (ins[21] & 0x3f);

        myinsbank[l][4]=((ins[3] & 0x0f) << 4) | (ins[6] & 0x0f);
        myinsbank[l][5]=((ins[16] & 0x0f) << 4) | (ins[19] & 0x0f);
        myinsbank[l][6]=((ins[4] & 0x0f) << 4) | (ins[7] & 0x0f);
        myinsbank[l][7]=((ins[17] & 0x0f) << 4) | (ins[20] & 0x0f);

        myinsbank[l][8]=ins[26] & 0x03;
        myinsbank[l][9]=ins[27] & 0x03;

        myinsbank[l][10] = ((ins[2] << 1)) + (1 - (ins[12] & 1));

        for (j = 0; j < 11; j++)
            midiprintf("%02X ", myinsbank[l][j]);
        stins++;

        // Only 2690-byte banks have a 2-byte separator between bank 0 (0..47) and bank 1 (48..95)
        if (l == 47 && has_bank_sep)
            f->ignore(2);
    }

    if (fsize == 5382) {
        for (i = 0; i < 62; i++)
            rhythm_key_map[i] = f->readInt(1);
        has_rhythm_map = true;
    }

    fp.close(f);
    memcpy(smyinsbank, myinsbank, sizeof(myinsbank));
    return true;
}

void CmidPlayer::sierra_next_section()
{
    int i,j;

    for (i=0; i<16; i++)
        track[i].on=0;

    midiprintf("\n\nnext adv sierra section:\n");

    pos=sierra_pos;
    i=0;j=0;
    while (i!=0xff)
       {
       getnext(1);
       curtrack=j; j++;
       if (curtrack >= 16)
         break;
       track[curtrack].on=1;
	   track[curtrack].spos = getnext(1);
	   track[curtrack].spos += (getnext(1) << 8) + 4;	//4 best usually +3? not 0,1,2 or 5
//       track[curtrack].spos=getnext(1)+(getnext(1)<<8)+4;		// dynamite!: doesn't optimize correctly!!
       track[curtrack].tend=flen; //0xFC will kill it
       track[curtrack].orig_tend=flen;
       track[curtrack].iwait=0;
       track[curtrack].pv=0;
       midiprintf ("track %u starts at %lx\n",curtrack,track[curtrack].spos);

       getnext(2);
       i=getnext(1);
       }
    getnext(2);
    deltas=0x20;
    sierra_pos=pos;
    //getch();

    fwait=0;
    doing=1;
}

bool CmidPlayer::sierra_load_adlib_track()
{
    int i;
    for (i = 0; i < 16; i++)
        track[i].on = 0;

    unsigned long scan_pos = 2;
    if (datalook(2) == 0xf0) {
        // Advance past 0x84 0x00 0xF0 and the 0xFF-terminated SCI1 priority/channel table
        scan_pos = 3;
        while (scan_pos < flen && datalook(scan_pos) != 0xff)
            scan_pos++;
        if (scan_pos >= flen)
            return false;
        scan_pos++; // Consume 0xFF terminator of the priority table; device blocks start here
    }

    unsigned long adlib_block_pos = 0;
    unsigned long fallback_block_pos = 0;

    while (scan_pos < flen) {
        unsigned char dev_id = datalook(scan_pos++);
        if (dev_id == 0xff)
            break; // End of device table

        // Check whether this SCI1.1 device block has a 0-, 1-, or 2-byte sub-header before 6-byte track entries
        unsigned long block_start = scan_pos;
        unsigned long block_end   = flen;
        for (int pad = 0; pad <= 2; pad++) {
            unsigned long p = scan_pos + pad;
            while (p < flen && datalook(p) != 0xff)
                p += 6;
            if (p < flen && datalook(p) == 0xff) {
                block_start = scan_pos + pad;
                block_end   = p;
                break;
            }
        }

        if (dev_id == 0x00 || dev_id == 0x04) {
            adlib_block_pos = block_start;    // AdLib / OPL2 device block (0x00 SCI1/1.1, 0x04 early SCI1)
        } else if (fallback_block_pos == 0) {
            fallback_block_pos = block_start; // First-device fallback when no explicit AdLib block exists
        }

        scan_pos = (block_end < flen) ? (block_end + 1) : flen;
    }

    unsigned long chosen_pos = adlib_block_pos ? adlib_block_pos : fallback_block_pos;
    if (chosen_pos == 0)
        return false;

    pos = chosen_pos;
    curtrack = 0;

    while (pos < flen && datalook(pos) != 0xff) {
        unsigned char chan_info = getnext(1);
        unsigned char flags     = getnext(1);
        unsigned long trk_off   = getnexti(2); // Little-endian offset
        unsigned long trk_len   = getnexti(2); // Little-endian length

        // Skip digital PCM sample pseudo-tracks (0xFE) and SCI1 ghost tracks (flags & 0x02)
        if (chan_info == 0xfe || (flags & 0x02) || curtrack >= 16)
            continue;

        // Skip duplicate track offsets within the same device block (e.g. SQ5_4800 0x03CE)
        unsigned long new_spos = trk_off + 4;
        bool dup_track = false;
        for (i = 0; i < (int)curtrack; i++) {
            if (track[i].spos == new_spos) {
                dup_track = true;
                break;
            }
        }
        if (dup_track)
            continue;

        track[curtrack].on    = 1;
        track[curtrack].spos  = new_spos; // +2 for 0x84 0x00 header, +2 for track header
        track[curtrack].tend  = trk_off + 2 + trk_len;
        if (track[curtrack].tend > flen)
            track[curtrack].tend = flen;
        track[curtrack].orig_tend = track[curtrack].tend;
        track[curtrack].iwait = 0;
        track[curtrack].pv    = 0;
        track[curtrack].chan  = chan_info & 0x0f;
        track[curtrack].inum  = 0;
        memcpy(track[curtrack].ins, myinsbank[0], 11);
        track[curtrack].prio  = flags;
        // Only percussion (Ch 9) uses byte 1 of the 2-byte SCI1 track header as an initial voice quota
        track[curtrack].max_voices = (track[curtrack].chan == 9) ? (datalook(trk_off + 3) & 0x0f) : 0;
        if (track[curtrack].max_voices > 0)
            ch[track[curtrack].chan].max_voices = track[curtrack].max_voices;

        midiprintf("AdLib track %u (ch %u, flags 0x%02x): spos=0x%lx, tend=0x%lx\n",
                   curtrack, chan_info & 0x0f, flags, track[curtrack].spos, track[curtrack].tend);
        curtrack++;
    }

    deltas = 0x20;
    msqtr  = 533333; // 60 Hz Sierra SCI timer (32 ticks/quarter * 16666.67 us/tick)
    fwait  = 0;
    doing  = 1;
    return (curtrack > 0);
}

bool CmidPlayer::load(const std::string &filename, const CFileProvider &fp)
{
    binistream *f = fp.open(filename); if(!f) return false;
    int good;
    unsigned char s[6];
    // Old LucasArts AD size check is handled by laa.cpp.
#if 0
    uint32_t size;
#endif

    f->readString((char *)s, 6);
#if 0
    size = u32_unaligned(s); // size of FILE_OLDLUCAS
#endif
    good=0;
    subsongs=0;
    switch(s[0])
        {
        case 'A':
            // LucasArts ADL dumps are handled by laa.cpp.
#if 0
            if (s[1]=='D' && s[2]=='L') good=FILE_LUCAS;
#endif
            break;
        case 'M':
            if (s[1]=='T' && s[2]=='h' && s[3]=='d')
            {
                /* "MThd"              header-chunk
                 * 0x00 0x00 0x00 0x06 header size
                 * 0x00 0x0n           midi file type: 0=single-track format, 1=multiple-track format, 2=multiple-song format
                 * 0xnn 0xnn           number of tracks
                 * 0xnn 0xnn           tempo
                 */
                f->seek(-2, binio::Add); // we have already read 6 bytes from the start
                f->setFlag(binio::BigEndian, true);
                if (f->readInt(4) != 6)
                    break;
                midi_type=f->readInt(2);
                if (midi_type > 2 || f->readInt(2) < 1)
                    break;
                good=FILE_MIDI;
                midiprintf ("General MIDI type: %d\n", midi_type);
            }
            break;
        case 'C':
            // CMF files are handled by cmf.cpp.
#if 0
            if (s[1]=='T' && s[2]=='M' && s[3]=='F') good=FILE_CMF;
#endif
            break;
        case 0x84:
	  if (s[1]==0x00 && load_sierra_ins(filename, fp)) {
	    if (s[2]==0xf0)
	      good=FILE_ADVSIERRA;
	    else {
	      // Check for SCI1.1 resources without a 0xF0 priority table (e.g. SQ5_0029: 0x84 0x00 0x00 <subhdr> <6-byte tracks...> 0xFF)
	      unsigned long fsize = fp.filesize(f);
	      unsigned char hdr[64];
	      unsigned long nread = fsize < sizeof(hdr) ? fsize : sizeof(hdr);
	      f->seek(0);
	      f->readString((char *)hdr, nread);
	      bool is_sci1 = false;
	      if (s[2] != 0xff) {
	        for (int pad = 0; pad <= 2 && !is_sci1; pad++) {
	          unsigned long p = 3 + pad;
	          while (p < nread && hdr[p] != 0xff)
	            p += 6;
	          if (p > (unsigned long)(3 + pad) && p < nread && hdr[p] == 0xff)
	            is_sci1 = true;
	        }
	      }
	      good = is_sci1 ? FILE_ADVSIERRA : FILE_SIERRA;
	    }
	  }
	  break;
        default:
            // Old LucasArts AD dumps are handled by laa.cpp.
#if 0
            if (size == fp.filesize(f) && s[4]=='A' && s[5]=='D') good=FILE_OLDLUCAS;
#endif
            break;
        }

    if (good!=0)
		subsongs=1;
    else {
      fp.close(f);
      return false;
    }

    type=good;
    f->seek(0);
    flen = fp.filesize(f);
    data = new unsigned char [flen];
    f->readString((char *)data, flen);

    fp.close(f);
    rewind(0);
    return true;
}

void CmidPlayer::midi_write_adlib(unsigned int r, unsigned char v)
{
  opl->write(r,v);
  adlib_data[r]=v;
}

void CmidPlayer::midi_fm_instrument(int voice, unsigned char *inst)
{
    midi_write_adlib(0x20+adlib_opadd[voice],inst[0]);
    midi_write_adlib(0x23+adlib_opadd[voice],inst[1]);
    // Write feedback/algorithm (0xC0) before totalLevel (0x40/0x43) so hardware OPL wrappers
    // (e.g. CRealopl::setquiet) know the new AM/FM mode when scaling operator attenuation.
    midi_write_adlib(0xc0+voice,inst[10]);

    if (adlib_style & LUCAS_STYLE) {
        midi_write_adlib(0x43+adlib_opadd[voice],0x3f);
        if ((inst[10] & 1)==0)
            midi_write_adlib(0x40+adlib_opadd[voice],inst[2]);
        else
            midi_write_adlib(0x40+adlib_opadd[voice],0x3f);

    } else if ((adlib_style & SIERRA_STYLE) || (adlib_style & CMF_STYLE)) {
        midi_write_adlib(0x40+adlib_opadd[voice],inst[2]);
        midi_write_adlib(0x43+adlib_opadd[voice],inst[3]);

    } else {
        midi_write_adlib(0x40+adlib_opadd[voice],inst[2]);
        if ((inst[10] & 1)==0)
            midi_write_adlib(0x43+adlib_opadd[voice],inst[3]);
        else
            midi_write_adlib(0x43+adlib_opadd[voice],0);
    }

    midi_write_adlib(0x60+adlib_opadd[voice],inst[4]);
    midi_write_adlib(0x63+adlib_opadd[voice],inst[5]);
    midi_write_adlib(0x80+adlib_opadd[voice],inst[6]);
    midi_write_adlib(0x83+adlib_opadd[voice],inst[7]);
    midi_write_adlib(0xe0+adlib_opadd[voice],inst[8]);
    midi_write_adlib(0xe3+adlib_opadd[voice],inst[9]);
}

void CmidPlayer::midi_fm_percussion(int ch, unsigned char *inst)
{
  int	opadd = map_chan[ch - 12];

  midi_write_adlib(0x20 + opadd, inst[0]);
  midi_write_adlib(0x40 + opadd, inst[2]);
  midi_write_adlib(0x60 + opadd, inst[4]);
  midi_write_adlib(0x80 + opadd, inst[6]);
  midi_write_adlib(0xe0 + opadd, inst[8]);
  if (opadd < 0x13) // only output this for the modulator, not the carrier, as it affects the entire channel
      midi_write_adlib(0xc0 + percussion_map[ch - 11], inst[10]);
}

void CmidPlayer::midi_fm_volume(int voice, int volume)
{
    int vol = volume >> 2; // 0..63
    int op_off = adlib_opadd[voice];
    bool is_additive = (adlib_data[0xc0 + voice] & 1) == 1;

    if (adlib_style & SIERRA_STYLE) {
        int chan = chp[voice][0];
        if (chan < 0 || chan >= 16)
            return;

        int inum = (voice_inum[voice] >= 0 && voice_inum[voice] < 190) ? voice_inum[voice] : ch[chan].inum;
        unsigned char *ins = myinsbank[inum];

        // Carrier attenuation relative to patch base totalLevel (inst[3])
        int car_base = ins[3] & 0x3f;
        int car_ksl  = ins[3] & 0xc0;
        int car_vol;
        if (type == FILE_SIERRA && ch[chan].enable_vel) {
            // ScummVM SCI0 with CC 0x4E enabled: note velocity sets level directly up to patch ceiling
            int max_vol = 63 - car_base;
            car_vol = (vol < max_vol) ? vol : max_vol;
        } else {
            car_vol = (vol * (63 - car_base) + 31) / 63;
        }
        midi_write_adlib(0x43 + op_off, (unsigned char)((63 - car_vol) | car_ksl));

        // Modulator attenuation: scale only in additive (AM) mode
        if (is_additive) {
            int mod_base = ins[2] & 0x3f;
            int mod_ksl  = ins[2] & 0xc0;
            int mod_vol  = (vol * (63 - mod_base) + 31) / 63;
            midi_write_adlib(0x40 + op_off, (unsigned char)((63 - mod_vol) | mod_ksl));
        }
    } else {
        // Unified non-Sierra path (resolves GCC -Wduplicated-branches warning)
        if (is_additive) {
            midi_write_adlib(0x40 + op_off, (unsigned char)((63 - vol) |
                (adlib_data[0x40 + op_off] & 0xc0)));
        }
        midi_write_adlib(0x43 + op_off, (unsigned char)((63 - vol) |
            (adlib_data[0x43 + op_off] & 0xc0)));
    }
}

int CmidPlayer::calc_note_volume(int c, int vel)
{
    int nv;
    if (adlib_style & SIERRA_STYLE) {
        int c_vol = ch[c].vol >> 1; // 0..63
        int n_vel = vel >> 1;       // 0..63
        if (type == FILE_ADVSIERRA) {
            int v_idx = ((c_vol + 1) * (sierra_vel_map1[n_vel] + 1) / 64) - 1;
            if (v_idx < 0) v_idx = 0;
            nv = (sierra_vel_map2[v_idx] * 255) / 63;
        } else {
            // SCI0 (matches ScummVM calcVelocity): when CC 0x4E is enabled, note velocity
            // sets the level directly (channel volume CC 0x07 does not stack multiplicatively).
            if (ch[c].enable_vel) {
                nv = (n_vel * 255) / 63;
            } else {
                // ScummVM SCI0: fixed patch volume when CC 0x4E is off (CC 0x07 is not used in SCI0)
                nv = 255;
            }
        }
    } else if (adlib_style & MIDI_STYLE) {
        nv = (ch[c].vol * vel) / 128;
        if ((adlib_style & LUCAS_STYLE) != 0) nv *= 2;
        if (nv > 127) nv = 127;
        nv = my_midi_fm_vol_table[nv];
        if ((adlib_style & LUCAS_STYLE) != 0)
            nv = (int)((float)sqrt((float)nv) * 11);
        nv *= 2;
    } else if (adlib_style & CMF_STYLE) {
        nv = 254;
    } else {
        nv = vel * 2;
    }
    return nv;
}

void CmidPlayer::midi_fm_playnote(int voice, int note, int volume)
{
    if (note < 0) return;

    int chan = chp[voice][0];
    int index = note << 2;

    if (chan >= 0 && chan < 16) {
        int pw = ch[chan].pitchwheel;
        int delta = (pw >= 0x2000) ? (pw - 0x2000) : (0x2000 - pw);
        // Scale pitch bend by channel RPN 0 pitch_range
        // (8 semitones = 32 quarter-tones in Sierra SCI)
        int range_qtones = ch[chan].pitch_range * 4;
        delta = (delta * range_qtones + 0x1000) / 0x2000;
        index += (pw >= 0x2000) ? delta : -delta;
    }

    if (index > 0x1fc) index = 0x1fc;
    if (index < 0)     index = 0;

    int freq = adlib_freq_48[index % 48];
    int oct = index / 48;
    if (oct > 0) --oct;
    if (oct > 7) oct = 7;

    midi_fm_volume(voice, volume);
    midi_write_adlib(0xa0 + voice, (unsigned char)(freq & 0xff));

    int key_bit = (adlib_mode == ADLIB_MELODIC || voice < 6) ? (1 << 5) : 0;
    int c = ((freq & 0x300) >> 8) + ((oct & 7) << 2) + key_bit;
    midi_write_adlib(0xb0 + voice, (unsigned char)c);
}

void CmidPlayer::midi_fm_endnote(int voice)
{
    //midi_fm_volume(voice,0);
    //midi_write_adlib(0xb0+voice,0);

    if (adlib_data[0xb0+voice] & 0x20)
        midi_write_adlib(0xb0+voice,(unsigned char)(adlib_data[0xb0+voice]&(255-32)));
}

void CmidPlayer::midi_fm_reset()
{
    int i;

    opl->init();

    for (i=0; i<256; i++)
        midi_write_adlib(i,0);

    midi_write_adlib(0x01, 0x20);
    midi_write_adlib(0xBD,0xc0);
}

bool CmidPlayer::update()
{
    long w,v,note,vel,ctrl,nv,x,l,lnum;
    int i=0,j,c;
    int on,onl,numchan;
    int ret;
    bool looped=false;

    if (doing == 1)
        {
        // just get the first wait and ignore it :>
        for (curtrack=0; curtrack<16; curtrack++)
            if (track[curtrack].on)
                {
                pos=track[curtrack].pos;
                if (type == FILE_SIERRA || type == FILE_ADVSIERRA) {
                    // Sierra SCI0 and SCI1/1.1 encode delta-times as 0xF8 (+240 ticks) repeats + 1 byte
                    unsigned long dw = 0, b;
                    while ((b = getnext(1)) == 0xf8)
                        dw += 240;
                    track[curtrack].iwait+=dw + b;
                } else {
                    track[curtrack].iwait+=getval();
                }
                track[curtrack].pos=pos;
                }
        doing=0;
        }

    iwait=0;
    ret=1;

    while (iwait==0 && ret==1)
        {
        for (curtrack=0; curtrack<16; curtrack++)
        if (track[curtrack].on && track[curtrack].iwait==0 &&
            track[curtrack].pos < track[curtrack].tend)
        {
        pos=track[curtrack].pos;

		v=getnext(1);

        //  This is to do implied MIDI events.
        if (v<0x80) {v=track[curtrack].pv; pos--;}
        track[curtrack].pv=(unsigned char)v;

		c=v&0x0f;
        midiprintf ("[%2lX]",v);
        switch(v&0xf0)
            {
			case 0x80: /*note off*/
				note=getnext(1); vel=getnext(1);
                for (i=0; i<9; i++)
                    if (chp[i][0]==c && chp[i][1]==note)
                        {
                        if (ch[c].sustain) {
                            voice_held[i] = true;
                        } else {
                            midi_fm_endnote(i);
                            chp[i][0]=-1;
                            voice_held[i]=false;
                        }
                        }
                break;
            case 0x90: /*note on*/
              //  doing=0;
                note=getnext(1); vel=getnext(1);

		if(adlib_mode == ADLIB_RHYTHM)
		  numchan = 6;
		else
		  numchan = 9;

                if (vel != 0)
                {
                if (ch[c].on!=0)
                {
		  for (i=0; i<18; i++)
                    chp[i][2]++;

		  if(c < 11 || adlib_mode == ADLIB_MELODIC) {
		    j=0;
		    on=-1;onl=0;
		    // Enforce Sierra CC 0x4B per-channel voice limit if set
		    int max_v = (type == FILE_ADVSIERRA) ? track[curtrack].max_voices : ch[c].max_voices;
		    if ((adlib_style & SIERRA_STYLE) && max_v > 0) {
		      int active_cnt = 0;
		      int oldest_held = -1, oldest_held_age = -1;
		      int oldest_ch = -1, oldest_ch_age = -1;
		      for (i = 0; i < numchan; i++) {
		        if (chp[i][0] == c && (type != FILE_ADVSIERRA || c == 9 || voice_track[i] == (int)curtrack)) {
		          active_cnt++;
		          if (voice_held[i] && chp[i][2] > oldest_held_age) {
		            oldest_held_age = chp[i][2];
		            oldest_held = i;
		          }
		          if (chp[i][2] > oldest_ch_age) {
		            oldest_ch_age = chp[i][2];
		            oldest_ch = i;
		          }
		        }
		      }
		      if (active_cnt >= max_v) {
		        on = (oldest_held != -1) ? oldest_held : oldest_ch;
		      }
		    }

		    if (on == -1) {
		      // Prefer a free voice already associated with this MIDI channel
		      // (avoids reloading patch & preserves other channels' release tails)
		      for (i=0; i<numchan; i++)
		        if (chp[i][0]==-1 && voice_last_chan[i]==c && chp[i][2]>onl)
			  { onl=chp[i][2]; on=i; j=1; }
		    }

		    if (on == -1) {
		      onl = 0;
		      for (i=0; i<numchan; i++)
		        if (chp[i][0]==-1 && chp[i][2]>onl)
			  { onl=chp[i][2]; on=i; j=1; }
		    }

		    // Prefer stealing a sustain-held voice before an actively keyed-on voice
		    if (on == -1) {
		      onl = 0;
		      for (i=0; i<numchan; i++)
		        if (voice_held[i] && chp[i][2]>onl)
		          { onl=chp[i][2]; on=i; }
		    }

		    if (on==-1)
		      {
			int cur_prio = (type == FILE_ADVSIERRA) ? track[curtrack].prio : 0;
			onl=0;
			for (i=0; i<numchan; i++)
			  if ((type != FILE_ADVSIERRA || voice_prio[i] <= cur_prio) && chp[i][2]>onl)
			    { onl=chp[i][2]; on=i; }
			// If all active voices have higher priority than this note, steal the lowest-priority voice
			if (on == -1) {
			  int lowest_prio = 999;
			  for (i = 0; i < numchan; i++) {
			    if (voice_prio[i] < lowest_prio || (voice_prio[i] == lowest_prio && chp[i][2] > onl)) {
			      lowest_prio = voice_prio[i];
			      onl = chp[i][2];
			      on = i;
			    }
			  }
			}
		      }

		    if (j==0)
		      midi_fm_endnote(on);
		  } else
		    on = percussion_map[c - 11];

                  int cur_inum = (type == FILE_ADVSIERRA) ? track[curtrack].inum : ch[c].inum;
                  if (cur_inum>=0 && cur_inum<128) {
                    int active_inum = cur_inum;
                    unsigned char *active_ins = (type == FILE_ADVSIERRA) ? track[curtrack].ins : ch[c].ins;
                    int play_note = note + ch[c].nshift;

                    if (type == FILE_ADVSIERRA && c == 9 && has_rhythm_map) {
                      int clamped = (note < 27) ? 27 : ((note > 88) ? 88 : note);
                      active_inum = clamped + 101; // Patches 128..189
                      active_ins = myinsbank[active_inum];
                      play_note = rhythm_key_map[clamped - 27];
                    }

                    // 11 == bass drum, handled like a normal instrument, on == channel 6 thanks to percussion_map[] above
                    if (adlib_mode == ADLIB_MELODIC || c < 12)
                    {
                      midi_fm_instrument(on, active_ins);
                    } else
 		      midi_fm_percussion(c,active_ins);

                    chp[on][0]=c;
                    chp[on][1]=note;
                    chp[on][2]=0;
                    voice_held[on]=false;
                    voice_last_chan[on]=c;
                    voice_inum[on]=active_inum;
                    voice_track[on]=curtrack;
                    voice_prio[on]=(type == FILE_ADVSIERRA) ? track[curtrack].prio : 0;
                    voice_note[on]=play_note;
                    voice_vel[on]=vel;

                    nv=calc_note_volume(c,vel);
                    midi_fm_playnote(on,voice_note[on],nv);

		    if(adlib_mode == ADLIB_RHYTHM && c >= 11) {
		      // Still need to turn off the perc instrument before playing it again,
		      // as not all songs send a noteoff.
		      midi_write_adlib(0xbd, adlib_data[0xbd] & ~(0x10 >> (c - 11)));
		      // Play the perc instrument
		      midi_write_adlib(0xbd, adlib_data[0xbd] | (0x10 >> (c - 11)));
		    }

                  }
                }
                else
                midiprintf ("off");
                } else { // vel == 0: Note Off
		        if (adlib_mode == ADLIB_RHYTHM && c >= 11) {
		            // Turn off the percussion instrument
		            midi_write_adlib(0xbd, adlib_data[0xbd] & ~(0x10 >> (c - 11)));
                            //midi_fm_endnote(percussion_map[c]);
                            chp[percussion_map[c - 11]][0]=-1;
                        } else {
                            for (i=0; i<9; i++) {
                                if (chp[i][0]==c && chp[i][1]==note) {
                                    if (ch[c].sustain) {
                                        voice_held[i] = true;
                                    } else {
                                        // midi_fm_volume(i,0);  // really end the note
                                        midi_fm_endnote(i);
                                        chp[i][0]=-1;
                                        voice_held[i]=false;
                                    }
                                }
                            }
                        }
                }
                midiprintf(" [%d:%d:%ld:%ld]\n",c,ch[c].inum,note,vel);
                break;
            case 0xa0: /*key after touch */
                note=getnext(1); vel=getnext(1);
                /*  //this might all be good
                for (i=0; i<9; i++)
                    if (chp[i][0]==c & chp[i][1]==note)
                        
midi_fm_playnote(i,note+cnote[c],my_midi_fm_vol_table[(cvols[c]*vel)/128]*2);
                */
                break;
            case 0xb0: /*control change .. pitch bend? */
                ctrl=getnext(1); vel=getnext(1);

                switch(ctrl)
                    {
                    case 0x07:
                        ch[c].vol=vel;
                        for (i = 0; i < 9; i++) {
                            if (chp[i][0] == c && (adlib_data[0xb0 + i] & 0x20)) {
                                midi_fm_volume(i, calc_note_volume(c, voice_vel[i]));
                            }
                        }
                        break;
                    case 0x06: /* Data Entry MSB (RPN 0 = Pitch Bend Sensitivity) */
                        if (ch[c].rpn_msb == 0 && ch[c].rpn_lsb == 0 && vel > 0) {
                            ch[c].pitch_range = vel;
                        }
                        break;
                    case 0x40: /* Hold Pedal (Sustain) */
                        ch[c].sustain = (vel >= 64);
                        if (!ch[c].sustain) {
                            for (i = 0; i < 9; i++) {
                                if (chp[i][0] == c && voice_held[i]) {
                                    midi_fm_endnote(i);
                                    chp[i][0] = -1;
                                    voice_held[i] = false;
                                }
                            }
                        }
                        break;
                    case 0x4b: /* Sierra SCI voice mapping / quota */
                        ch[c].max_voices = vel;
                        if (type == FILE_ADVSIERRA)
                            track[curtrack].max_voices = vel;
                        break;
                    case 0x4e: /* Sierra SCI0 velocity enable */
                        ch[c].enable_vel=!!vel;
                        break;
                    case 0x64: /* RPN LSB */
                        ch[c].rpn_lsb = vel;
                        break;
                    case 0x65: /* RPN MSB */
                        ch[c].rpn_msb = vel;
                        break;
                    case 0x63:
                        if (adlib_style & CMF_STYLE) {
                            // Custom extension to allow CMF files to switch the
                            // AM+VIB depth on and off (officially this is on,
                            // and there's no way to switch it off.)  Controller
                            // values:
                            //   0 == AM+VIB off
                            //   1 == VIB on
                            //   2 == AM on
                            //   3 == AM+VIB on
                            midi_write_adlib(0xbd, (adlib_data[0xbd] & ~0xC0) | (vel << 6));
                            midiprintf(" AM+VIB depth change - AM %s, VIB %s\n",
                                (adlib_data[0xbd] & 0x80) ? "on" : "off",
                                (adlib_data[0xbd] & 0x40) ? "on" : "off"
                            );
                        }
                        break;
                    case 0x67:
                        midiprintf("Rhythm mode: %ld\n", vel);
                        if ((adlib_style&CMF_STYLE)!=0) {
			  adlib_mode=vel;
			  if(adlib_mode == ADLIB_RHYTHM)
			    midi_write_adlib(0xbd, adlib_data[0xbd] | (1 << 5));
			  else
			    midi_write_adlib(0xbd, adlib_data[0xbd] & ~(1 << 5));
			}
                        break;
                    }
                break;
            case 0xc0: /*patch change*/
                x = getnext(1);
                if ((type == FILE_SIERRA || type == FILE_ADVSIERRA) && c == 15) {
                    /*or SCI control cue on ch 15*/
                    if (x == 0x7f) {
                        // SCI loop marker: snapshot current stream position, running status,
                        // and remaining wait across all active tracks so multi-track SCI1 songs
                        // (where 0xCF 0x7F lives on a dedicated Ch 15 control track) loop in sync.
                        track[curtrack].pos = pos;
                        for (int t = 0; t < 16; t++) {
                            if (track[t].on) {
                                track[t].loop_pos   = track[t].pos;
                                track[t].loop_pv    = track[t].pv;
                                track[t].loop_iwait = (t == (int)curtrack) ? ~0UL : track[t].iwait;
                            }
                        }
                        midiprintf("SCI loop point set on track %u at 0x%lx\n", curtrack, pos);
                    }
                    // Ignore other 0xCF cue values so ch[15] patch is not corrupted
                    break;
                }
                ch[c].inum = x & 0x7f;
                for (j=0; j<11; j++)
                    ch[c].ins[j]=myinsbank[ch[c].inum][j];
                if (type == FILE_ADVSIERRA) {
                    track[curtrack].inum = ch[c].inum;
                    for (j=0; j<11; j++)
                        track[curtrack].ins[j] = ch[c].ins[j];
                }
                break;
            case 0xd0: /*channel touch*/
                x=getnext(1);
                break;
            case 0xe0: /*pitch wheel*/
                {
                    int lsb = getnext(1) & 0x7f;
                    int msb = getnext(1) & 0x7f;
                    ch[c].pitchwheel = (msb << 7) | lsb;

                    for (i = 0; i < 9; i++) {
                        if (chp[i][0] == c && (adlib_data[0xb0 + i] & 0x20)) {
                            midi_fm_playnote(i, voice_note[i], calc_note_volume(c, voice_vel[i]));
                        }
                    }
                }
                break;
            case 0xf0:
                switch(v)
                    {
                    case 0xf0:
                    case 0xf7: /*sysex*/
		      l=getval();
		      if (datalook(pos+l)==0xf7)
			i=1;
		      midiprintf("{%ld}",l);
		      midiprintf("\n");

                        if (datalook(pos)==0x7d &&
                            datalook(pos+1)==0x10 &&
                            datalook(pos+2)<16)
							{
                            adlib_style=LUCAS_STYLE|MIDI_STYLE;
							for (i=0; i<l; i++)
								{
                                midiprintf ("%x ",datalook(pos+i));
                                if ((i-3)%10 == 0) midiprintf("\n");
								}
                            midiprintf ("\n");
                            getnext(1);
                            getnext(1);
                            c = getnext(1) & 0x0f;
							getnext(1);

                          //  getnext(22); //temp
                            unsigned char tmp;
                            tmp = getnext(1) << 4;
                            ch[c].ins[0] = tmp + getnext(1);
                            tmp = getnext(1) << 4;
                            ch[c].ins[2] = 0xff - ((tmp + getnext(1)) & 0x3f);
                            tmp = getnext(1) << 4;
                            ch[c].ins[4] = 0xff - (tmp + getnext(1));
                            tmp = getnext(1) << 4;
                            ch[c].ins[6] = 0xff-(tmp + getnext(1));
                            tmp = getnext(1) << 4;
                            ch[c].ins[8] = tmp + getnext(1);
                            tmp = getnext(1) << 4;
                            ch[c].ins[1] = tmp + getnext(1);
                            tmp = getnext(1) << 4;
                            ch[c].ins[3] = 0xff - ((tmp + getnext(1)) & 0x3f);
                            tmp = getnext(1) << 4;
                            ch[c].ins[5] = 0xff - (tmp + getnext(1));
                            tmp = getnext(1) << 4;
                            ch[c].ins[7] = 0xff - (tmp + getnext(1));
                            tmp = getnext(1) << 4;
                            ch[c].ins[9] = tmp + getnext(1);

                            i = getnext(1) << 4;
                            ch[c].ins[10] = (i += getnext(1));

                            //if ((i&1)==1) ch[c].ins[10]=1;

                            midiprintf ("\n%d: ",c);
							for (i=0; i<11; i++)
                                midiprintf ("%2X ",ch[c].ins[i]);
                            getnext(l-26);
							}
                            else
                            {
                            midiprintf("\n");
                            for (j=0; j<l; j++)
                                midiprintf ("%2lX ",getnext(1));
                            }

                        midiprintf("\n");
						if(i==1)
							getnext(1);
                        break;
                    case 0xf1:
                        break;
                    case 0xf2:
                        getnext(2);
                        break;
                    case 0xf3:
                        getnext(1);
                        break;
                    case 0xf4:
                        break;
                    case 0xf5:
                        break;
                    case 0xf6: /*something*/
                    case 0xfa:
                    case 0xfb:
                    case 0xfc:
                        track[curtrack].tend = pos;
                        midiprintf("endmark on track %u: %lu -- %lx\n", curtrack, pos, pos);
                        break;
                    case 0xfe:
                        break;
                    case 0xfd:
                        break;
                    case 0xff:
                        v=getnext(1);
                        l=getval();
                        midiprintf ("\n");
                        midiprintf("{%lX_%lX}",v,l);
                        if (v==0x51)
                            {
                            lnum=getnext(l);
                            msqtr=lnum; /*set tempo*/
                            midiprintf ("(qtr=%ld)",msqtr);
                            }
                            else
                            {
                            for (i=0; i<l; i++)
                                midiprintf ("%2lX ",getnext(1));
                            }
                        break;
					}
                break;
            default: midiprintf("%lX!",v); /* if we get down here, a error occurred */
			break;
            }

        if (pos < track[curtrack].tend)
            {
            if (type == FILE_SIERRA || type == FILE_ADVSIERRA) {
                unsigned long dw = 0, b;
                while ((b = getnext(1)) == 0xf8)
                    dw += 240;
                w = dw + b;
            } else {
                w=getval();
            }
            track[curtrack].iwait=w;
            /*
            if (w!=0)
                {
                midiprintf("\n<%d>",w);
                f = 
((float)w/(float)deltas)*((float)msqtr/(float)1000000);
                if (doing==1) f=0; //not playing yet. don't wait yet
                }
                */
            }
            else
            track[curtrack].iwait=0;

        track[curtrack].pos=pos;
        }


        ret=0; //end of song.
        iwait=0;
        for (curtrack=0; curtrack<16; curtrack++)
            if (track[curtrack].on == 1 &&
                track[curtrack].pos < track[curtrack].tend)
                ret=1;  //not yet..

        // Only wrap a looping SCI song once ALL active tracks have reached 0xFC
        if (ret == 0 && !looped && (type == FILE_SIERRA || type == FILE_ADVSIERRA)) {
            bool any_loop = false;
            for (curtrack = 0; curtrack < 16; curtrack++) {
                if (track[curtrack].on == 1 && track[curtrack].loop_pos != 0) {
                    any_loop = true;
                    break;
                }
            }
            if (any_loop) {
                for (curtrack = 0; curtrack < 16; curtrack++) {
                    if (track[curtrack].on == 1) {
                        // Restore original track end bound
                        track[curtrack].tend = track[curtrack].orig_tend;
                        if (track[curtrack].loop_pos != 0) {
                            track[curtrack].pos = track[curtrack].loop_pos;
                            track[curtrack].pv  = track[curtrack].loop_pv;
                            if (type == FILE_ADVSIERRA && track[curtrack].loop_iwait != ~0UL) {
                                // Other tracks snapshotted at 0xCF 0x7F already point to their next MIDI event
                                track[curtrack].iwait = track[curtrack].loop_iwait;
                                continue;
                            }
                        } else {
                            track[curtrack].pos = track[curtrack].spos;
                            track[curtrack].pv  = 0;
                        }
                        pos = track[curtrack].pos;
                        if (pos < track[curtrack].tend) {
                            if (type == FILE_SIERRA || type == FILE_ADVSIERRA) {
                                unsigned long dw = 0, b;
                                while ((b = getnext(1)) == 0xf8)
                                    dw += 240;
                                track[curtrack].iwait = dw + b;
                            } else {
                                track[curtrack].iwait = getval();
                            }
                            track[curtrack].pos = pos;
                        } else {
                            track[curtrack].iwait = 0;
                        }
                    }
                }
                looped = true;
                ret = 1;
                midiprintf("All SCI tracks finished; looped song together\n");
            }
        }

        if (ret == 0) {
            for (i = 0; i < 9; i++) {
                if (chp[i][0] != -1) {
                    // Silence any remaining active voices when a non-looping song ends
                    midi_write_adlib(0x80 + adlib_opadd[i], 0xff);
                    midi_write_adlib(0x83 + adlib_opadd[i], 0xff);
                    midi_write_adlib(0x40 + adlib_opadd[i], 0x3f);
                    midi_write_adlib(0x43 + adlib_opadd[i], 0x3f);
                    midi_fm_endnote(i);
                    chp[i][0] = -1;
                    voice_held[i] = false;
                }
            }
        }

        if (ret==1)
            {
            iwait = ~0UL;  // bigger than any wait can be!
            for (curtrack=0; curtrack<16; curtrack++)
               if (track[curtrack].on == 1 &&
                   track[curtrack].pos < track[curtrack].tend &&
                   track[curtrack].iwait < iwait)
                   iwait=track[curtrack].iwait;
            }
        }


    if (iwait !=0 && ret==1)
        {
        for (curtrack=0; curtrack<16; curtrack++)
            if (track[curtrack].on)
                track[curtrack].iwait-=iwait;

        
fwait=1.0f/(((float)iwait/(float)deltas)*((float)msqtr/(float)1000000));
        }
        else
        fwait=50;  // 1/50th of a second

    midiprintf ("\n");
    for (i=0; i<16; i++)
      if (track[i].on) {
	if (track[i].pos < track[i].tend)
	  midiprintf ("<%lu>",track[i].iwait);
	else
	  midiprintf("stop");
      }

    /*
    if (ret==0 && type==FILE_ADVSIERRA)
        if (datalook(sierra_pos-2)!=0xff)
            {
            midiprintf ("next sectoin!");
            sierra_next_section(p);
            fwait=50;
            ret=1;
            }
    */

	if(ret && !looped)
		return true;
	else
		return false;
}

float CmidPlayer::getrefresh()
{
    return (fwait > 0.01f ? fwait : 0.01f);
}

void CmidPlayer::rewind(int subsong)
{
    long i,j,n,m,l;
    unsigned char ins[16];

    pos=0; tins=0;
    adlib_style=MIDI_STYLE|CMF_STYLE;
    adlib_mode=ADLIB_MELODIC;
    for (i=0; i<128; i++)
        for (j=0; j<14; j++)
            myinsbank[i][j]=midi_fm_instruments[i][j];
    for (i=0; i<16; i++)
        {
        ch[i].inum=0;
        for (j=0; j<11; j++)
            ch[i].ins[j]=myinsbank[ch[i].inum][j];
        ch[i].vol=127;
        ch[i].nshift=-12;
        ch[i].on=1;
        ch[i].max_voices=0;
        ch[i].sustain=false;
        ch[i].pitchwheel=0x2000;
        ch[i].pitch_range=2;
        ch[i].rpn_msb=127;
        ch[i].rpn_lsb=127;
        ch[i].enable_vel=false;
        }

    /* General init */
    for (i=0; i<9; i++)
        {
        chp[i][0]=-1;
        chp[i][2]=0;
        voice_held[i]=false;
        voice_note[i]=0;
        voice_vel[i]=0;
        voice_inum[i]=-1;
        voice_track[i]=-1;
        voice_prio[i]=0;
        voice_last_chan[i]=-1;
        }

    deltas=250;  // just a number,  not a standard
    msqtr=500000;
    fwait=123; // gotta be a small thing.. sorta like nothing
    iwait=0;

    subsongs=1;

    for (i=0; i<16; i++)
        {
        track[i].tend=0;
        track[i].orig_tend=0;
        track[i].spos=0;
        track[i].pos=0;
        track[i].iwait=0;
        track[i].on=0;
        track[i].pv=0;
        track[i].chan=-1;
        }
    curtrack=0;

    /* specific to file-type init */

        pos=0;
        i=getnext(1);
        switch(type)
            {
            case FILE_LUCAS:
                getnext(24);  //skip junk and get to the midi.
                adlib_style=LUCAS_STYLE|MIDI_STYLE;
                //note: no break, we go right into midi headers...
            case FILE_MIDI:
                if (type != FILE_LUCAS)
                    tins=128;
                getnext(11); /* skip past header data until deltas is reached */
                deltas=getnext(2);
                midiprintf ("deltas:%ld\n",deltas);

                if (type != FILE_LUCAS)
                {
                    for (i=0; i<16; i++)
                    {
                        ch[i].nshift=0;
                    }
                }

                curtrack=0;
                while ((curtrack == 0) ||
                       ((midi_type == 1) && (curtrack < 16)))
                {
                    /* MIDI type 0 (and LucasArts AdLib MIDI) stores all the MIDI channels in a single track,
                     * while MIDI type 1 splits each channel into separate tracks */
                    int len;
                    char s[5];
                    readString(s, 4);
                    s[4] = 0;
                    midiprintf ("Offset=0x%08lx\n", pos);
                    midiprintf ("trkHeader: '%s'\n", s);
                    if (strcmp(s, "MTrk"))
                        break;
                    track[curtrack].on=1;
                    len=getnext(4);
                    midiprintf ("tracklen:%lu\n",len);
                    track[curtrack].tend = pos + len;
                    if (track[curtrack].tend > flen) // no music after end of file
                        track[curtrack].tend = flen;
                    track[curtrack].spos=pos;
                    pos+=len;
                    curtrack++;
                }
                break;
            case FILE_CMF:
                getnext(3);  // ctmf
                getnexti(2); //version
                n=getnexti(2); // instrument offset
                m=getnexti(2); // music offset
                deltas=getnexti(2); //ticks/qtr note
                i = getnexti(2); // stuff in cmf is click ticks per second..
                if (i) msqtr = 1000000L / i * deltas;

                i=getnexti(2);
                if (i > 0 && (unsigned long)i < flen &&
                    strnlen((char *)data + i, flen - i) < flen - i)
                  title = (char *)data + i;
                i=getnexti(2);
                if (i > 0 && (unsigned long)i < flen &&
                    strnlen((char *)data + i, flen - i) < flen - i)
                  author = (char *)data + i;
                i=getnexti(2);
                if (i > 0 && (unsigned long)i < flen &&
                    strnlen((char *)data + i, flen - i) < flen - i)
                  remarks = (char *)data + i;

                getnext(16); // channel in use table ..
                i=getnexti(2); // num instr
                if (i>128) i=128; // to ward of bad numbers...
                getnexti(2); //basic tempo

                midiprintf("\nioff:%ld\nmoff%ld\ndeltas:%ld\nmsqtr:%ld\nnumi:%ld\n",
                    n,m,deltas,msqtr,i);
                pos=n;  // jump to instruments
                tins=i;
                for (j=0; j<i; j++)
                    {
                    midiprintf ("\n%ld: ",j);
                    for (l=0; l<16; l++)
                        {
                        myinsbank[j][l]=(unsigned char)getnext(1);
                        midiprintf ("%2X ",myinsbank[j][l]);
                        }
                    }

                for (i=0; i<16; i++)
                    ch[i].nshift=0;

                adlib_style=CMF_STYLE;

                curtrack=0;
                track[curtrack].on=1;
                track[curtrack].tend=flen;  // music until the end of the file
                track[curtrack].orig_tend=flen;
                track[curtrack].spos=m;  //jump to midi music
                break;
            case FILE_OLDLUCAS:
                msqtr=250000;
                pos=9;
                deltas=getnext(1);

                i=8;
                pos=0x19;  // jump to instruments
                tins=i;
                for (j=0; j<i; j++)
                    {
                    midiprintf ("\n%ld: ",j);
                    for (l=0; l<16; l++)
                        ins[l]=(unsigned char)getnext(1);

                    myinsbank[j][10]=ins[2];
                    myinsbank[j][0]=ins[3];
                    myinsbank[j][2]=ins[4];
                    myinsbank[j][4]=ins[5];
                    myinsbank[j][6]=ins[6];
                    myinsbank[j][8]=ins[7];
                    myinsbank[j][1]=ins[8];
                    myinsbank[j][3]=ins[9];
                    myinsbank[j][5]=ins[10];
                    myinsbank[j][7]=ins[11];
                    myinsbank[j][9]=ins[12];

                    for (l=0; l<11; l++)
                        midiprintf ("%2X ",myinsbank[j][l]);
                    }

                for (i=0; i<16; i++)
                    {
                    if (i<tins)
                        {
                        ch[i].inum=i;
                        for (j=0; j<11; j++)
                            ch[i].ins[j]=myinsbank[ch[i].inum][j];
                        }
                    }

                adlib_style=LUCAS_STYLE|MIDI_STYLE;

                curtrack=0;
                track[curtrack].on=1;
                track[curtrack].tend=flen;  // music until the end of the file
                track[curtrack].spos=0x98;  //jump to midi music
                break;
            case FILE_ADVSIERRA:
	      memcpy(myinsbank, smyinsbank, sizeof(myinsbank));
	      tins = stins;
	      subsongs = 1;

                for (i = 0; i < 16; i++)
                    ch[i].nshift=0;

                if (!sierra_load_adlib_track()) {
                    // Fallback to legacy section loader if non-standard header
                    pos=12;
                    sierra_pos=pos;
                    sierra_next_section();
                }

                adlib_style=SIERRA_STYLE|MIDI_STYLE;  //advanced sierra tunes use volume
                break;
            case FILE_SIERRA:
	      memcpy(myinsbank, smyinsbank, sizeof(myinsbank));
	      tins = stins;
                getnext(2); // Skip byte 1 (0x00) and byte 2 (SCI0 capability byte)
                deltas=0x20;
                msqtr=533333; // 60 Hz Sierra SCI timer

                curtrack=0;
                track[curtrack].on=1;
                track[curtrack].tend=flen;  // music until the end of the file
                track[curtrack].orig_tend=flen;

                for (i=0; i<16; i++)
                    {
                    ch[i].nshift=0;
                    unsigned char ch_flags = getnext(1);
                    // In SCI0, lower 3 bits (SCI0_LATE) or upper nibble (SCI0_EARLY) specify AdLib voices;
                    // 0x08 is control channel and 0x80 is MT-32 rhythm channel.
                    int init_voices = (ch_flags & 0x07) ? (ch_flags & 0x07) : ((ch_flags >> 4) & 0x07);
                    ch[i].on = (init_voices > 0 && (ch_flags & 0x08) == 0) ? 1 : 0;
                    if (ch[i].on)
                        ch[i].max_voices = init_voices;
                    ch[i].inum = getnext(1) & 0x7f;
                    for (j=0; j<11; j++)
                        ch[i].ins[j]=myinsbank[ch[i].inum][j];
                    }

                track[curtrack].spos=pos;
                adlib_style=SIERRA_STYLE|MIDI_STYLE;
                break;
            }


/*        sprintf(info,"%s\r\nTicks/Quarter Note: %ld\r\n",info,deltas);
        sprintf(info,"%sms/Quarter Note: %ld",info,msqtr); */

        for (i=0; i<16; i++)
            if (track[i].on)
                {
                track[i].pos=track[i].spos;
                track[i].pv=0;
                track[i].iwait=0;
                track[i].loop_pos=0;
                track[i].loop_pv=0;
                track[i].loop_iwait=0;
                }

    doing=1;
    midi_fm_reset();
    if (adlib_style & SIERRA_STYLE) {
        midi_write_adlib(0xBD, 0x00); // ScummVM SCI uses shallow AM/VIB depth (1.0 dB / 7 cents)
        for (i = 0; i < 16; i++)
            ch[i].pitch_range = 8;    // Sierra SCI default pitch wheel range is +/- 8 semitones (32 quarter-tones)
    }
}

std::string CmidPlayer::gettype()
{
	switch(type) {
	// LucasArts ADL dumps are handled by laa.cpp.
#if 0
	case FILE_LUCAS:
		return std::string("LucasArts AdLib MIDI");
#endif
	case FILE_MIDI:
		// avoid using std::to_string(midi_type) which is c++11 and may be broken in mingw32
		return std::string("General MIDI (type " + std::string(1, '0' + midi_type) + ")");
	// CMF files are handled by cmf.cpp.
#if 0
	case FILE_CMF:
		return std::string("Creative Music Format (CMF MIDI)");
#endif
	// Old LucasArts AD dumps are handled by laa.cpp.
#if 0
	case FILE_OLDLUCAS:
		return std::string("Lucasfilm Adlib MIDI");
#endif
	case FILE_ADVSIERRA:
		return std::string("Sierra On-Line VGA MIDI");
	case FILE_SIERRA:
		return std::string("Sierra On-Line EGA MIDI");
	default:
		return std::string("MIDI unknown");
	}
}
