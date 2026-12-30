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
 * sci.cpp - Sierra SCI AdLib player
 *
 * Accepts extracted SCI sound resources:
 *   - SCI0 early (17-byte header)
 *   - SCI0 late (33-byte header)
 *   - SCI1 / SCI1.1 / SCI2 track tables (AdLib type 0)
 * Resource dumps that still start with 84 00 are accepted.
 *
 * Companion patch bank:
 *   - xxxpatch.003 or XXXPATCH.003 next to xxxNAME.sci
 *   - or patch.003 / PATCH.003 in the same directory
 *
 * The replayer is based on the SCI sound stack from
 * https://github.com/scummvm/scummvm
 *
 * Differences from ScummVM's SCI player:
 *   - One song, AdLib only. Digital samples, MT-32/GM tracks, in-game
 *     SFX+music mixing, and script signals/cues/hold are omitted.
 *   - Stereo Dual OPL2/OPL3 panning is used only when Copl is Dual OPL2
 *     or OPL3. Mono OPL2 is the default.
 *   - A loop jump sets songend and update() returns false, so songlength()
 *     stops at the loop point. The jump itself remains, so playback can loop.
 *     Songs loop only when they contain a CF 7F or CC 0x52 marker.
 */

#include <cctype>
#include <cstring>
#include <cstdlib>

#include "sci.h"
#include "debug.h"

static const unsigned char kRegisterOffset[9] = {
    0x00, 0x01, 0x02, 0x08, 0x09, 0x0A, 0x10, 0x11, 0x12
};

static const unsigned char kVelocityMap1[64] = {
    0x00, 0x0c, 0x0d, 0x0e, 0x0f, 0x11, 0x12, 0x13,
    0x14, 0x16, 0x17, 0x18, 0x1a, 0x1b, 0x1c, 0x1d,
    0x1f, 0x20, 0x21, 0x22, 0x23, 0x24, 0x25, 0x26,
    0x27, 0x28, 0x29, 0x2a, 0x2b, 0x2d, 0x2d, 0x2e,
    0x2f, 0x30, 0x31, 0x32, 0x32, 0x33, 0x34, 0x34,
    0x35, 0x36, 0x36, 0x37, 0x38, 0x38, 0x39, 0x3a,
    0x3b, 0x3b, 0x3b, 0x3c, 0x3c, 0x3c, 0x3d, 0x3d,
    0x3d, 0x3e, 0x3e, 0x3e, 0x3e, 0x3f, 0x3f, 0x3f
};

static const unsigned char kVelocityMap2[64] = {
    0x00, 0x14, 0x15, 0x16, 0x17, 0x18, 0x19, 0x1a,
    0x1b, 0x1c, 0x1d, 0x1e, 0x1f, 0x20, 0x21, 0x21,
    0x22, 0x23, 0x24, 0x25, 0x26, 0x27, 0x28, 0x29,
    0x2a, 0x2b, 0x2c, 0x2d, 0x2e, 0x2f, 0x2f, 0x30,
    0x31, 0x32, 0x32, 0x33, 0x34, 0x34, 0x35, 0x36,
    0x36, 0x37, 0x38, 0x38, 0x39, 0x39, 0x3a, 0x3a,
    0x3b, 0x3b, 0x3b, 0x3c, 0x3c, 0x3c, 0x3d, 0x3d,
    0x3d, 0x3e, 0x3e, 0x3e, 0x3e, 0x3f, 0x3f, 0x3f
};

static const int kAdlibFreq[48] = {
    0x157, 0x15c, 0x161, 0x166, 0x16b, 0x171, 0x176, 0x17b,
    0x181, 0x186, 0x18c, 0x192, 0x198, 0x19e, 0x1a4, 0x1aa,
    0x1b0, 0x1b6, 0x1bd, 0x1c3, 0x1ca, 0x1d0, 0x1d7, 0x1de,
    0x1e5, 0x1ec, 0x1f3, 0x1fa, 0x202, 0x209, 0x211, 0x218,
    0x220, 0x228, 0x230, 0x238, 0x241, 0x249, 0x252, 0x25a,
    0x263, 0x26c, 0x275, 0x27e, 0x287, 0x290, 0x29a, 0x2a4
};

static const int kMidiParams[8] = { 2, 2, 2, 2, 1, 1, 2, 0 };

static int clipi(int v, int lo, int hi)
{
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

static unsigned short u16le(const unsigned char *p)
{
    return (unsigned short)(p[0] | (p[1] << 8));
}

CPlayer *CsciPlayer::factory(Copl *newopl)
{
    return new CsciPlayer(newopl);
}

CsciPlayer::CsciPlayer(Copl *newopl)
    : CPlayer(newopl), songData(0), songSize(0), payload(0), payloadSize(0),
      version(SCI_VERSION_NONE), sci11(false), headerSize(0), patchCount(0),
      playing(false), songend(false), loopSeen(false), stereo(false), playSwitch(true), needsRemap(false),
      masterVolume(15), songVolume(127), numVoiceMax(kVoices), playId(0),
      lastDeviceChannel(15), trackChanCount(0), digitalChannelNr(-1),
      mixed(0), mixedSize(0), mixedCap(0), playPos(0), runningStatus(0),
      playTick(0), lastEventTick(0), loopTick(0), playTime(0), lastEventTime(0),
      psecPerTick(16667), timerRate(4000), tracking(false)
{
    memset(usedMidi, 0xff, sizeof(usedMidi));
    memset(activeNotes, 0, sizeof(activeNotes));
    memset(noteVelocity, 0, sizeof(noteVelocity));
    memset(&nextEvent, 0, sizeof(nextEvent));
}

CsciPlayer::~CsciPlayer()
{
    delete [] songData;
    free(mixed);
}

bool CsciPlayer::readWholeFile(const std::string &filename, const CFileProvider &fp,
                               unsigned char **buf, unsigned long *size)
{
    binistream *f = fp.open(filename);
    if (!f)
        return false;
    *size = fp.filesize(f);
    if (*size == 0) {
        fp.close(f);
        return false;
    }
    *buf = new unsigned char[*size];
    f->readString((char *)*buf, *size);
    fp.close(f);
    return true;
}

std::string CsciPlayer::siblingPath(const std::string &filename, const char *name) const
{
    std::string path = filename;
    std::string::size_type slash = path.find_last_of("/\\");
    if (slash == std::string::npos)
        return std::string(name);
    return path.substr(0, slash + 1) + name;
}

bool CsciPlayer::loadPatches(const std::string &filename, const CFileProvider &fp)
{
    unsigned char *buf = 0;
    unsigned long size = 0;
    std::string::size_type slash = filename.find_last_of("/\\");
    std::string base = (slash == std::string::npos) ? filename : filename.substr(slash + 1);
    std::string prefix;

    /* Legacy AdPlug naming: xxxNAME.sci loads xxxpatch.003. */
    if (base.size() > 3)
        prefix = siblingPath(filename, (base.substr(0, 3) + "patch.003").c_str());

    bool loaded = prefix.size() && readWholeFile(prefix, fp, &buf, &size);
    if (!loaded && base.size() > 3) {
        /* Case-sensitive filesystems may store the bank as XXXPATCH.003. */
        std::string patchName = base.substr(0, 3) + "patch.003";
        std::string upperName = patchName;
        for (size_t i = 0; i < upperName.size(); i++)
            upperName[i] = (char)toupper((unsigned char)upperName[i]);
        if (upperName != patchName)
            loaded = readWholeFile(siblingPath(filename, upperName.c_str()), fp, &buf, &size);
    }
    if (!loaded &&
        !readWholeFile(siblingPath(filename, "patch.003"), fp, &buf, &size) &&
        !readWholeFile(siblingPath(filename, "PATCH.003"), fp, &buf, &size))
        return false;

    const unsigned char *data = buf;
    unsigned long dataSize = size;
    if (dataSize >= 2 && data[0] == 0x89 && data[1] == 0x00) {
        data += 2;
        dataSize -= 2;
    }

    patchCount = 0;
    memset(rhythmKeyMap, 0, sizeof(rhythmKeyMap));
    sci11 = false;

    if (dataSize != 1344 && dataSize != 2690 && dataSize != 5382) {
        delete [] buf;
        return false;
    }

    for (int i = 0; i < 48; i++)
        loadInstrument(data + 28 * i);

    if (dataSize == 1344) {
        unsigned char dummy[28];
        memset(dummy, 0, sizeof(dummy));
        for (int i = 0; i < 48; i++)
            loadInstrument(dummy);
    } else if (dataSize == 2690) {
        for (int i = 48; i < 96; i++)
            loadInstrument(data + 2 + 28 * i);
    } else {
        for (int i = 48; i < 190; i++)
            loadInstrument(data + 28 * i);
        memcpy(rhythmKeyMap, data + 5320, kRhythmKeys);
        sci11 = true;
    }

    delete [] buf;
    return patchCount > 0;
}

void CsciPlayer::loadInstrument(const unsigned char *ins)
{
    Patch patch;
    for (int i = 0; i < 2; i++) {
        const unsigned char *op = ins + i * 13;
        patch.op[i].kbScaleLevel = op[0] & 0x3;
        patch.op[i].frequencyMult = op[1] & 0xf;
        patch.op[i].attackRate = op[3] & 0xf;
        patch.op[i].sustainLevel = op[4] & 0xf;
        patch.op[i].envelopeType = op[5] != 0;
        patch.op[i].decayRate = op[6] & 0xf;
        patch.op[i].releaseRate = op[7] & 0xf;
        patch.op[i].totalLevel = op[8] & 0x3f;
        patch.op[i].amplitudeMod = op[9] != 0;
        patch.op[i].vibrato = op[10] != 0;
        patch.op[i].kbScaleRate = op[11] != 0;
    }
    patch.op[0].waveForm = ins[26] & 0x3;
    patch.op[1].waveForm = ins[27] & 0x3;
    patch.feedback = ins[2] & 0x7;
    patch.algorithm = !ins[12];
    if (patchCount < kPatches)
        patches[patchCount++] = patch;
}

int CsciPlayer::midiScore(const unsigned char *data, unsigned long size) const
{
    unsigned long i = 0;
    int events = 0, notes = 0;
    unsigned char running = 0;

    while (i < size && events < 80) {
        unsigned char delta = data[i++];
        if (delta == 0xFC)
            return events + notes;
        if (delta == 0xF8)
            continue;
        if (i >= size)
            return -1;
        unsigned char b = data[i++];
        bool status = false;
        if (b & 0x80) {
            running = b;
            status = true;
        } else if (!running) {
            return -1;
        } else {
            b = running;
        }
        if (b == 0xFC)
            return events + notes;
        if (b == 0xF0) {
            while (i < size && data[i] != 0xF7)
                i++;
            if (i >= size)
                return -1;
            i++;
            events++;
            continue;
        }
        int cmd = b >> 4;
        if (cmd < 8 || cmd > 14)
            return -1;
        int params = kMidiParams[cmd - 8];
        int need = status ? params : params - 1;
        if (need < 0)
            need = 0;
        if (!status && (data[i - 1] & 0x80))
            return -1;
        if (i + (unsigned long)need > size)
            return -1;
        for (int k = 0; k < need; k++) {
            if (data[i + k] & 0x80)
                return -1;
        }
        i += need;
        events++;
        if (cmd == 9)
            notes++;
    }
    return (events >= 4) ? events + notes : -1;
}

bool CsciPlayer::parseSci1()
{
    unsigned long pos = 0;
    int tracks = 0;
    bool haveAdlib = false;

    if (payloadSize < 2)
        return false;

    while (pos < payloadSize) {
        unsigned char type = payload[pos++];
        if (type == 0xFF)
            break;

        /* SCI1.1 digital track: priority plus five bytes, then 0xFF. */
        if (type == 0xF0) {
            if (pos + 7 > payloadSize)
                return false;
            pos += 6;
            if (payload[pos] != 0xFF)
                return false;
            pos++;
            tracks++;
            if (tracks > 16)
                return false;
            continue;
        }

        int channelCount = 0;
        while (pos < payloadSize) {
            if (payload[pos] == 0xFF) {
                pos++;
                break;
            }
            if (pos + 6 > payloadSize)
                return false;
            unsigned short off = u16le(payload + pos + 2);
            unsigned short sz = u16le(payload + pos + 4);
            if (off >= payloadSize || (unsigned long)off + sz > payloadSize)
                return false;
            pos += 6;
            channelCount++;
            if (channelCount > 32)
                return false;
        }
        if (pos > payloadSize)
            return false;
        if (type == 0)
            haveAdlib = true;
        tracks++;
        if (tracks > 16)
            return false;
        if (pos == 0 || payload[pos - 1] != 0xFF)
            return false;
    }

    if (!tracks || pos == 0 || pos > payloadSize || payload[pos - 1] != 0xFF)
        return false;

    /* Channel data must live after the track table and look like MIDI. */
    unsigned long tableEnd = pos;
    pos = 0;
    bool sawChannel = false;
    while (pos < tableEnd) {
        unsigned char type = payload[pos++];
        if (type == 0xFF)
            break;
        if (type == 0xF0) {
            if (pos + 7 > tableEnd)
                return false;
            pos += 6;
            if (payload[pos] != 0xFF)
                return false;
            pos++;
            continue;
        }
        while (pos < tableEnd && payload[pos] != 0xFF) {
            if (pos + 6 > tableEnd)
                return false;
            unsigned short off = u16le(payload + pos + 2);
            unsigned short sz = u16le(payload + pos + 4);
            pos += 6;
            if (sz < 2 || off < tableEnd)
                return false;
            if ((unsigned long)off >= payloadSize ||
                (unsigned long)off + (unsigned long)sz > payloadSize)
                return false;
            unsigned char number = payload[off];
            if (number != 0xFE && type == 0) {
                if (midiScore(payload + off + 2, sz - 2) < 0)
                    return false;
            }
            sawChannel = true;
        }
        if (pos < tableEnd && payload[pos] == 0xFF)
            pos++;
    }

    return sawChannel && haveAdlib;
}

bool CsciPlayer::selectAdlibTrack()
{
    unsigned long pos = 0;
    trackChanCount = 0;
    digitalChannelNr = -1;
    headerSize = 0;

    while (pos < payloadSize) {
        unsigned char type = payload[pos++];
        if (type == 0xFF)
            break;

        SciChan chans[kTrackChans];
        int chanCount = 0;
        int digital = -1;
        while (pos < payloadSize && payload[pos] != 0xFF) {
            if (pos + 6 > payloadSize)
                return false;
            unsigned short off = u16le(payload + pos + 2);
            unsigned short sz = u16le(payload + pos + 4);
            pos += 6;
            if (sz == 0 || off >= payloadSize)
                continue;
            if ((unsigned long)off + sz > payloadSize)
                sz = (unsigned short)(payloadSize - off);
            if (sz < 2)
                continue;
            if (chanCount >= kTrackChans)
                return false;

            SciChan ch;
            ch.data = 0;
            ch.dataSize = 0;
            ch.curPos = 0;
            ch.prev = 0;
            ch.time = 0;
            ch.number = payload[off];
            ch.poly = payload[off + 1] & 0x0F;
            ch.prio = payload[off + 1] >> 4;
            ch.flags = 0;
            const unsigned char *cd = payload + off + 2;
            unsigned int csz = sz - 2;
            if (ch.number == 0xFE) {
                digital = chanCount;
                if (csz < 8)
                    continue;
                cd += 8;
                csz -= 8;
            } else {
                ch.flags = ch.number >> 4;
                ch.number &= 0x0F;
            }
            ch.data = cd;
            ch.dataSize = csz;
            chans[chanCount++] = ch;
        }
        if (pos < payloadSize && payload[pos] == 0xFF)
            pos++;

        if (type == 0xF0)
            continue;
        if (type == 0 && chanCount > 0) {
            trackChanCount = chanCount;
            for (int i = 0; i < chanCount; i++)
                trackChans[i] = chans[i];
            digitalChannelNr = digital;
            return true;
        }
    }
    return false;
}

bool CsciPlayer::parseSci0(int ver)
{
    headerSize = (ver == SCI_VERSION_0_EARLY) ? 0x11 : 0x21;
    if (payloadSize <= headerSize)
        return false;
    if (midiScore(payload + headerSize, payloadSize - headerSize) < 0)
        return false;

    version = ver;
    memcpy(sci0Header, payload, headerSize);
    trackChanCount = 0;
    digitalChannelNr = -1;

    SciChan ch;
    ch.data = 0;
    ch.dataSize = 0;
    ch.curPos = 0;
    ch.prev = 0;
    ch.time = 0;
    ch.number = 0;
    ch.poly = 0;
    ch.prio = 0;
    ch.flags = 2;
    const unsigned char *midi = payload + headerSize;
    unsigned long midiSize = payloadSize - headerSize;

    if (payload[0] == 2) {
        unsigned long i = 0;
        while (i < midiSize && midi[i] != 0xFC)
            i++;
        while (i < midiSize && midi[i] == 0xFC)
            i++;
        if (i < midiSize) {
            ch.data = midi;
            ch.dataSize = (unsigned int)i;
            trackChans[trackChanCount++] = ch;
            SciChan sample;
            sample.data = midi + i;
            sample.dataSize = (unsigned int)(midiSize - i);
            sample.curPos = 0;
            sample.prev = 0;
            sample.time = 0;
            sample.number = 0xFE;
            sample.poly = sample.prio = sample.flags = 0;
            trackChans[trackChanCount++] = sample;
            digitalChannelNr = 1;
            return true;
        }
    }

    ch.data = midi;
    ch.dataSize = (unsigned int)midiSize;
    trackChans[trackChanCount++] = ch;
    return true;
}

int CsciPlayer::channelFilterMask() const
{
    if (version > SCI_VERSION_0_LATE || headerSize == 0)
        return 0;

    int channelMask = 0;
    unsigned int pos = 1;
    int hardwareMask = playId;

    for (int channelNr = 0; channelNr < 16; channelNr++) {
        unsigned char flags;
        channelMask >>= 1;
        if (version == SCI_VERSION_0_EARLY) {
            flags = sci0Header[pos++] & 0x7;
        } else {
            pos++;
            flags = sci0Header[pos++];
        }

        bool play;
        if (channelNr == 15)
            play = true;
        else if (channelNr == 9)
            play = (flags & hardwareMask) != 0;
        else
            play = (flags & hardwareMask) != 0;

        if (play)
            channelMask |= 0x8000;
    }
    return channelMask;
}

bool CsciPlayer::detectAndParse()
{
    version = SCI_VERSION_NONE;
    trackChanCount = 0;
    headerSize = 0;
    digitalChannelNr = -1;

    if (parseSci1() && selectAdlibTrack()) {
        version = SCI_VERSION_1;
        return true;
    }

    int late = -1, early = -1;
    if (payloadSize > 0x21)
        late = midiScore(payload + 0x21, payloadSize - 0x21);
    if (payloadSize > 0x11)
        early = midiScore(payload + 0x11, payloadSize - 0x11);

    if (late >= 0 && late >= early)
        return parseSci0(SCI_VERSION_0_LATE);
    if (early >= 0)
        return parseSci0(SCI_VERSION_0_EARLY);
    return false;
}

bool CsciPlayer::loadSong(const unsigned char *buf, unsigned long size)
{
    if (size < 4)
        return false;

    delete [] songData;
    songData = new unsigned char[size];
    memcpy(songData, buf, size);
    songSize = size;

    if (songSize >= 2 && songData[0] == 0x84 && songData[1] == 0x00) {
        payload = songData + 2;
        payloadSize = songSize - 2;
    } else {
        payload = songData;
        payloadSize = songSize;
    }

    return detectAndParse();
}

bool CsciPlayer::load(const std::string &filename, const CFileProvider &fp)
{
    unsigned char *buf = 0;
    unsigned long size = 0;

    if (!readWholeFile(filename, fp, &buf, &size))
        return false;
    if (!loadPatches(filename, fp) || !loadSong(buf, size)) {
        delete [] buf;
        return false;
    }
    delete [] buf;
    rewind(0);
    return true;
}

void CsciPlayer::resetDriver()
{
    int i;
    playSwitch = true;
    masterVolume = 15;
    stereo = (opl->gettype() != Copl::TYPE_OPL2);
    numVoiceMax = (version == SCI_VERSION_0_EARLY) ? 8 : kVoices;
    if (version == SCI_VERSION_0_EARLY)
        playId = 0x09;
    else if (version == SCI_VERSION_0_LATE)
        playId = 0x04;
    else
        playId = 0x00;
    lastDeviceChannel = sci11 ? 8 : 15;

    for (i = 0; i < kVoices; i++) {
        voices[i].channel = voices[i].mappedChannel = voices[i].note = -1;
        voices[i].patch = -1;
        voices[i].velocity = 0;
        voices[i].isSustained = false;
        voices[i].age = 0;
        voiceQueue[i] = (unsigned char)i;
    }
    for (i = 0; i < 16; i++) {
        channels[i].patch = 0;
        channels[i].volume = 63;
        channels[i].pan = 64;
        channels[i].holdPedal = 0;
        channels[i].extraVoices = 0;
        channels[i].pitchWheel = 8192;
        channels[i].lastVoice = 0;
        channels[i].enableVelocity = false;
        channels[i].voices = 0;
        channels[i].mappedVoices = 0;
    }
}

void CsciPlayer::openDriver()
{
    opl->init();
    setRegister(0xBD, 0);
    setRegister(0x08, 0);
    setRegister(0x01, 0x20);
}

void CsciPlayer::setRegister(int reg, int value, int chips)
{
    if (chips & kLeftChannel) {
        if (stereo)
            opl->setchip(0);
        opl->write(reg, value);
    }
    if (stereo && (chips & kRightChannel)) {
        opl->setchip(1);
        opl->write(reg, value);
        opl->setchip(0);
    }
}

void CsciPlayer::setOperatorRegs(int oper, const Operator &op)
{
    setRegister(0x40 + oper, (op.kbScaleLevel << 6) | op.totalLevel);
    setRegister(0x60 + oper, (op.attackRate << 4) | op.decayRate);
    setRegister(0x80 + oper, (op.sustainLevel << 4) | op.releaseRate);
    setRegister(0x20 + oper, (op.amplitudeMod << 7) | (op.vibrato << 6) |
                (op.envelopeType << 5) | (op.kbScaleRate << 4) | op.frequencyMult);
    setRegister(0xE0 + oper, op.waveForm);
}

void CsciPlayer::setPatch(int voice, int patch)
{
    if (patch < 0 || patch >= patchCount)
        patch = 0;
    voices[voice].patch = patch;
    setOperatorRegs(kRegisterOffset[voice], patches[patch].op[0]);
    setOperatorRegs(kRegisterOffset[voice] + 3, patches[patch].op[1]);
    unsigned char algorithm = patches[patch].algorithm ? 1 : 0;
    setRegister(0xC0 + voice, (patches[patch].feedback << 1) | algorithm);
}

int CsciPlayer::calcVelocity(int voice, int op)
{
    if (version <= SCI_VERSION_0_LATE) {
        int velocity = masterVolume;
        if (velocity > 0)
            velocity += 3;
        if (velocity > 15)
            velocity = 15;
        int insVelocity;
        if (channels[voices[voice].channel].enableVelocity)
            insVelocity = voices[voice].velocity;
        else
            insVelocity = 63 - patches[voices[voice].patch].op[op].totalLevel;
        return velocity * insVelocity / 15;
    }

    const Operator &oper = patches[voices[voice].patch].op[op];
    int velocity = channels[voices[voice].channel].volume + 1;
    velocity = velocity * (kVelocityMap1[voices[voice].velocity] + 1) / 64;
    velocity = velocity * (masterVolume + 1) / 16;
    if (--velocity < 0)
        velocity = 0;
    return kVelocityMap2[velocity] * (63 - oper.totalLevel) / 63;
}

void CsciPlayer::setVelocityReg(int regOffset, int velocity, int kbScaleLevel, int pan)
{
    if (!playSwitch)
        velocity = 0;

    if (stereo) {
        int velLeft = velocity;
        int velRight = velocity;
        if (pan > 0x40)
            velLeft = velLeft * (0x7f - pan) / 0x3f;
        else if (pan < 0x40)
            velRight = velRight * pan / 0x40;
        setRegister(0x40 + regOffset, (kbScaleLevel << 6) | (63 - velLeft), kLeftChannel);
        setRegister(0x40 + regOffset, (kbScaleLevel << 6) | (63 - velRight), kRightChannel);
    } else {
        setRegister(0x40 + regOffset, (kbScaleLevel << 6) | (63 - velocity));
    }
}

void CsciPlayer::setVelocity(int voice)
{
    if (voices[voice].patch < 0 || voices[voice].patch >= patchCount)
        return;
    Patch &patch = patches[voices[voice].patch];
    int pan = channels[voices[voice].channel].pan;
    setVelocityReg(kRegisterOffset[voice] + 3, calcVelocity(voice, 1),
                   patch.op[1].kbScaleLevel, pan);
    if (patch.algorithm)
        setVelocityReg(kRegisterOffset[voice], calcVelocity(voice, 0),
                       patch.op[0].kbScaleLevel, pan);
}

void CsciPlayer::setNote(int voice, int note, bool key)
{
    int channel = voices[voice].channel;
    int playNote = note;
    if (channel == 9 && sci11)
        playNote = rhythmKeyMap[clipi(note, 27, 88) - 27];

    /* Keep the MIDI note so note-off and retrigger still match. */
    voices[voice].note = (signed char)note;

    int index = playNote << 2;
    unsigned short pitchWheel = channels[channel].pitchWheel;
    int sign;

    if (pitchWheel == 0x2000) {
        pitchWheel = 0;
        sign = 0;
    } else if (pitchWheel > 0x2000) {
        pitchWheel -= 0x2000;
        sign = 1;
    } else {
        pitchWheel = 0x2000 - pitchWheel;
        sign = -1;
    }

    pitchWheel /= 171;
    if (sign == 1)
        index += pitchWheel;
    else
        index -= pitchWheel;

    if (index > 0x1fc)
        index = 0x1fc;
    if (index < 0)
        index = 0;

    int freq = kAdlibFreq[index % 48];
    setRegister(0xA0 + voice, freq & 0xff);

    int oct = index / 48;
    if (oct > 0)
        --oct;
    if (oct > 7)
        oct = 7;

    setRegister(0xB0 + voice, (key << 5) | (oct << 2) | (freq >> 8));
    setVelocity(voice);
}

void CsciPlayer::queueMoveToBack(int voice)
{
    for (int i = 0; i < kVoices; i++) {
        if (voiceQueue[i] == voice) {
            if (i + 1 < kVoices)
                memmove(voiceQueue + i, voiceQueue + i + 1, kVoices - i - 1);
            voiceQueue[kVoices - 1] = (unsigned char)voice;
            return;
        }
    }
}

void CsciPlayer::voiceOn(int voice, int note, int velocity)
{
    int channel = voices[voice].channel;
    int patch = channels[channel].patch;

    voices[voice].age = 0;
    channels[channel].voices++;
    queueMoveToBack(voice);

    if (channel == 9 && sci11)
        patch = clipi(note, 27, 88) + 101;

    if (patch != voices[voice].patch && playSwitch)
        setPatch(voice, patch);

    voices[voice].velocity = (unsigned char)velocity;
    setNote(voice, note, true);
}

void CsciPlayer::voiceOff(int voice)
{
    int channel = voices[voice].channel;
    voices[voice].isSustained = false;
    if (voices[voice].note >= 0)
        setNote(voice, voices[voice].note, 0);
    voices[voice].note = -1;
    voices[voice].age = 0;
    queueMoveToBack(voice);
    if (channel >= 0 && channels[channel].voices)
        channels[channel].voices--;
}

int CsciPlayer::findVoice(int channel)
{
    int voice = -1;
    int oldestVoice = -1;
    unsigned int oldestAge = 0;

    for (int i = 0; i < kVoices; i++) {
        int v = (channels[channel].lastVoice + i + 1) % kVoices;
        if (voices[v].mappedChannel == channel) {
            if (voices[v].note == -1) {
                voice = v;
                voices[voice].channel = (signed char)channel;
                break;
            }
            if (voices[v].age >= oldestAge) {
                oldestAge = voices[v].age;
                oldestVoice = v;
            }
        }
    }

    if (voice == -1) {
        if (!oldestAge)
            return -1;
        voiceOff(oldestVoice);
        voice = oldestVoice;
        voices[voice].channel = (signed char)channel;
    }

    channels[channel].lastVoice = (unsigned char)voice;
    return voice;
}

int CsciPlayer::findVoiceLateSci11(int channel)
{
    for (int n = 0; n < kVoices; n++) {
        int voice = voiceQueue[n];
        if (voices[voice].note == -1 && voices[voice].patch == channels[channel].patch) {
            voices[voice].channel = (signed char)channel;
            return voice;
        }
    }
    for (int n = 0; n < kVoices; n++) {
        int voice = voiceQueue[n];
        if (voices[voice].note == -1) {
            voices[voice].channel = (signed char)channel;
            return voice;
        }
    }

    int maxExceed = 0, maxExceedChan = 0;
    for (int i = 0; i < 16; i++) {
        if (channels[i].voices > channels[i].mappedVoices) {
            int exceed = channels[i].voices - channels[i].mappedVoices;
            if (exceed > maxExceed) {
                maxExceed = exceed;
                maxExceedChan = i;
            }
        }
    }

    int stopChan = (maxExceed > 0) ? maxExceedChan : channel;
    for (int n = 0; n < kVoices; n++) {
        int voice = voiceQueue[n];
        if (voices[voice].channel == stopChan) {
            voiceOff(voice);
            voices[voice].channel = (signed char)channel;
            return voice;
        }
    }
    return -1;
}

void CsciPlayer::assignVoices(int channel, int count)
{
    if (count <= 0)
        return;
    for (int i = 0; i < numVoiceMax; i++) {
        if (voices[i].mappedChannel == -1) {
            if (voices[i].note != -1)
                voiceOff(i);
            voices[i].mappedChannel = (signed char)channel;
            channels[channel].mappedVoices++;
            if (--count == 0)
                return;
        }
    }
    if (version > SCI_VERSION_0_LATE)
        channels[channel].extraVoices += (unsigned char)count;
}

void CsciPlayer::releaseVoices(int channel, int count)
{
    if (channels[channel].extraVoices >= count) {
        channels[channel].extraVoices -= (unsigned char)count;
        return;
    }
    count -= channels[channel].extraVoices;
    channels[channel].extraVoices = 0;

    for (int i = 0; i < numVoiceMax; i++) {
        if (voices[i].mappedChannel == channel && voices[i].note == -1) {
            voices[i].mappedChannel = -1;
            if (channels[channel].mappedVoices)
                channels[channel].mappedVoices--;
            if (--count == 0)
                return;
        }
    }
    for (int i = 0; i < numVoiceMax; i++) {
        if (voices[i].mappedChannel == channel) {
            if (voices[i].note != -1)
                voiceOff(i);
            voices[i].mappedChannel = -1;
            if (channels[channel].mappedVoices)
                channels[channel].mappedVoices--;
            if (--count == 0)
                return;
        }
    }
}

void CsciPlayer::donateVoices()
{
    if (version <= SCI_VERSION_0_LATE)
        return;
    int freeVoices = 0;
    for (int i = 0; i < kVoices; i++) {
        if (voices[i].mappedChannel == -1)
            freeVoices++;
    }
    if (!freeVoices)
        return;
    for (int i = 0; i < 16; i++) {
        if (channels[i].extraVoices >= freeVoices) {
            assignVoices(i, freeVoices);
            channels[i].extraVoices -= (unsigned char)freeVoices;
            return;
        } else if (channels[i].extraVoices > 0) {
            assignVoices(i, channels[i].extraVoices);
            freeVoices -= channels[i].extraVoices;
            channels[i].extraVoices = 0;
        }
    }
}

void CsciPlayer::voiceMapping(int channel, int count)
{
    int curVoices = 0;
    for (int i = 0; i < numVoiceMax; i++) {
        if (voices[i].mappedChannel == channel)
            curVoices++;
    }
    curVoices += channels[channel].extraVoices;
    if (curVoices < count)
        assignVoices(channel, count - curVoices);
    else if (curVoices > count) {
        releaseVoices(channel, curVoices - count);
        donateVoices();
    }
}

void CsciPlayer::renewNotes(int channel, bool key)
{
    for (int i = 0; i < kVoices; i++) {
        if ((channel == -1 || voices[i].channel == channel) && voices[i].note != -1)
            setNote(i, voices[i].note, key);
    }
}

void CsciPlayer::noteOn(int channel, int note, int velocity)
{
    if (velocity == 0) {
        noteOff(channel, note);
        return;
    }
    velocity >>= 1;
    if (note < 12 || note > 107)
        return;

    for (int i = 0; i < kVoices; i++) {
        if (voices[i].channel == channel && voices[i].note == note) {
            voiceOff(i);
            voiceOn(i, note, velocity);
            return;
        }
    }

    int voice = sci11 ? findVoiceLateSci11(channel) : findVoice(channel);
    if (voice == -1)
        return;
    voiceOn(voice, note, velocity);
}

void CsciPlayer::noteOff(int channel, int note)
{
    for (int i = 0; i < kVoices; i++) {
        if (voices[i].channel == channel && voices[i].note == note) {
            if (channels[channel].holdPedal)
                voices[i].isSustained = true;
            else
                voiceOff(i);
            return;
        }
    }
}

void CsciPlayer::driverSend(unsigned int b)
{
    unsigned char command = b & 0xf0;
    unsigned char channel = b & 0xf;
    unsigned char op1 = (b >> 8) & 0xff;
    unsigned char op2 = (b >> 16) & 0xff;

    switch (command) {
    case 0x80:
        noteOff(channel, op1);
        break;
    case 0x90:
        noteOn(channel, op1, op2);
        break;
    case 0xb0:
        switch (op1) {
        case 0x07:
            channels[channel].volume = op2 >> 1;
            renewNotes(channel, true);
            break;
        case 0x0a:
            channels[channel].pan = op2;
            renewNotes(channel, true);
            break;
        case 0x40:
            channels[channel].holdPedal = op2;
            if (op2 == 0) {
                for (int i = 0; i < kVoices; i++) {
                    if (voices[i].channel == channel && voices[i].isSustained)
                        voiceOff(i);
                }
            }
            break;
        case 0x4b:
            voiceMapping(channel, op2);
            break;
        case 0x4e:
            channels[channel].enableVelocity = op2 != 0;
            break;
        case 0x7b:
            for (int i = 0; i < kVoices; i++) {
                if (voices[i].channel == channel && voices[i].note != -1)
                    voiceOff(i);
            }
            break;
        default:
            break;
        }
        break;
    case 0xc0:
        channels[channel].patch = op1;
        break;
    case 0xe0:
        channels[channel].pitchWheel = (op1 & 0x7f) | ((op2 & 0x7f) << 7);
        renewNotes(channel, true);
        break;
    default:
        break;
    }
}

void CsciPlayer::initTrack()
{
    if (version > SCI_VERSION_0_LATE || headerSize == 0)
        return;

    unsigned int readPos = 0;
    unsigned char caps = sci0Header[readPos++];
    if (caps != 0 && (version == SCI_VERSION_0_EARLY || caps != 2))
        return;

    for (int i = 0; i < kVoices; i++) {
        voices[i].channel = voices[i].mappedChannel = voices[i].note = -1;
        voices[i].isSustained = false;
        voices[i].patch = 13;
        voices[i].velocity = 0;
        voices[i].age = 0;
    }

    int numVoices = 0;
    for (int i = 0; i < 16; i++) {
        channels[i].patch = 13;
        channels[i].extraVoices = 0;
        channels[i].mappedVoices = 0;
        if (readPos >= headerSize)
            break;
        if (version == SCI_VERSION_0_LATE) {
            unsigned char num = sci0Header[readPos++] & 0x7F;
            if (readPos >= headerSize)
                break;
            unsigned char flags = sci0Header[readPos++];
            if ((flags & 0x04) && num)
                assignVoices(i, num);
        } else {
            unsigned char val = sci0Header[readPos++];
            if (val & 0x01) {
                unsigned char num = val >> 4;
                if (!(val & 0x08) && num && num != 0x0F) {
                    while (num--) {
                        if (numVoices >= numVoiceMax)
                            continue;
                        voices[numVoices++].mappedChannel = (signed char)i;
                        channels[i].mappedVoices++;
                    }
                }
            }
        }
    }
}

void CsciPlayer::mixedClear()
{
    mixedSize = 0;
}

bool CsciPlayer::mixedPush(unsigned char value)
{
    if (mixedSize == mixedCap) {
        unsigned int cap = mixedCap ? mixedCap * 2 : 256;
        unsigned char *grown = (unsigned char *)realloc(mixed, cap);
        if (!grown)
            return false;
        mixed = grown;
        mixedCap = cap;
    }
    mixed[mixedSize++] = value;
    return true;
}

void CsciPlayer::midiFilterChannels(int channelMask)
{
    mixedClear();
    if (trackChanCount == 0)
        return;

    const unsigned char *src = trackChans[0].data;
    unsigned int srcSize = trackChans[0].dataSize;
    unsigned int pos = 0;
    unsigned char curChannel = 15, command = 0, lastCommand = 0;
    int delta = 0;
    int midiParamCount = 0;

    while (pos < srcSize) {
        unsigned char curDelta = src[pos++];
        if (curDelta == 0xFC)
            break;
        if (curDelta == 0xF8) {
            delta += 240;
            continue;
        }
        delta += curDelta;
        if (pos >= srcSize)
            break;
        unsigned char curByte = src[pos++];

        switch (curByte) {
        case 0xF0:
        case 0xFC:
            command = curByte;
            curChannel = 15;
            break;
        default:
            if (curByte & 0x80) {
                command = curByte;
                curChannel = command & 0x0F;
                midiParamCount = kMidiParams[(command >> 4) - 8];
            }
            break;
        }

        if ((1 << curChannel) & channelMask) {
            if (command == 0xFC)
                break;
            while (delta > 240) {
                mixedPush(0xF8);
                delta -= 240;
            }
            mixedPush((unsigned char)delta);
            delta = 0;

            if (command == 0xF0) {
                mixedPush(command);
                unsigned char p = curByte;
                if (curByte == 0xF0) {
                    if (pos >= srcSize)
                        goto filtered_end;
                    p = src[pos++];
                }
                mixedPush(p);
                while (p != 0xF7) {
                    if (pos >= srcSize)
                        goto filtered_end;
                    p = src[pos++];
                    mixedPush(p);
                }
                lastCommand = command;
            } else {
                channelUsed[command & 0xF] = true;
                if (lastCommand != command) {
                    mixedPush(command);
                    lastCommand = command;
                }
                if (midiParamCount > 0) {
                    if (curByte & 0x80) {
                        if (pos >= srcSize)
                            goto filtered_end;
                        mixedPush(src[pos++]);
                    } else {
                        mixedPush(curByte);
                    }
                }
                if (midiParamCount > 1) {
                    if (pos >= srcSize)
                        goto filtered_end;
                    mixedPush(src[pos++]);
                }
            }
        } else {
            int count = midiParamCount - 1;
            if (curByte & 0x80)
                count++;
            if (command == 0xF0) {
                while (curByte != 0xF7 && pos < srcSize)
                    curByte = src[pos++];
            } else if (count > 0) {
                if (pos + (unsigned int)count > srcSize)
                    break;
                pos += count;
            }
        }
    }

filtered_end:
    while (delta > 240) {
        mixedPush(0xF8);
        delta -= 240;
    }
    mixedPush((unsigned char)delta);
    mixedPush(0xFF);
    mixedPush(0x2F);
    mixedPush(0x00);
    mixedPush(0x00);
}

unsigned char CsciPlayer::midiGetNextChannel(long ticker)
{
    unsigned char curr = 0xFF;
    long closest = ticker + 1000000;

    for (int i = 0; i < trackChanCount; i++) {
        if (trackChans[i].time == -1)
            continue;
        if (trackChans[i].curPos >= trackChans[i].dataSize)
            continue;
        long next = trackChans[i].data[trackChans[i].curPos];
        if (next == 0xF8)
            next = 240;
        next += trackChans[i].time;
        if (next < closest) {
            curr = (unsigned char)i;
            closest = next;
        }
    }
    return curr;
}

void CsciPlayer::midiMixChannels()
{
    mixedClear();
    for (int i = 0; i < trackChanCount; i++) {
        trackChans[i].time = 0;
        trackChans[i].prev = 0;
        trackChans[i].curPos = 0;
    }

    long ticker = 0;
    unsigned char midiCommand = 0, globalPrev = 0;
    unsigned char channelNr;

    while ((channelNr = midiGetNextChannel(ticker)) != 0xFF) {
        SciChan &channel = trackChans[channelNr];
        if (channel.curPos >= channel.dataSize)
            break;
        unsigned char curDelta = channel.data[channel.curPos++];
        channel.time += (curDelta == 0xF8 ? 240 : curDelta);
        if (curDelta == 0xF8)
            continue;
        long newDelta = channel.time - ticker;
        ticker += newDelta;

        if ((int)channelNr == digitalChannelNr)
            continue;
        if (channel.curPos >= channel.dataSize)
            break;
        midiCommand = channel.data[channel.curPos++];
        if (midiCommand != 0xFC) {
            while (newDelta > 240) {
                mixedPush(0xF8);
                newDelta -= 240;
            }
            mixedPush((unsigned char)newDelta);
        }

        if (midiCommand == 0xF0) {
            mixedPush(midiCommand);
            unsigned char p = 0;
            do {
                if (channel.curPos >= channel.dataSize)
                    break;
                p = channel.data[channel.curPos++];
                mixedPush(p);
            } while (p != 0xF7);
        } else if (midiCommand == 0xFC) {
            channel.time = -1;
        } else {
            unsigned char midiParam;
            if (midiCommand & 0x80) {
                if (channel.curPos >= channel.dataSize)
                    break;
                midiParam = channel.data[channel.curPos++];
            } else {
                midiParam = midiCommand;
                midiCommand = channel.prev;
            }
            unsigned char midiChannel = midiCommand & 0xF;
            channelUsed[midiChannel] = true;
            if (midiCommand != globalPrev)
                mixedPush(midiCommand);
            mixedPush(midiParam);
            if (kMidiParams[(midiCommand >> 4) - 8] == 2) {
                if (channel.curPos >= channel.dataSize)
                    break;
                mixedPush(channel.data[channel.curPos++]);
            }
            channel.prev = midiCommand;
            globalPrev = midiCommand;
        }
    }

    mixedPush(0);
    mixedPush(0xFF);
    mixedPush(0x2F);
    mixedPush(0x00);
    mixedPush(0x00);
}

void CsciPlayer::resetStateTracking()
{
    for (int i = 0; i < 16; i++) {
        chanState[i].modWheel = 0;
        chanState[i].pan = 64;
        chanState[i].patch = 0;
        chanState[i].note = -1;
        chanState[i].sustain = false;
        chanState[i].pitchWheel = 0x2000;
        chanState[i].voices = 0;
        channelVolume[i] = 127;
    }
}

void CsciPlayer::sendInitCommands()
{
    resetStateTracking();
    songVolume = 127;

    if (version > SCI_VERSION_0_LATE) {
        for (int i = 0; i < trackChanCount; i++) {
            if (i == digitalChannelNr)
                continue;
            sendToDriver(0xB0 | trackChans[i].number, 0x4B, trackChans[i].poly);
        }
    }

    for (int i = 0; i < 16; i++) {
        if (channelUsed[i]) {
            sendToDriver(0xB0 | i, 0x07, 127);
            sendToDriver(0xB0 | i, 0x0A, 64);
            sendToDriver(0xB0 | i, 0x40, 0);
            sendToDriver(0xE0 | i, 0, 64);
        }
    }
}

void CsciPlayer::trackState(unsigned int b)
{
    unsigned char command = b & 0xf0;
    unsigned char channel = b & 0xf;
    unsigned char op1 = (b >> 8) & 0x7f;
    unsigned char op2 = (b >> 16) & 0x7f;
    ChanState &s = chanState[channel];

    switch (command) {
    case 0x90:
        if (op2 != 0) {
            s.note = (signed char)op1;
            break;
        }
        /* fall through */
    case 0x80:
        if (s.note == (signed char)op1)
            s.note = -1;
        break;
    case 0xB0:
        switch (op1) {
        case 0x01:
            s.modWheel = (signed char)op2;
            break;
        case 0x07:
            channelVolume[channel] = op2;
            break;
        case 0x0A:
            s.pan = (signed char)op2;
            break;
        case 0x40:
            s.sustain = (op2 != 0);
            break;
        case 0x4B:
            if (s.voices != (signed char)op2)
                needsRemap = true;
            s.voices = (signed char)op2;
            chanInfo[channel].voices = (signed char)op2;
            break;
        case 0x4E:
            if (version >= SCI_VERSION_1) {
                unsigned char mute = (unsigned char)((chanInfo[channel].mute & 0xf0) | (op2 & 1));
                if (chanInfo[channel].mute != mute) {
                    chanInfo[channel].mute = mute;
                    needsRemap = true;
                }
            }
            break;
        default:
            break;
        }
        break;
    case 0xC0:
        s.patch = (signed char)op1;
        break;
    case 0xE0:
        s.pitchWheel = (short)((op2 << 7) | op1);
        break;
    default:
        break;
    }
}

void CsciPlayer::sendToDriver(unsigned char status, unsigned char firstOp, unsigned char secondOp)
{
    sendToDriver(status | ((unsigned int)firstOp << 8) | ((unsigned int)secondOp << 16));
}

void CsciPlayer::sendToDriverRaw(unsigned int midi)
{
    driverSend(midi);
}

void CsciPlayer::sendToDriver(unsigned int midi)
{
    unsigned char midiChannel = midi & 0xf;
    if (!chanInfo[midiChannel].dontMap)
        trackState(midi);

    if ((midi & 0xFFF0) == 0x4EB0 && version >= SCI_VERSION_1)
        return;

    if ((midi & 0xFFF0) == 0x07B0) {
        int vol = (midi >> 16) & 0xFF;
        vol = vol * songVolume / 127;
        midi = (midi & 0xFFFF) | ((vol & 0xFF) << 16);
    }

    unsigned char msg = midi & 0xF0;
    int realChannel = channelRemap[midiChannel];
    if (chanInfo[midiChannel].dontMap) {
        if (realChannel < 0 || (msg != 0xB0 && msg != 0xC0 && msg != 0xE0))
            realChannel = midiChannel;
    }
    if (realChannel < 0)
        return;
    midi = (midi & 0xFFFFFFF0) | (unsigned int)realChannel;
    sendToDriverRaw(midi);
}

void CsciPlayer::remapChannel(int channel, int devChannel)
{
    if (channelRemap[channel] == devChannel)
        return;
    channelRemap[channel] = (signed char)devChannel;
    if (devChannel < 0)
        return;

    ChanState &s = chanState[channel];
    int vol = (channelVolume[channel] * songVolume / 127) & 0xFF;
    unsigned char pitch1 = s.pitchWheel & 0x7F;
    unsigned char pitch2 = (s.pitchWheel >> 7) & 0x7F;

    sendToDriverRaw(0x0040B0 | devChannel);
    sendToDriverRaw(0x004BB0 | devChannel | ((s.voices & 0xff) << 16));
    sendToDriverRaw(0x0000C0 | devChannel | ((s.patch & 0xff) << 8));
    sendToDriverRaw(0x0007B0 | devChannel | (vol << 16));
    sendToDriverRaw(0x000AB0 | devChannel | ((s.pan & 0xff) << 16));
    sendToDriverRaw(0x0001B0 | devChannel | ((s.modWheel & 0xff) << 16));
    sendToDriverRaw(0x0040B0 | devChannel | (s.sustain ? 0x7F0000 : 0));
    sendToDriverRaw(0x0000E0 | devChannel | (pitch1 << 8) | (pitch2 << 16));
}

static int sciLowestPrio(const int *mapPrio)
{
    int max = 0;
    int channel = -1;
    for (int i = 0; i < 16; i++) {
        if (mapPrio[i] > max) {
            max = mapPrio[i];
            channel = i;
        }
    }
    return channel;
}

static void sciEvict(int i, int &freeVoices, int *mapSongChan, int *mapVoices,
                     int *mapPrio, bool *mapDontRemap)
{
    freeVoices += mapVoices[i];
    mapSongChan[i] = -1;
    mapPrio[i] = 0;
    mapVoices[i] = 0;
    mapDontRemap[i] = false;
}

static void sciSwapSlots(int i, int j, int *mapSongChan, int *mapVoices,
                         int *mapPrio, bool *mapDontRemap)
{
    int song = mapSongChan[i];
    mapSongChan[i] = mapSongChan[j];
    mapSongChan[j] = song;
    int prio = mapPrio[i];
    mapPrio[i] = mapPrio[j];
    mapPrio[j] = prio;
    int voices = mapVoices[i];
    mapVoices[i] = mapVoices[j];
    mapVoices[j] = voices;
    bool dont = mapDontRemap[i];
    mapDontRemap[i] = mapDontRemap[j];
    mapDontRemap[j] = dont;
}

void CsciPlayer::remapChannels()
{
    if (version <= SCI_VERSION_0_LATE)
        return;

    needsRemap = false;

    const int firstDeviceChannel = 0;
    int mapSongChan[16];
    int mapVoices[16];
    int mapPrio[16];
    bool mapDontRemap[16];
    int backupSongChan[16];
    int backupVoices[16];
    int backupPrio[16];
    bool backupDontRemap[16];
    int backupFreeVoices;
    for (int i = 0; i < 16; i++) {
        mapSongChan[i] = -1;
        mapVoices[i] = 0;
        mapPrio[i] = 0;
        mapDontRemap[i] = false;
    }
    /* AdLib polyphony, matching MidiDriver_AdLib::getPolyphony(). */
    int freeVoices = kVoices;

    for (int i = 0; i < 16; i++) {
        backupSongChan[i] = mapSongChan[i];
        backupVoices[i] = mapVoices[i];
        backupPrio[i] = mapPrio[i];
        backupDontRemap[i] = mapDontRemap[i];
    }
    backupFreeVoices = freeVoices;

    bool songMapped = true;
    for (int i = 0; i < 16; i++) {
        int c = usedChannels[i];
        if (c == 0xFF || c == 0xFE || c == 0x0F)
            continue;
        if (chanInfo[c].dontMap || chanInfo[c].mute)
            continue;

        bool dontRemap = chanInfo[c].dontRemap;
        int devChannel = -1;
        if (dontRemap && mapSongChan[c] < 0)
            devChannel = c;

        if (devChannel == -1) {
            for (unsigned int j = 0; j < 16; j++) {
                if (mapSongChan[j] == c) {
                    devChannel = (int)j;
                    break;
                }
                if (mapSongChan[j] >= 0)
                    continue;
                if ((int)j >= firstDeviceChannel && (int)j <= lastDeviceChannel)
                    devChannel = (int)j;
            }
        }

        int prio = chanInfo[c].prio;
        if (prio > 0)
            prio = 16 - prio;

        if (devChannel == -1 && prio > 0)
            continue;

        if (devChannel == -1) {
            devChannel = sciLowestPrio(mapPrio);
            if (devChannel != -1)
                sciEvict(devChannel, freeVoices, mapSongChan, mapVoices, mapPrio, mapDontRemap);
        }
        if (devChannel == -1) {
            songMapped = false;
            break;
        }

        if (mapSongChan[devChannel] == c)
            continue;

        int neededVoices = chanInfo[c].voices;
        if (freeVoices < neededVoices) {
            if (prio > 0)
                continue;
            do {
                int j = sciLowestPrio(mapPrio);
                if (j == -1) {
                    songMapped = false;
                    break;
                }
                sciEvict(j, freeVoices, mapSongChan, mapVoices, mapPrio, mapDontRemap);
            } while (freeVoices < neededVoices);
            if (!songMapped)
                break;
        }

        mapSongChan[devChannel] = c;
        mapVoices[devChannel] = neededVoices;
        mapPrio[devChannel] = prio;
        mapDontRemap[devChannel] = dontRemap;
        freeVoices -= neededVoices;

        if (!dontRemap || devChannel == c)
            continue;

        if (!mapDontRemap[c]) {
            sciSwapSlots(devChannel, c, mapSongChan, mapVoices, mapPrio, mapDontRemap);
            continue;
        }

        if (prio > 0) {
            sciEvict(devChannel, freeVoices, mapSongChan, mapVoices, mapPrio, mapDontRemap);
            continue;
        }

        if (mapPrio[c] > 0) {
            sciEvict(c, freeVoices, mapSongChan, mapVoices, mapPrio, mapDontRemap);
            sciSwapSlots(devChannel, c, mapSongChan, mapVoices, mapPrio, mapDontRemap);
            continue;
        }

        songMapped = false;
        break;
    }

    if (!songMapped) {
        for (int i = 0; i < 16; i++) {
            mapSongChan[i] = backupSongChan[i];
            mapVoices[i] = backupVoices[i];
            mapPrio[i] = backupPrio[i];
            mapDontRemap[i] = backupDontRemap[i];
        }
        freeVoices = backupFreeVoices;
    }

    int currentMap[16];
    for (int i = 0; i < 16; i++)
        currentMap[i] = -1;
    for (int songChan = 0; songChan < 16; songChan++) {
        int dev = channelRemap[songChan];
        if (dev >= 0 && dev < 16)
            currentMap[dev] = songChan;
    }

    int nextMap[16];
    bool pending[16];
    for (int i = 0; i < 16; i++) {
        nextMap[i] = -1;
        pending[i] = mapSongChan[i] >= 0;
    }

    for (int songChan = 0; songChan < 16; songChan++) {
        bool mapped = false;
        for (int i = 0; i < 16; i++) {
            if (mapSongChan[i] == songChan)
                mapped = true;
        }
        if (!mapped && channelRemap[songChan] != -1)
            remapChannel(songChan, -1);
    }

    for (int i = 0; i < 16; i++) {
        if (!pending[i] || !mapDontRemap[i])
            continue;
        nextMap[i] = mapSongChan[i];
        pending[i] = false;
        if (currentMap[i] != nextMap[i]) {
            sendToDriverRaw(0x0040B0 | i);
            sendToDriverRaw(0x007BB0 | i);
            sendToDriverRaw(0x004BB0 | i);
            remapChannel(nextMap[i], i);
        }
    }

    for (int i = 0; i < 16; i++) {
        if (!pending[i])
            continue;
        for (int j = 0; j < 16; j++) {
            if (currentMap[j] == mapSongChan[i]) {
                nextMap[j] = mapSongChan[i];
                pending[i] = false;
                break;
            }
        }
    }

    for (int i = 0; i < 16; i++) {
        if (!pending[i])
            continue;
        for (int j = lastDeviceChannel; j >= firstDeviceChannel; j--) {
            if (nextMap[j] < 0) {
                nextMap[j] = mapSongChan[i];
                pending[i] = false;
                remapChannel(nextMap[j], j);
                break;
            }
        }
    }

    for (int i = lastDeviceChannel; i >= firstDeviceChannel; i--) {
        if (nextMap[i] < 0 && currentMap[i] >= 0) {
            sendToDriverRaw(0x0040B0 | i);
            sendToDriverRaw(0x007BB0 | i);
            sendToDriverRaw(0x004BB0 | i);
        }
    }

    for (int songChan = 0; songChan < 16; songChan++) {
        int dev = -1;
        for (int i = 0; i < 16; i++) {
            if (nextMap[i] == songChan)
                dev = i;
        }
        if (channelRemap[songChan] != dev)
            remapChannel(songChan, dev);
    }
}

unsigned int CsciPlayer::readVLQ(const unsigned char *&pos, const unsigned char *end) const
{
    unsigned int value = 0;
    for (int i = 0; i < 4 && pos < end; i++) {
        unsigned char str = *pos++;
        value = (value << 7) | (str & 0x7F);
        if (!(str & 0x80))
            break;
    }
    return value;
}

bool CsciPlayer::parseNextEvent()
{
    const unsigned char *end = mixedSize ? mixed + mixedSize : 0;
    const unsigned char *pos = playPos;
    if (!pos || pos >= end)
        return false;

    nextEvent.start = pos;
    nextEvent.delta = 0;
    nextEvent.param1 = nextEvent.param2 = 0;
    nextEvent.metaType = 0;
    nextEvent.extData = 0;
    nextEvent.length = 0;

    while (pos < end && *pos == 0xF8) {
        nextEvent.delta += 240;
        pos++;
    }
    if (pos >= end)
        return false;
    nextEvent.delta += *pos++;
    if (pos >= end)
        return false;

    if ((*pos & 0xF0) >= 0x80)
        nextEvent.event = *pos++;
    else
        nextEvent.event = runningStatus;
    if (nextEvent.event < 0x80) {
        playPos = pos;
        return false;
    }
    runningStatus = nextEvent.event;

    int cmd = nextEvent.event >> 4;
    switch (cmd) {
    case 0xC:
    case 0xD:
        if (pos >= end) return false;
        nextEvent.param1 = *pos++;
        break;
    case 0x8:
    case 0x9:
    case 0xA:
    case 0xB:
    case 0xE:
        if (pos + 1 >= end) return false;
        nextEvent.param1 = *pos++;
        nextEvent.param2 = *pos++;
        if (cmd == 0x9 && nextEvent.param2 == 0)
            nextEvent.event = (nextEvent.event & 0x0F) | 0x80;
        break;
    case 0xF:
        switch (nextEvent.event & 0x0F) {
        case 0x0:
            while (pos < end && *pos != 0xF7)
                pos++;
            if (pos < end)
                pos++;
            break;
        case 0xF:
            if (pos >= end) return false;
            nextEvent.metaType = *pos++;
            nextEvent.length = readVLQ(pos, end);
            nextEvent.extData = pos;
            if (pos + nextEvent.length > end)
                return false;
            pos += nextEvent.length;
            break;
        default:
            break;
        }
        break;
    default:
        break;
    }

    playPos = pos;
    return true;
}

bool CsciPlayer::processEvent(bool fireEvents)
{
    int cmd = nextEvent.event >> 4;
    int channel = nextEvent.event & 0x0F;

    if (cmd == 0xC && channel == 0x0F) {
        if (fireEvents && nextEvent.param1 == 0x7F) {
            loopTick = playTick;
            loopSeen = true;
        }
        /* Script cues are omitted. */
        return true;
    }

    if (cmd == 0xB && channel == 0x0F) {
        switch (nextEvent.param1) {
        case 0x50: /* reverb: AdLib driver ignores it */
            return true;
        case 0x52: /* hold marker: song is allowed to loop */
            if (fireEvents)
                loopSeen = true;
            return true;
        case 0x60: /* cue: omitted */
        case 0x4C:
        case 0x46:
        case 0x61:
        case 0x73:
        case 0xD1:
            return true;
        case 0x01:
        case 0x04:
        case 0x07:
        case 0x0A:
        case 0x0B:
        case 0x40:
        case 0x79:
        case 0x7B:
            break;
        case 0x4B:
            return true;
        default:
            return true;
        }
    }

    if (nextEvent.event == 0xFF && nextEvent.metaType == 0x2F) {
        tracking = false;
        if (!songend)
            songend = true;
        if (loopSeen) {
            playing = true;
            jumpToTick(loopTick);
        } else {
            playing = false;
            allNotesOff();
        }
        return true;
    }

    if (cmd >= 0x8 && cmd <= 0xE) {
        if (cmd == 0x9 && nextEvent.param2) {
            activeNotes[nextEvent.param1] |= (1 << channel);
            noteVelocity[channel][nextEvent.param1] = nextEvent.param2;
        } else if (cmd == 0x8 || (cmd == 0x9 && nextEvent.param2 == 0)) {
            activeNotes[nextEvent.param1] &= ~(1 << channel);
        }
        /* Seeking keeps the note list, but does not sound the skipped notes. */
        if (!fireEvents && cmd <= 0x9)
            return true;
        unsigned int midi = nextEvent.event | ((unsigned int)nextEvent.param1 << 8) |
                            ((unsigned int)nextEvent.param2 << 16);
        sendToDriver(midi);
        if (needsRemap)
            remapChannels();
    }
    return true;
}

bool CsciPlayer::jumpToTick(unsigned int tick)
{
    if (!mixedSize)
        return false;

    playPos = mixed;
    runningStatus = 0;
    playTick = lastEventTick = 0;
    playTime = lastEventTime = 0;
    memset(activeNotes, 0, sizeof(activeNotes));
    tracking = parseNextEvent();

    if (tick > 0) {
        while (tracking) {
            unsigned int eventTick = lastEventTick + nextEvent.delta;
            if (eventTick >= tick) {
                playTime += (tick - lastEventTick) * psecPerTick;
                playTick = tick;
                break;
            }
            playTick = eventTick;
            if (!(nextEvent.event == 0xFF && nextEvent.metaType == 0x2F))
                processEvent(false);
            playTime = lastEventTime + (eventTick - lastEventTick) * psecPerTick;
            lastEventTime = playTime;
            playTick = lastEventTick = eventTick;
            tracking = parseNextEvent();
            if (!tracking)
                return false;
        }
        restoreActiveNotes();
    }
    return tracking;
}

void CsciPlayer::allNotesOff()
{
    for (int i = 0; i < 128; i++) {
        for (int j = 0; j < 16; j++) {
            if ((activeNotes[i] & (1 << j)) && channelRemap[j] != -1)
                sendToDriver(0x80 | j, i, 0);
        }
        activeNotes[i] = 0;
    }
    for (int i = 0; i < 16; i++) {
        if (channelRemap[i] != -1) {
            sendToDriver(0xB0 | i, 0x7B, 0);
            sendToDriver(0xB0 | i, 0x40, 0);
        }
    }
}

void CsciPlayer::restoreActiveNotes()
{
    int i, songChan, note;

    for (i = 0; i < kVoices; i++) {
        bool keep = false;
        int devChannel;

        if (voices[i].note < 0)
            continue;
        devChannel = voices[i].channel;
        for (songChan = 0; songChan < 16; songChan++) {
            int mapped = channelRemap[songChan];
            if (chanInfo[songChan].dontMap && mapped < 0)
                mapped = songChan;
            if (mapped == devChannel &&
                (activeNotes[voices[i].note] & (1 << songChan)))
                keep = true;
        }
        if (!keep)
            voiceOff(i);
    }

    for (songChan = 0; songChan < 16; songChan++) {
        int mapped = channelRemap[songChan];
        if (chanInfo[songChan].dontMap && mapped < 0)
            mapped = songChan;
        if (mapped < 0)
            continue;
        for (note = 0; note < 128; note++) {
            bool sounding = false;
            unsigned char velocity;

            if (!(activeNotes[note] & (1 << songChan)))
                continue;
            for (i = 0; i < kVoices; i++) {
                if (voices[i].channel == mapped && voices[i].note == note)
                    sounding = true;
            }
            if (sounding)
                continue;
            velocity = noteVelocity[songChan][note];
            if (!velocity)
                velocity = 64;
            sendToDriver(0x90 | songChan, (unsigned char)note, velocity);
        }
    }
}

void CsciPlayer::ageVoices()
{
    for (int i = 0; i < kVoices; i++) {
        if (voices[i].note != -1)
            voices[i].age++;
    }
}

void CsciPlayer::startSong()
{
    resetDriver();
    openDriver();

    memset(channelUsed, 0, sizeof(channelUsed));
    for (int i = 0; i < 16; i++) {
        usedChannels[i] = 0xFF;
        chanInfo[i].prio = -1;
        chanInfo[i].voices = -1;
        chanInfo[i].dontRemap = false;
        chanInfo[i].dontMap = false;
        chanInfo[i].mute = 0;
        channelRemap[i] = (version <= SCI_VERSION_0_LATE) ? (signed char)i : -1;
    }

    if (version > SCI_VERSION_0_LATE) {
        for (int n = 0; n < trackChanCount; n++) {
            if ((int)n == digitalChannelNr)
                continue;
            unsigned char num = trackChans[n].number;
            if (num > 15 || n >= 16)
                continue;
            usedChannels[n] = num;
            chanInfo[num].dontMap |= (trackChans[n].flags & 1) != 0;
            chanInfo[num].dontRemap |= (trackChans[n].flags & 2) != 0;
            if (chanInfo[num].prio == -1)
                chanInfo[num].prio = (signed char)trackChans[n].prio;
            if (chanInfo[num].voices == -1)
                chanInfo[num].voices = (signed char)trackChans[n].poly;
            chanInfo[num].mute |= (trackChans[n].flags & 4) ? 1 : 0;
        }
        midiMixChannels();
    } else {
        midiFilterChannels(channelFilterMask());
    }

    sendInitCommands();
    initTrack();

    if (version <= SCI_VERSION_0_LATE) {
        int globalVolume = songVolume * masterVolume / 127;
        masterVolume = globalVolume;
        renewNotes(-1, true);
    } else {
        masterVolume = 15;
    }

    loopTick = 0;
    loopSeen = false;
    songend = false;
    allNotesOff();
    jumpToTick(0);
    remapChannels();
    needsRemap = false;
    playing = tracking;
}

void CsciPlayer::rewind(int)
{
    startSong();
}

float CsciPlayer::getrefresh()
{
    return 250.0f;
}

std::string CsciPlayer::gettype()
{
    switch (version) {
    case SCI_VERSION_0_EARLY:
        return std::string("Sierra SCI0 AdLib (early)");
    case SCI_VERSION_0_LATE:
        return std::string("Sierra SCI0 AdLib (late)");
    case SCI_VERSION_1:
        return sci11 ? std::string("Sierra SCI1.1 AdLib") : std::string("Sierra SCI1 AdLib");
    default:
        return std::string("Sierra SCI AdLib");
    }
}

bool CsciPlayer::update()
{
    if (!playing)
        return false;

    /* Previous call reported the loop point. Keep playing from there. */
    if (songend)
        songend = false;

    unsigned int endTime = playTime + timerRate;
    bool looped = false;

    while (tracking) {
        unsigned int eventTick = lastEventTick + nextEvent.delta;
        unsigned int eventTime = lastEventTime + (eventTick - lastEventTick) * psecPerTick;
        if (eventTime > endTime)
            break;

        bool eot = (nextEvent.event == 0xFF && nextEvent.metaType == 0x2F);
        playTick = eventTick;
        processEvent(true);
        if (eot) {
            /* A loop jump already reset playTime to the loop point. */
            looped = true;
            break;
        }

        playTime = eventTime;
        lastEventTime = eventTime;
        playTick = lastEventTick = eventTick;
        tracking = parseNextEvent();
    }

    if (!looped && tracking) {
        playTime = endTime;
        playTick = (endTime - lastEventTime) / psecPerTick + lastEventTick;
    }

    ageVoices();
    return playing && !songend;
}
