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
 * sci.h - Sierra SCI AdLib player
 */

#ifndef H_ADPLUG_SCIPLAYER
#define H_ADPLUG_SCIPLAYER

#include <string>

#include "player.h"

class CsciPlayer: public CPlayer
{
public:
    static CPlayer *factory(Copl *newopl);

    CsciPlayer(Copl *newopl);
    ~CsciPlayer();

    bool load(const std::string &filename, const CFileProvider &fp);
    bool update();
    void rewind(int subsong);
    float getrefresh();

    std::string gettype();
    unsigned int getinstruments() { return (unsigned int)patchCount; }

private:
    enum {
        SCI_VERSION_NONE = 0,
        SCI_VERSION_0_EARLY,
        SCI_VERSION_0_LATE,
        SCI_VERSION_1
    };

    enum {
        kVoices = 9,
        kRhythmKeys = 62,
        kPatches = 190,
        kTrackChans = 32,
        kSci0Header = 0x21,
        kLeftChannel = 1,
        kRightChannel = 2
    };

    struct Operator {
        bool amplitudeMod, vibrato, envelopeType, kbScaleRate;
        unsigned char frequencyMult, kbScaleLevel, totalLevel;
        unsigned char attackRate, decayRate, sustainLevel, releaseRate, waveForm;
    };

    struct Patch {
        Operator op[2];
        unsigned char feedback;
        bool algorithm;
    };

    struct Channel {
        unsigned char patch, volume, pan, holdPedal, extraVoices;
        unsigned short pitchWheel;
        unsigned char lastVoice;
        bool enableVelocity;
        unsigned char voices, mappedVoices;
    };

    struct Voice {
        signed char channel, mappedChannel, note;
        int patch;
        unsigned char velocity;
        bool isSustained;
        unsigned short age;
    };

    struct SciChan {
        const unsigned char *data;
        unsigned int dataSize;
        unsigned int curPos;
        unsigned char number, poly, prio, flags, prev;
        long time;
    };

    struct ChanInfo {
        signed char prio, voices;
        bool dontRemap, dontMap;
        unsigned char mute;
    };

    struct ChanState {
        signed char modWheel, pan, patch, note, voices;
        bool sustain;
        short pitchWheel;
    };

    struct Event {
        const unsigned char *start;
        unsigned int delta;
        unsigned char event;
        unsigned char param1, param2;
        unsigned char metaType;
        const unsigned char *extData;
        unsigned int length;
    };

    unsigned char *songData;
    unsigned long songSize;
    unsigned char *payload;
    unsigned long payloadSize;
    int version;
    bool sci11;
    unsigned int headerSize;
    int patchCount;
    bool playing, songend, loopSeen, stereo, playSwitch, needsRemap;
    int masterVolume, songVolume;
    unsigned char numVoiceMax, playId;
    int lastDeviceChannel;

    Patch patches[kPatches];
    unsigned char rhythmKeyMap[kRhythmKeys];
    Channel channels[16];
    Voice voices[kVoices];
    unsigned char voiceQueue[kVoices];

    SciChan trackChans[kTrackChans];
    int trackChanCount;
    int digitalChannelNr;
    unsigned char sci0Header[kSci0Header];
    unsigned char *mixed;
    unsigned int mixedSize;
    unsigned int mixedCap;
    unsigned char usedMidi[16];
    int usedChannels[16];
    ChanInfo chanInfo[16];
    ChanState chanState[16];
    signed char channelRemap[16];
    unsigned char channelVolume[16];
    bool channelUsed[16];

    const unsigned char *playPos;
    unsigned char runningStatus;
    unsigned int playTick, lastEventTick, loopTick;
    unsigned int playTime, lastEventTime;
    unsigned int psecPerTick, timerRate;
    Event nextEvent;
    bool tracking;
    unsigned short activeNotes[128];
    unsigned char noteVelocity[16][128];

    bool loadSong(const unsigned char *buf, unsigned long size);
    bool loadPatches(const std::string &filename, const CFileProvider &fp);
    bool readWholeFile(const std::string &filename, const CFileProvider &fp,
                       unsigned char **buf, unsigned long *size);
    std::string siblingPath(const std::string &filename, const char *name) const;
    bool detectAndParse();
    bool parseSci1();
    bool parseSci0(int ver);
    int midiScore(const unsigned char *data, unsigned long size) const;
    int channelFilterMask() const;
    bool selectAdlibTrack();
    void resetDriver();
    void openDriver();
    void startSong();
    void allNotesOff();
    void restoreActiveNotes();

    void mixedClear();
    bool mixedPush(unsigned char value);
    void midiFilterChannels(int channelMask);
    void midiMixChannels();
    unsigned char midiGetNextChannel(long ticker);
    void resetStateTracking();
    void sendInitCommands();
    void initTrack();
    void remapChannels();
    void remapChannel(int channel, int devChannel);

    bool parseNextEvent();
    bool processEvent(bool fireEvents);
    bool jumpToTick(unsigned int tick);
    void sendToDriver(unsigned int midi);
    void sendToDriver(unsigned char status, unsigned char firstOp, unsigned char secondOp);
    void sendToDriverRaw(unsigned int midi);
    void trackState(unsigned int midi);
    unsigned int readVLQ(const unsigned char *&pos, const unsigned char *end) const;

    void driverSend(unsigned int b);
    void noteOn(int channel, int note, int velocity);
    void noteOff(int channel, int note);
    void voiceOn(int voice, int note, int velocity);
    void voiceOff(int voice);
    void setPatch(int voice, int patch);
    void setNote(int voice, int note, bool key);
    void setVelocity(int voice);
    void setOperatorRegs(int oper, const Operator &op);
    void setRegister(int reg, int value, int chips = kLeftChannel | kRightChannel);
    void setVelocityReg(int regOffset, int velocity, int kbScaleLevel, int pan);
    int calcVelocity(int voice, int op);
    void renewNotes(int channel, bool key);
    int findVoice(int channel);
    int findVoiceLateSci11(int channel);
    void voiceMapping(int channel, int count);
    void assignVoices(int channel, int count);
    void releaseVoices(int channel, int count);
    void donateVoices();
    void queueMoveToBack(int voice);
    void loadInstrument(const unsigned char *ins);
    void ageVoices();
};

#endif
