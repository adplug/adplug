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
 * mid-alleg.h - Allegro 4.2.2 MIDI player
 *
 * Adapted from Allegro's midi.c and dos/adlib.c.
 * Type 2 files play one independent track per subsong.
 *
 * REFERENCE: https://github.com/liballeg/allegro5/releases/download/v4-2-3-1/all4231.zip
 */

#ifndef H_ADPLUG_MIDALLEGPLAYER
#define H_ADPLUG_MIDALLEGPLAYER

#include "player.h"

class CmidAllegPlayer: public CPlayer
{
public:
    static CPlayer *factory(Copl *newopl);

    CmidAllegPlayer(Copl *newopl);
    ~CmidAllegPlayer();

    bool load(const std::string &filename, const CFileProvider &fp);
    bool update();
    void rewind(int subsong);
    float getrefresh();

    std::string gettype();
    unsigned int getinstruments()
    { return 128; }
    unsigned int getsubsongs()
    { return subsongs; }
    unsigned int getsubsong()
    { return cursubsong; }

private:
    enum {
        MAX_TRACKS = 32,
        MAX_VOICES = 18,
        NOTE_LAYERS = 4,
        DRUM_COUNT = 47
    };

    struct Track {
        unsigned char *data;
        unsigned long len;
        const unsigned char *pos;
        const unsigned char *end;
        double timer;
        unsigned char running_status;
        bool active;
    };

    struct Channel {
        int patch;
        int volume;
        int pan;
        int pitch_bend;
        int new_volume;
        int new_pitch_bend;
        int note[128][NOTE_LAYERS];
    };

    struct Voice {
        int channel;
        int note;
        int volume;
        long time;
    };

    struct WaitingNote {
        int channel;
        int note;
        int volume;
    };

    void unload();
    bool parse(const unsigned char *buf, unsigned long size);
    bool read_vlq(const unsigned char *&pos, const unsigned char *end,
            unsigned long &value) const;
    double ticks_to_us(unsigned long ticks) const;

    void select_chip_mode();
    void opl_write(int reg, unsigned char val);
    void fm_reset();
    void fm_set_drum_mode(bool usedrums);
    void fm_set_voice(int voice, const unsigned char *inst);
    void fm_set_drum_op1(int voice, const unsigned char *drum);
    void fm_set_drum_op2(int voice, const unsigned char *drum);
    void fm_set_drum_vol_op1(int voice, int vol);
    void fm_set_drum_vol_op2(int voice, int vol);
    void fm_set_drum_pitch(int voice, const unsigned char *drum);
    void fm_trigger_drum(int inst, int vol);
    void fm_key_on(int inst, int note, int bend, int vol, int pan);
    void fm_key_off(int voice);
    void fm_set_volume(int voice, int vol);
    void fm_set_pitch(int voice, int note, int bend);
    void scan_drums(bool drums[128]);

    bool voice_melodic(int voice) const;
    bool has_free_melodic_voice() const;
    int find_free_voice(int min, int max) const;
    int allocate_voice(int min, int max);
    int sort_out_volume(int channel, int vol) const;
    void sort_out_pitch_bend(int &bend, int &note) const;
    void note_off(int channel, int note);
    void retrigger_note(int channel, int note, int vol);
    void note_on(int channel, int note, int vol, bool polite);
    void all_notes_off(int channel);
    void reset_controllers(int channel);
    void update_controllers();
    void process_controller(int channel, int ctrl, int data);
    bool process_meta_event(int track, unsigned long &timer_dummy);
    bool process_event(int track);
    void prepare_tracks(int subsong);
    bool tracks_active() const;

    Track tracks[MAX_TRACKS];
    int track_count;
    int midi_type;
    int divisions;
    unsigned int subsongs;
    unsigned int cursubsong;

    Channel channel[16];
    Voice voice[MAX_VOICES];
    WaitingNote waiting[MAX_VOICES];

    int alloc_channel;
    int alloc_note;
    int alloc_vol;
    long midi_tick;

    long tempo_us;
    long new_tempo_us;
    bool playing;

    int chip_mode;        // 0 OPL2, 1 dual OPL2, 2 OPL3
    int voice_count;
    int xmin, xmax;

    bool drum_mode;
    unsigned char drum_mask;
    unsigned char fm_key[MAX_VOICES];
    unsigned char fm_keyscale[MAX_VOICES];
    unsigned char fm_feedback[MAX_VOICES];
    int fm_level[MAX_VOICES];
    int fm_patch[MAX_VOICES];
    const unsigned char *drum_cached_inst1[5];
    const unsigned char *drum_cached_inst2[5];
    int drum_cached_vol1[5];
    int drum_cached_vol2[5];
    long drum_cached_time[5];
};

#endif
