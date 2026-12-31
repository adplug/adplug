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
 * mid-alleg.cpp - Allegro 4.2.2 MIDI player
 *
 * Sequencer adapted from Allegro src/midi.c.
 * FM driver adapted from Allegro src/dos/adlib.c.
 * Patches and drums come from mididata.h.
 *
 * REFERENCE: https://github.com/liballeg/allegro5/releases/download/v4-2-3-1/all4231.zip
 *
 * Type 0 and type 1 files play as one song. Type 2 tracks are independent
 * sequences, so each track is a subsong.
 */

#include <cstring>
#include <cstdlib>

#include "mid-alleg.h"
#include "mididata.h"
#include "debug.h"

static const float MIDI_REFRESH = 250.0f;
static const double MIDI_USEC_PER_UPDATE = 1000000.0 / 250.0;

static const int fm_offset[18] = {
    0x000, 0x001, 0x002, 0x008, 0x009, 0x00A, 0x010, 0x011, 0x012,
    0x100, 0x101, 0x102, 0x108, 0x109, 0x10A, 0x110, 0x111, 0x112
};

static const int fm_freq[13] = {
    0x157, 0x16B, 0x181, 0x198, 0x1B0, 0x1CA,
    0x1E5, 0x202, 0x220, 0x241, 0x263, 0x287, 0x2AE
};

static const int fm_drum_channel[5] = { 6, 7, 8, 8, 7 };
static const int fm_drum_op1[5] = { 1, 0, 1, 0, 1 };
static const int fm_drum_op2[5] = { 1, 1, 0, 1, 0 };

static unsigned short read_be16(const unsigned char *p)
{
    return (unsigned short)((p[0] << 8) | p[1]);
}

static unsigned long read_be32(const unsigned char *p)
{
    return ((unsigned long)p[0] << 24) | ((unsigned long)p[1] << 16) |
        ((unsigned long)p[2] << 8) | (unsigned long)p[3];
}

CPlayer *CmidAllegPlayer::factory(Copl *newopl)
{
    return new CmidAllegPlayer(newopl);
}

CmidAllegPlayer::CmidAllegPlayer(Copl *newopl)
    : CPlayer(newopl), track_count(0), midi_type(0), divisions(96),
        subsongs(1), cursubsong(0), alloc_channel(0), alloc_note(0), alloc_vol(0),
        midi_tick(0), tempo_us(500000), new_tempo_us(-1), playing(false),
        chip_mode(0), voice_count(9), xmin(-1), xmax(-1), drum_mode(false),
        drum_mask(0xC0)
{
    int i;

    for (i = 0; i < MAX_TRACKS; i++) {
        tracks[i].data = 0;
        tracks[i].len = 0;
        tracks[i].pos = 0;
        tracks[i].end = 0;
        tracks[i].timer = 0;
        tracks[i].running_status = 0;
        tracks[i].active = false;
    }

    for (i = 0; i < 16; i++) {
        int n, layer;
        channel[i].patch = 0;
        channel[i].volume = channel[i].new_volume = 128;
        channel[i].pan = 64;
        channel[i].pitch_bend = channel[i].new_pitch_bend = 0x2000;
        for (n = 0; n < 128; n++)
            for (layer = 0; layer < NOTE_LAYERS; layer++)
                channel[i].note[n][layer] = -1;
    }

    for (i = 0; i < MAX_VOICES; i++) {
        voice[i].channel = 0;
        voice[i].note = -1;
        voice[i].volume = 0;
        voice[i].time = 0;
        waiting[i].channel = 0;
        waiting[i].note = -1;
        waiting[i].volume = 0;
    }
}

CmidAllegPlayer::~CmidAllegPlayer()
{
    unload();
}

void CmidAllegPlayer::unload()
{
    int i;

    for (i = 0; i < MAX_TRACKS; i++) {
        delete [] tracks[i].data;
        tracks[i].data = 0;
        tracks[i].len = 0;
        tracks[i].pos = 0;
        tracks[i].end = 0;
        tracks[i].active = false;
    }
    track_count = 0;
    playing = false;
}

bool CmidAllegPlayer::read_vlq(const unsigned char *&pos, const unsigned char *end,
        unsigned long &value) const
{
    int i;

    value = 0;
    for (i = 0; i < 4; i++) {
        unsigned char b;

        if (pos >= end)
            return false;
        b = *pos++;
        value = (value << 7) | (b & 0x7f);
        if (!(b & 0x80))
            return true;
    }
    return false;
}

double CmidAllegPlayer::ticks_to_us(unsigned long ticks) const
{
    if (divisions <= 0)
        return 0;
    return ((double)ticks * (double)tempo_us) / (double)divisions;
}

bool CmidAllegPlayer::parse(const unsigned char *buf, unsigned long size)
{
    unsigned long pos = 0;
    unsigned long header_len;
    int type, count, divs, i;

    unload();

    if (size < 14 || memcmp(buf, "MThd", 4) != 0)
        return false;

    header_len = read_be32(buf + 4);
    if (header_len < 6 || 8 + header_len > size)
        return false;

    type = read_be16(buf + 8);
    count = read_be16(buf + 10);
    divs = (short)read_be16(buf + 12);
    if (divs < 0)
        divs = -divs;
    if ((type != 0 && type != 1 && type != 2) ||
        count < 1 || count > MAX_TRACKS || divs < 1)
        return false;

    pos = 8 + header_len;
    for (i = 0; i < count; i++) {
        unsigned long track_len;

        if (pos + 8 > size || memcmp(buf + pos, "MTrk", 4) != 0) {
            unload();
            return false;
        }
        track_len = read_be32(buf + pos + 4);
        pos += 8;
        if (pos + track_len > size) {
            unload();
            return false;
        }

        tracks[i].data = new unsigned char[track_len ? track_len : 1];
        if (track_len)
            memcpy(tracks[i].data, buf + pos, track_len);
        tracks[i].len = track_len;
        tracks[i].end = tracks[i].data + track_len;
        pos += track_len;
    }

    track_count = count;
    midi_type = type;
    divisions = divs;
    subsongs = (type == 2) ? (unsigned int)count : 1;
    return true;
}

bool CmidAllegPlayer::load(const std::string &filename, const CFileProvider &fp)
{
    binistream *f = fp.open(filename);
    unsigned long flen;
    unsigned char *buf;
    bool ok;

    if (!f)
        return false;

    flen = fp.filesize(f);
    if (flen < 14) {
        fp.close(f);
        return false;
    }

    buf = new unsigned char[flen];
    f->readString((char *)buf, flen);
    fp.close(f);

    ok = parse(buf, flen);
    delete [] buf;
    if (!ok)
        return false;

    rewind(0);
    return true;
}

void CmidAllegPlayer::select_chip_mode()
{
    switch (opl->gettype()) {
    case Copl::TYPE_OPL3:
        chip_mode = 2;
        voice_count = 18;
        break;
    case Copl::TYPE_DUAL_OPL2:
        chip_mode = 1;
        voice_count = 18;
        break;
    default:
        chip_mode = 0;
        voice_count = 9;
        break;
    }
}

void CmidAllegPlayer::opl_write(int reg, unsigned char val)
{
    int chip = (reg & 0x100) ? 1 : 0;

    if (chip && chip_mode == 0)
        return;
    if (opl->getchip() != chip)
        opl->setchip(chip);
    opl->write(reg & 0xff, val);
}

void CmidAllegPlayer::fm_reset()
{
    int i;

    opl->setchip(0);
    opl->init();
    select_chip_mode();

    for (i = 0xF5; i > 0; i--)
        opl_write(i, 0);

    if (chip_mode == 2) {
        opl_write(0x105, 1);
        for (i = 0x1F5; i > 0x105; i--)
            opl_write(i, 0);
        for (i = 0x104; i > 0x100; i--)
            opl_write(i, 0);
    } else if (chip_mode == 1) {
        for (i = 0x1F5; i > 0x100; i--)
            opl_write(i, 0);
        opl_write(0x101, 0x20);
        opl_write(0x1BD, 0xC0);
    }

    for (i = 0; i < voice_count; i++) {
        fm_key[i] = 0;
        fm_keyscale[i] = 0;
        fm_feedback[i] = 0;
        fm_level[i] = 0;
        fm_patch[i] = -1;
        opl_write(0x40 + fm_offset[i], 63);
        opl_write(0x43 + fm_offset[i], 63);
    }

    for (i = 0; i < 5; i++) {
        drum_cached_inst1[i] = 0;
        drum_cached_inst2[i] = 0;
        drum_cached_vol1[i] = -1;
        drum_cached_vol2[i] = -1;
        drum_cached_time[i] = 0;
    }

    opl_write(0x01, 0x20);
    drum_mode = false;
    drum_mask = 0xC0;
    opl_write(0xBD, drum_mask);
    xmin = -1;
    xmax = -1;
    opl->setchip(0);
}

void CmidAllegPlayer::fm_set_drum_mode(bool usedrums)
{
    int i;

    drum_mode = usedrums;
    drum_mask = usedrums ? 0xE0 : 0xC0;
    xmin = usedrums ? 6 : -1;
    xmax = usedrums ? 8 : -1;

    for (i = 6; i < 9; i++)
        opl_write(0xC0 + i, chip_mode == 2 ? 0x30 : 0);

    opl_write(0xBD, drum_mask);
}

void CmidAllegPlayer::fm_set_voice(int voice, const unsigned char *inst)
{
    fm_keyscale[voice] = inst[3] & 0xC0;
    fm_level[voice] = 63 - (inst[3] & 63);
    fm_feedback[voice] = inst[10];

    opl_write(0x20 + fm_offset[voice], inst[0]);
    opl_write(0x23 + fm_offset[voice], inst[1]);
    opl_write(0x60 + fm_offset[voice], inst[4]);
    opl_write(0x63 + fm_offset[voice], inst[5]);
    opl_write(0x80 + fm_offset[voice], inst[6]);
    opl_write(0x83 + fm_offset[voice], inst[7]);
    opl_write(0xE0 + fm_offset[voice], inst[8]);
    opl_write(0xE3 + fm_offset[voice], inst[9]);

    if (!(inst[10] & 1))
        opl_write(0x40 + fm_offset[voice], inst[2]);

    if (chip_mode != 2)
        opl_write(0xC0 + ((voice < 9) ? voice : 0x100 + voice - 9), inst[10]);
}

void CmidAllegPlayer::fm_set_drum_op1(int voice, const unsigned char *drum)
{
    opl_write(0x20 + fm_offset[voice], drum[0]);
    opl_write(0x60 + fm_offset[voice], drum[4]);
    opl_write(0x80 + fm_offset[voice], drum[6]);
    opl_write(0xE0 + fm_offset[voice], drum[8]);
}

void CmidAllegPlayer::fm_set_drum_op2(int voice, const unsigned char *drum)
{
    opl_write(0x23 + fm_offset[voice], drum[1]);
    opl_write(0x63 + fm_offset[voice], drum[5]);
    opl_write(0x83 + fm_offset[voice], drum[7]);
    opl_write(0xE3 + fm_offset[voice], drum[9]);
}

void CmidAllegPlayer::fm_set_drum_vol_op1(int voice, int vol)
{
    vol = 63 * my_midi_fm_vol_table[vol] / 128;
    opl_write(0x40 + fm_offset[voice], 63 - vol);
}

void CmidAllegPlayer::fm_set_drum_vol_op2(int voice, int vol)
{
    vol = 63 * my_midi_fm_vol_table[vol] / 128;
    opl_write(0x43 + fm_offset[voice], 63 - vol);
}

void CmidAllegPlayer::fm_set_drum_pitch(int voice, const unsigned char *drum)
{
    int offset = (voice < 9) ? voice : 0x100 + voice - 9;

    opl_write(0xA0 + offset, drum[11]);
    opl_write(0xB0 + offset, drum[12] & 0x1F);
}

void CmidAllegPlayer::fm_trigger_drum(int inst, int vol)
{
    const unsigned char *drum;
    int d;

    if (inst < 0)
        inst = 0;
    else if (inst >= DRUM_COUNT)
        inst = DRUM_COUNT - 1;

    drum = midi_fm_drums[inst];

    if (!drum_mode)
        fm_set_drum_mode(true);

    if (drum[13] == MIDI_FM_BD)
        d = 0;
    else if (drum[13] == MIDI_FM_SD)
        d = 1;
    else if (drum[13] == MIDI_FM_TT)
        d = 2;
    else if (drum[13] == MIDI_FM_CY)
        d = 3;
    else
        d = 4;

    if (drum_cached_time[d] == midi_tick)
        return;
    drum_cached_time[d] = midi_tick;

    drum_mask &= (unsigned char)~drum[13];
    opl_write(0xBD, drum_mask);

    vol = vol * 3 / 4;
    if (vol > 127)
        vol = 127;

    if (fm_drum_op1[d]) {
        if (drum_cached_inst1[d] != drum) {
            drum_cached_inst1[d] = drum;
            fm_set_drum_op1(fm_drum_channel[d], drum);
        }
        if (drum_cached_vol1[d] != vol) {
            drum_cached_vol1[d] = vol;
            fm_set_drum_vol_op1(fm_drum_channel[d], vol);
        }
    }

    if (fm_drum_op2[d]) {
        if (drum_cached_inst2[d] != drum) {
            drum_cached_inst2[d] = drum;
            fm_set_drum_op2(fm_drum_channel[d], drum);
        }
        if (drum_cached_vol2[d] != vol) {
            drum_cached_vol2[d] = vol;
            fm_set_drum_vol_op2(fm_drum_channel[d], vol);
        }
    }

    fm_set_drum_pitch(fm_drum_channel[d], drum);
    drum_mask |= drum[13];
    opl_write(0xBD, drum_mask);
}

void CmidAllegPlayer::fm_key_on(int inst, int note, int bend, int vol, int pan)
{
    int voice;

    if (inst > 127) {
        inst -= 163;
        fm_trigger_drum(inst, vol);
        return;
    }

    if (chip_mode == 1) {
        if (pan < 64)
            voice = allocate_voice(0, 8);
        else
            voice = allocate_voice(9, voice_count - 1);
    } else
        voice = allocate_voice(-1, -1);

    if (voice < 0)
        return;

    opl_write(0x43 + fm_offset[voice], 63);
    if (fm_feedback[voice] & 1)
        opl_write(0x40 + fm_offset[voice], 63);

    if (inst != fm_patch[voice]) {
        fm_set_voice(voice, midi_fm_instruments[inst]);
        fm_patch[voice] = inst;
    }

    if (chip_mode == 2) {
        int panbits;

        if (pan < 48)
            panbits = 0x10;
        else if (pan >= 80)
            panbits = 0x20;
        else
            panbits = 0x30;
        opl_write(0xC0 + ((voice < 9) ? voice : 0x100 + voice - 9),
                (unsigned char)(panbits | fm_feedback[voice]));
    }

    fm_set_pitch(voice, note, bend);
    fm_set_volume(voice, vol);
}

void CmidAllegPlayer::fm_key_off(int voice)
{
    if (voice < 0 || voice >= voice_count)
        return;
    opl_write(0xB0 + ((voice < 9) ? voice : 0x100 + voice - 9),
            (unsigned char)(fm_key[voice] & 0xDF));
}

void CmidAllegPlayer::fm_set_volume(int voice, int vol)
{
    if (voice < 0 || voice >= voice_count)
        return;
    if (vol < 0)
        vol = 0;
    if (vol > 127)
        vol = 127;

    vol = fm_level[voice] * my_midi_fm_vol_table[vol] / 128;
    opl_write(0x43 + fm_offset[voice],
            (unsigned char)((63 - vol) | fm_keyscale[voice]));
    if (fm_feedback[voice] & 1)
        opl_write(0x40 + fm_offset[voice],
                (unsigned char)((63 - vol) | fm_keyscale[voice]));
}

void CmidAllegPlayer::fm_set_pitch(int voice, int note, int bend)
{
    int oct = 1;
    int freq;
    int offset;

    if (voice < 0 || voice >= voice_count)
        return;

    note -= 24;
    if (note < 0)
        note = 0;
    while (note >= 12) {
        note -= 12;
        oct++;
    }
    if (note > 11)
        note = 11;

    freq = fm_freq[note];
    if (bend)
        freq += (fm_freq[note + 1] - fm_freq[note]) * bend / 0x1000;

    fm_key[voice] = (unsigned char)(((oct & 7) << 2) | (freq >> 8));
    offset = (voice < 9) ? voice : 0x100 + voice - 9;
    opl_write(0xA0 + offset, (unsigned char)(freq & 0xFF));
    opl_write(0xB0 + offset, (unsigned char)(fm_key[voice] | 0x20));
}

void CmidAllegPlayer::scan_drums(bool drums[128])
{
    int c;

    for (c = 0; c < 128; c++)
        drums[c] = false;

    for (c = 0; c < track_count; c++) {
        const unsigned char *p;
        const unsigned char *end;
        unsigned char running_status = 0;

        if (!tracks[c].active)
            continue;

        p = tracks[c].data;
        end = tracks[c].end;
        while (p < end) {
            unsigned char event;
            unsigned long length;

            if (!read_vlq(p, end, length))
                break;
            if (p >= end)
                break;

            event = *p;
            if (event & 0x80) {
                p++;
                if (event != 0xF0 && event != 0xF7 && event != 0xFF)
                    running_status = event;
            } else
                event = running_status;

            switch (event >> 4) {
            case 0x09:
                if ((event & 0x0F) == 9 && p < end)
                    drums[*p & 0x7f] = true;
                p += 2;
                break;
            case 0x08:
            case 0x0A:
            case 0x0B:
            case 0x0E:
                p += 2;
                break;
            case 0x0C:
            case 0x0D:
                p += 1;
                break;
            case 0x0F:
                if (event == 0xF0 || event == 0xF7) {
                    if (!read_vlq(p, end, length))
                        p = end;
                    else
                        p += length;
                } else if (event == 0xF2)
                    p += 2;
                else if (event == 0xF3)
                    p += 1;
                else if (event == 0xFF) {
                    if (p >= end)
                        break;
                    p++;
                    if (!read_vlq(p, end, length))
                        p = end;
                    else
                        p += length;
                }
                break;
            default:
                p = end;
                break;
            }
            if (p > end)
                break;
        }
    }
}

bool CmidAllegPlayer::voice_melodic(int v) const
{
    return v >= 0 && v < voice_count && (v < xmin || v > xmax);
}

bool CmidAllegPlayer::has_free_melodic_voice() const
{
    int c;

    for (c = 0; c < voice_count; c++)
        if (voice[c].note < 0 && voice_melodic(c))
            return true;
    return false;
}

int CmidAllegPlayer::find_free_voice(int min, int max) const
{
    int c, chosen = -1;
    long best_time = 0x7fffffffL;

    if (min < 0)
        min = 0;
    if (max < 0 || max >= voice_count)
        max = voice_count - 1;

    for (c = min; c <= max; c++) {
        if (voice[c].note < 0 && voice[c].time < best_time && voice_melodic(c)) {
            chosen = c;
            best_time = voice[c].time;
        }
    }
    return chosen;
}

int CmidAllegPlayer::allocate_voice(int min, int max)
{
    int c, layer, chosen = -1;
    long best_time = 0x7fffffffL;

    if (min < 0)
        min = 0;
    if (max < 0 || max >= voice_count)
        max = voice_count - 1;

    for (layer = 0; layer < NOTE_LAYERS; layer++)
        if (channel[alloc_channel].note[alloc_note][layer] < 0)
            break;
    if (layer >= NOTE_LAYERS)
        return -1;

    chosen = find_free_voice(min, max);

    /* Dual OPL2: keep pan when the preferred chip has a free voice,
     * otherwise take any free melodic voice on the other chip.
     */
    if (chosen < 0 && chip_mode == 1) {
        if (max <= 8)
            chosen = find_free_voice(9, voice_count - 1);
        else
            chosen = find_free_voice(0, 8);
    }

    if (chosen < 0) {
        for (c = min; c <= max; c++) {
            if (voice[c].time < best_time && voice_melodic(c)) {
                chosen = c;
                best_time = voice[c].time;
            }
        }
        if (chosen >= 0)
            note_off(voice[chosen].channel, voice[chosen].note);
        else
            return -1;
    }

    voice[chosen].channel = alloc_channel;
    voice[chosen].note = alloc_note;
    voice[chosen].volume = alloc_vol;
    voice[chosen].time = midi_tick;
    channel[alloc_channel].note[alloc_note][layer] = chosen;
    return chosen;
}

int CmidAllegPlayer::sort_out_volume(int ch, int vol) const
{
    return (vol * channel[ch].volume) / 128;
}

void CmidAllegPlayer::sort_out_pitch_bend(int &bend, int &note) const
{
    if (bend == 0x2000) {
        bend = 0;
        return;
    }

    bend -= 0x2000;
    while (bend < 0) {
        note--;
        bend += 0x1000;
    }
    while (bend >= 0x1000) {
        note++;
        bend -= 0x1000;
    }
}

void CmidAllegPlayer::note_off(int ch, int note)
{
    int layer, c;
    bool done = false;

    if (note < 0 || note > 127)
        return;

    for (layer = 0; layer < NOTE_LAYERS; layer++) {
        int v = channel[ch].note[note][layer];
        if (v >= 0) {
            fm_key_off(v);
            voice[v].note = -1;
            voice[v].time = midi_tick;
            channel[ch].note[note][layer] = -1;
            done = true;
        }
    }

    if (!done) {
        for (c = 0; c < MAX_VOICES; c++) {
            if (waiting[c].channel == ch && waiting[c].note == note) {
                waiting[c].note = -1;
                break;
            }
        }
    }
}

void CmidAllegPlayer::retrigger_note(int ch, int note, int vol)
{
    int layer, bend, corrected_note, v, panbits, scaled;

    corrected_note = note;
    bend = channel[ch].pitch_bend;
    sort_out_pitch_bend(bend, corrected_note);
    scaled = sort_out_volume(ch, vol);

    for (layer = 0; layer < NOTE_LAYERS; layer++) {
        v = channel[ch].note[note][layer];
        if (v < 0)
            continue;

        voice[v].volume = vol;
        voice[v].time = midi_tick;

        fm_key_off(v);
        opl_write(0x43 + fm_offset[v], 63);
        if (fm_feedback[v] & 1)
            opl_write(0x40 + fm_offset[v], 63);

        if (channel[ch].patch != fm_patch[v]) {
            fm_set_voice(v, midi_fm_instruments[channel[ch].patch]);
            fm_patch[v] = channel[ch].patch;
        }

        if (chip_mode == 2) {
            if (channel[ch].pan < 48)
                panbits = 0x10;
            else if (channel[ch].pan >= 80)
                panbits = 0x20;
            else
                panbits = 0x30;
            opl_write(0xC0 + ((v < 9) ? v : 0x100 + v - 9),
                    (unsigned char)(panbits | fm_feedback[v]));
        }

        fm_set_pitch(v, corrected_note, bend);
        fm_set_volume(v, scaled);
    }
}

void CmidAllegPlayer::note_on(int ch, int note, int vol, bool polite)
{
    int c, layer, inst, bend, corrected_note;
    bool sounding = false;

    if (note < 0 || note > 127)
        return;

    if (vol == 0) {
        note_off(ch, note);
        return;
    }

    for (layer = 0; layer < NOTE_LAYERS; layer++) {
        if (channel[ch].note[note][layer] >= 0) {
            sounding = true;
            break;
        }
    }
    if (sounding) {
        retrigger_note(ch, note, vol);
        return;
    }

    if (ch != 9) {
        if (!has_free_melodic_voice() && polite) {
            for (c = 0; c < MAX_VOICES; c++) {
                if (waiting[c].note < 0) {
                    waiting[c].channel = ch;
                    waiting[c].note = note;
                    waiting[c].volume = vol;
                    break;
                }
            }
            return;
        }
    }

    if (ch == 9) {
        inst = 128 + note;
        corrected_note = 60;
        bend = 0;
    } else {
        inst = channel[ch].patch;
        corrected_note = note;
        bend = channel[ch].pitch_bend;
        sort_out_pitch_bend(bend, corrected_note);
    }

    alloc_channel = ch;
    alloc_note = note;
    alloc_vol = vol;
    fm_key_on(inst, corrected_note, bend, sort_out_volume(ch, vol),
            channel[ch].pan);
}

void CmidAllegPlayer::all_notes_off(int ch)
{
    int note, layer;

    for (note = 0; note < 128; note++)
        for (layer = 0; layer < NOTE_LAYERS; layer++)
            if (channel[ch].note[note][layer] >= 0)
                note_off(ch, note);
}

void CmidAllegPlayer::reset_controllers(int ch)
{
    channel[ch].new_volume = 128;
    channel[ch].new_pitch_bend = 0x2000;

    switch (ch % 3) {
    case 0:
        channel[ch].pan = ((ch / 3) & 1) ? 60 : 68;
        break;
    case 1:
        channel[ch].pan = 104;
        break;
    default:
        channel[ch].pan = 24;
        break;
    }
}

void CmidAllegPlayer::update_controllers()
{
    int c, c2, vol, bend, note;

    for (c = 0; c < 16; c++) {
        if (channel[c].volume != channel[c].new_volume) {
            channel[c].volume = channel[c].new_volume;
            for (c2 = 0; c2 < voice_count; c2++) {
                if (voice[c2].channel == c && voice[c2].note >= 0) {
                    vol = sort_out_volume(c, voice[c2].volume);
                    fm_set_volume(c2, vol);
                }
            }
        }

        if (channel[c].pitch_bend != channel[c].new_pitch_bend) {
            channel[c].pitch_bend = channel[c].new_pitch_bend;
            for (c2 = 0; c2 < voice_count; c2++) {
                if (voice[c2].channel == c && voice[c2].note >= 0) {
                    bend = channel[c].pitch_bend;
                    note = voice[c2].note;
                    sort_out_pitch_bend(bend, note);
                    fm_set_pitch(c2, note, bend);
                }
            }
        }
    }
}

void CmidAllegPlayer::process_controller(int ch, int ctrl, int data)
{
    switch (ctrl) {
    case 7:
        channel[ch].new_volume = data + 1;
        break;
    case 10:
        channel[ch].pan = data;
        break;
    case 121:
        reset_controllers(ch);
        break;
    case 120:
    case 123:
    case 124:
    case 125:
    case 126:
    case 127:
        all_notes_off(ch);
        break;
    default:
        break;
    }
}

bool CmidAllegPlayer::process_meta_event(int track, unsigned long &)
{
    Track &tr = tracks[track];
    unsigned char metatype;
    unsigned long length;

    if (tr.pos >= tr.end)
        return false;
    metatype = *tr.pos++;
    if (!read_vlq(tr.pos, tr.end, length) || tr.pos + length > tr.end)
        return false;

    if (metatype == 0x2F) {
        tr.pos = 0;
        tr.active = false;
        return true;
    }

    if (metatype == 0x51 && length >= 3) {
        new_tempo_us = (tr.pos[0] << 16) | (tr.pos[1] << 8) | tr.pos[2];
        if (new_tempo_us <= 0)
            new_tempo_us = 1;
    }

    tr.pos += length;
    return true;
}

bool CmidAllegPlayer::process_event(int track)
{
    Track &tr = tracks[track];
    unsigned char event, byte1, byte2;
    int ch;
    unsigned long length;
    unsigned long dummy = 0;

    if (!tr.pos || tr.pos >= tr.end)
        return false;

    event = *tr.pos++;
    if (event & 0x80) {
        if (event != 0xF0 && event != 0xF7 && event != 0xFF)
            tr.running_status = event;
        if (tr.pos >= tr.end)
            return false;
        byte1 = tr.pos[0];
        byte2 = (tr.pos + 1 < tr.end) ? tr.pos[1] : 0;
    } else {
        byte1 = event;
        byte2 = (tr.pos < tr.end) ? tr.pos[0] : 0;
        event = tr.running_status;
        tr.pos--;
    }

    ch = event & 0x0F;
    switch (event >> 4) {
    case 0x08:
        if (tr.pos + 2 > tr.end)
            return false;
        note_off(ch, byte1 & 0x7f);
        tr.pos += 2;
        break;
    case 0x09:
        if (tr.pos + 2 > tr.end)
            return false;
        note_on(ch, byte1 & 0x7f, byte2 & 0x7f, true);
        tr.pos += 2;
        break;
    case 0x0A:
    case 0x0B:
    case 0x0E:
        if (tr.pos + 2 > tr.end)
            return false;
        if ((event >> 4) == 0x0B)
            process_controller(ch, byte1 & 0x7f, byte2 & 0x7f);
        else if ((event >> 4) == 0x0E)
            channel[ch].new_pitch_bend = (byte1 & 0x7f) + ((byte2 & 0x7f) << 7);
        tr.pos += 2;
        break;
    case 0x0C:
    case 0x0D:
        if (tr.pos + 1 > tr.end)
            return false;
        if ((event >> 4) == 0x0C)
            channel[ch].patch = byte1 & 0x7f;
        tr.pos += 1;
        break;
    case 0x0F:
        switch (event) {
        case 0xF0:
        case 0xF7:
            if (!read_vlq(tr.pos, tr.end, length) || tr.pos + length > tr.end)
                return false;
            tr.pos += length;
            break;
        case 0xF2:
            if (tr.pos + 2 > tr.end)
                return false;
            tr.pos += 2;
            break;
        case 0xF3:
            if (tr.pos + 1 > tr.end)
                return false;
            tr.pos += 1;
            break;
        case 0xFF:
            if (!process_meta_event(track, dummy))
                return false;
            break;
        default:
            break;
        }
        break;
    default:
        return false;
    }

    return tr.active;
}

void CmidAllegPlayer::prepare_tracks(int subsong)
{
    int c, c2, c3;

    for (c = 0; c < 16; c++) {
        channel[c].volume = channel[c].new_volume = 128;
        channel[c].pitch_bend = channel[c].new_pitch_bend = 0x2000;
        channel[c].patch = 0;
        reset_controllers(c);
        for (c2 = 0; c2 < 128; c2++)
            for (c3 = 0; c3 < NOTE_LAYERS; c3++)
                channel[c].note[c2][c3] = -1;
    }

    for (c = 0; c < MAX_VOICES; c++) {
        voice[c].channel = 0;
        voice[c].note = -1;
        voice[c].volume = 0;
        voice[c].time = 0;
        waiting[c].channel = 0;
        waiting[c].note = -1;
        waiting[c].volume = 0;
    }

    tempo_us = 500000;
    new_tempo_us = -1;
    midi_tick = 0;

    for (c = 0; c < track_count; c++) {
        bool use = (midi_type != 2) || (c == subsong);
        unsigned long delta = 0;

        tracks[c].running_status = 0;
        tracks[c].active = false;
        tracks[c].pos = 0;
        tracks[c].timer = 0;

        if (!use || !tracks[c].data)
            continue;

        tracks[c].pos = tracks[c].data;
        tracks[c].active = true;
        if (!read_vlq(tracks[c].pos, tracks[c].end, delta)) {
            tracks[c].active = false;
            tracks[c].pos = 0;
            continue;
        }
        tracks[c].timer = ticks_to_us(delta);
    }
}

bool CmidAllegPlayer::tracks_active() const
{
    int c;

    for (c = 0; c < track_count; c++)
        if (tracks[c].active)
            return true;
    return false;
}

void CmidAllegPlayer::rewind(int subsong)
{
    bool drums[128];
    int i;
    bool usedrums = false;

    if (subsong < 0 || (unsigned int)subsong >= subsongs)
        subsong = 0;
    cursubsong = (unsigned int)subsong;

    for (i = 0; i < 16; i++)
        all_notes_off(i);

    fm_reset();
    prepare_tracks(subsong);
    scan_drums(drums);
    for (i = 0; i < 128; i++)
        if (drums[i])
            usedrums = true;
    fm_set_drum_mode(usedrums);

    update_controllers();
    playing = tracks_active();
    AdPlug_LogWrite("CmidAllegPlayer::rewind(): type %d, subsong %d/%u\n",
            midi_type, subsong, subsongs);
}

bool CmidAllegPlayer::update()
{
    int c;

    if (!playing)
        return false;

    midi_tick++;

    for (c = 0; c < MAX_VOICES; c++)
        waiting[c].note = -1;

    for (c = 0; c < track_count; c++) {
        if (!tracks[c].active)
            continue;

        tracks[c].timer -= MIDI_USEC_PER_UPDATE;
        while (tracks[c].active && tracks[c].timer <= 0) {
            unsigned long delta = 0;

            if (!process_event(c) || !tracks[c].active)
                break;
            if (!tracks[c].pos || !read_vlq(tracks[c].pos, tracks[c].end, delta)) {
                tracks[c].active = false;
                tracks[c].pos = 0;
                break;
            }
            tracks[c].timer += ticks_to_us(delta);
        }
    }

    if (new_tempo_us > 0) {
        if (tempo_us > 0) {
            for (c = 0; c < track_count; c++)
                if (tracks[c].active)
                    tracks[c].timer = tracks[c].timer * (double)new_tempo_us / (double)tempo_us;
        }
        tempo_us = new_tempo_us;
        new_tempo_us = -1;
    }

    update_controllers();

    for (c = 0; c < MAX_VOICES; c++)
        if (waiting[c].note >= 0)
            note_on(waiting[c].channel, waiting[c].note, waiting[c].volume, false);

    if (!tracks_active()) {
        for (c = 0; c < 16; c++)
            all_notes_off(c);
        playing = false;
        return false;
    }

    return true;
}

float CmidAllegPlayer::getrefresh()
{
    return MIDI_REFRESH;
}

std::string CmidAllegPlayer::gettype()
{
    return std::string("Allegro General MIDI (type " +
            std::string(1, (char)('0' + midi_type)) + ")");
}
