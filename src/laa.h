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
 * laa.h - LucasArts AdLib player
 */

#ifndef H_ADPLUG_LAAPLAYER
#define H_ADPLUG_LAAPLAYER

#include "player.h"

class ClaaPlayer: public CPlayer
{
public:
    static CPlayer *factory(Copl *newopl);

    ClaaPlayer(Copl *newopl);
    ~ClaaPlayer();

    bool load(const std::string &filename, const CFileProvider &fp);
    bool update();
    void rewind(int subsong);
    float getrefresh();

    std::string gettype();

public:
    enum {
        TYPE_NONE = 0,
        TYPE_AD,
        TYPE_ADL
    };

    struct InstrExtra {
        unsigned char a, b, c, d, e, f, g, h;
    };

    struct Instrument {
        unsigned char modChar, modScal, modAD, modSR, modWave;
        unsigned char carChar, carScal, carAD, carSR, carWave;
        unsigned char feedback;
        unsigned char flagsA;
        InstrExtra extraA;
        unsigned char flagsB;
        InstrExtra extraB;
        unsigned char duration;
    };

    struct Envelope {
        unsigned char active;
        short curVal;
        short count;
        unsigned short maxValue;
        short startValue;
        unsigned char loop;
        unsigned char tableA[4];
        unsigned char tableB[4];
        signed char unk3;
        signed char modWheel;
        signed char modWheelLast;
        unsigned short speedLoMax;
        unsigned short numSteps;
        short speedHi;
        signed char direction;
        unsigned short speedLo;
        unsigned short speedLoCounter;
    };

    struct EnvCtrl {
        short modifyVal;
        unsigned char param, flag0x40, flag0x10;
        Envelope *env;
    };

    struct Voice {
        int part;
        Voice *next, *prev;
        unsigned char waitPedal;
        unsigned char note;
        unsigned char channel;
        unsigned char twoChan;
        unsigned char vol1, vol2;
        short duration;
        Envelope envA, envB;
        EnvCtrl ctlA, ctlB;
    };

    struct AdlibPart {
        bool allocated;
        unsigned char channel;
        short pitchBend;
        unsigned char pitchBendFactor;
        signed char transpose;
        unsigned char volume;
        short detune;
        unsigned char modWheel;
        bool pedal;
        unsigned char priority;
        unsigned char pan;
        Instrument instr;
        Voice *voices;
    };

    struct Part {
        bool used;
        bool on;
        unsigned char chan;
        unsigned char pri, priEff;
        unsigned char vol, volEff;
        signed char pan, panEff;
        signed char transpose, transposeEff;
        signed char detune, detuneEff;
        unsigned char pitchBendFactor;
        short pitchBend;
        unsigned char modWheel;
        bool pedal;
        bool unassigned;
        bool instrValid;
        Instrument instr;
        int adlib;
    };

    unsigned char *data;
    unsigned long flen;
    int type;
    bool oldAdlib;
    bool playing;
    bool seeking;
    bool jumped;
    unsigned long updates;
    unsigned long maxUpdates;

    unsigned char regCache[256];
    bool smallHeader;
    bool dynamicChanAllocation;
    int timerCounter, timerIncrease, timerThreshold;
    int voiceIndex;
    int curNote[9];
    int chanPitch[9];
    unsigned char volLookup[64][32];
    unsigned char randSeed;

    AdlibPart adlib[32];
    Voice voices[9];
    Part parts[16];
    int waitingCount;
    unsigned char waitingChan[16];
    Instrument globals[32];
    bool globalValid[32];

    unsigned char speed;
    unsigned char playerVol, playerVolEff;
    unsigned char playerPri;
    signed char playerPan, playerTranspose, playerDetune;

    const unsigned char *track;
    unsigned long trackLen;
    unsigned long trackPos;
    unsigned char running;
    unsigned long playTick, lastTick;
    unsigned long playTime, lastTime;
    unsigned long nextDelta;
    unsigned char nextEvent;
    bool haveEvent;
    unsigned short ppqn;
    unsigned long tempo;
    unsigned long usecPerTick;
    unsigned long timerRate;

    unsigned short loopCount;
    unsigned short loopToBeat, loopToTick, loopFromBeat, loopFromTick;

    unsigned short activeNotes[128];
    struct HangNote {
        unsigned char channel, note;
        unsigned long timeLeft;
    };
    HangNote hanging[32];
    int hangingCount;

    bool loadSong(const unsigned char *buf, unsigned long size);
    bool convertAD(const unsigned char *src, unsigned long size, unsigned char **out, unsigned long *outSize);
    void resetEngine();
    void startSong();
    void adlibWrite(int reg, int val);
    unsigned char adlibGet(int reg) const;
    void createLookup();
    int lookupVolume(int a, int b) const;
    int randomNr(int a);
    void onAdlibTimer();
    void onMusicTimer();
    bool parseHeader();
    bool readEvent();
    unsigned long readVLQ();
    unsigned char readByte();
    void processEvent(bool fire);
    void handleSysex(const unsigned char *msg, unsigned short len);
    void decodeSysex(const unsigned char *src, unsigned char *dst, int len);
    void midiMessage(unsigned char status, unsigned char p1, unsigned char p2);
    Part *getPart(unsigned char chan);
    Part *getActivePart(unsigned char chan);
    int allocateChannel(unsigned char pri);
    void releaseChannel(int idx);
    bool reassignChannelAndResume(int idx);
    void suspendPart(Part *part);
    void removeSuspendedPart(Part *part);
    void reallocateMidiChannels();
    bool clearToTransmit(Part *part);
    void partOff(Part *part, bool dropChannel);
    void partUninit(Part *part);
    void uninitParts();
    void partSetOnOff(Part *part, bool on);
    void partSetDetune(Part *part, signed char detune);
    void partApplyTranspose(Part *part);
    void setPlayerTranspose(unsigned char relative, signed char value);
    void maybeSetTranspose(const unsigned char *buf);
    void maybePartOnOff(const unsigned char *buf);
    void maybeSetVolume(const unsigned char *buf);
    bool trackHasPartAlloc() const;
    void sendInstrument(Part *part);
    void partSendAll(Part *part);
    void partNoteOn(Part *part, unsigned char note, unsigned char vel);
    void partNoteOff(Part *part, unsigned char note);
    void partVolume(Part *part);
    void retunePart(Part *part);
    void setSpeed(unsigned char spd);
    void setTempo(unsigned long tmp);
    bool jumpToTick(unsigned long tick);
    void maybeJump(unsigned char cmd, unsigned int trk, unsigned int beat, unsigned int tick);
    void hangActiveNotes(const unsigned short *saved, unsigned long oldTick,
                         unsigned long oldPos, unsigned char oldRunning);
    void addHangingNote(unsigned char chan, unsigned char note, unsigned long timeLeft);
    void updateHangingNotes();
    void turnOffPedals();
    void allNotesOff();

    void partProgramGM(AdlibPart *p, unsigned char program);
    void partCustomInstr(AdlibPart *p, const unsigned char *instr);
    void partControl(AdlibPart *p, unsigned char ctrl, unsigned char val);
    void partPitchBend(AdlibPart *p, short bend);
    void partKeyOn(AdlibPart *p, unsigned char note, unsigned char vel);
    void partKeyOff(AdlibPart *p, unsigned char note);
    Voice *allocateVoice(unsigned char pri);
    void linkVoice(AdlibPart *p, Voice *v);
    void voiceOff(Voice *v);
    void voiceKeyOn(Voice *v, const Instrument *instr, unsigned char note, unsigned char vel);
    void setupChannel(int chan, const Instrument *instr, unsigned char vol1, unsigned char vol2);
    void noteOnFreq(int chan, unsigned char note, int mod);
    void noteOnFreqEx(int chan, unsigned char note, int mod);
    void playNote(int chan, int note);
    void keyOff(int chan);
    void keyOnOff(int chan);
    void setParam(int channel, unsigned char param, int value);
    int getParamValue(int chan, unsigned char param);
    void initEnvelope(Voice *v, Envelope *env, EnvCtrl *ctl, unsigned char flags, const InstrExtra *ie);
    void setupEnvelope(Envelope *env);
    unsigned char envelopeTimer(Envelope *env, EnvCtrl *ctl);
    void incEnvelope(Voice *v, Envelope *env, EnvCtrl *ctl);
};

#endif
