/*
 * Adplug - Replayer for many OPL2/OPL3 audio file formats.
 *
 * mmd.cpp - MMD converter / player
 *
 * File layout (reverse engineered from B1.MMD, B1G.MMD, INITGM.MMD,
 * G17.MMD, G23.MMD; every track decodes exactly to its end offset and all
 * tracks of a file sum to the same number of ticks):
 *
 *   word  0x00        tempo in BPM (quarter notes), 48 ticks per quarter
 *   18 x 4 bytes      track table: word offset, byte flags (0x80 = rhythm),
 *                     byte id.  Table index (0-15) = MIDI channel, id 0xFF =
 *                     unused.  Entries 16/17 are unused.
 *   word  0x4a        offset of the SysEx table
 *   4 bytes  0x4c     unknown (differs between MT-32 and GM versions)
 *   0x50              Shift-JIS title, NUL terminated; track data follows
 *   SysEx table       8 words (offsets) -> data bytes ending in F7
 *                     (e.g. 7E 7F 09 01 F7 = GM System On)
 *
 * Track data is a list of 4-byte events  [b0 b1 b2 b3]:
 *   b0 < 0x80   note: b0 key, b1 step (ticks to next event), b2 gate
 *               (note length, 0 = rest), b3 velocity
 *   b0 >= 0xE0  MIDI message, status = (b0 & 0x0F) << 4 | channel:
 *               EB control change (b2 controller, b3 value), EC program (b2),
 *               EE pitch bend (b2 LSB, b3 MSB), EA key aftertouch (b2 key,
 *               b3 pressure), ED channel pressure (b2); b1 = step
 *   0x90        SysEx; b2 = index in the SysEx table; b1 = step
 *   0xF9 / 0xF8 loop start / loop end (step 0)
 * Before an event a byte 0x80|mask may appear: bit3..bit0 tell which of
 * b0..b3 follow in the stream; absent bytes are copied from the previous
 * event.  0xFE ends the track.
 */

#include <cstring>
#include <algorithm>
#include "mmd.h"
#ifndef MMD_STANDALONE
#include <binstr.h>   // binisstream (libbinio)
#include "mid.h"
#endif

namespace {

struct Ev { unsigned long t; int prio; std::vector<unsigned char> data; };

static bool evless(const Ev &a, const Ev &b)
{
  if (a.t != b.t) return a.t < b.t;
  return a.prio < b.prio;               // stable order otherwise (see stable_sort)
}

static void vlq(std::vector<unsigned char> &o, unsigned long v)
{
  unsigned char b[5]; int n = 0;
  b[n++] = v & 0x7f;
  while ((v >>= 7)) b[n++] = 0x80 | (v & 0x7f);
  while (n) o.push_back(b[--n]);
}

static void be32(std::vector<unsigned char> &o, unsigned long v)
{ o.push_back(v >> 24); o.push_back(v >> 16); o.push_back(v >> 8); o.push_back(v); }

static void addtrack(std::vector<unsigned char> &smf, std::vector<Ev> &ev, unsigned long endt)
{
  std::stable_sort(ev.begin(), ev.end(), evless);
  std::vector<unsigned char> tr;
  unsigned long t = 0;
  for (size_t i = 0; i < ev.size(); i++) {
    vlq(tr, ev[i].t - t); t = ev[i].t;
    tr.insert(tr.end(), ev[i].data.begin(), ev[i].data.end());
  }
  vlq(tr, endt > t ? endt - t : 0);
  tr.push_back(0xff); tr.push_back(0x2f); tr.push_back(0);
  smf.insert(smf.end(), (const unsigned char *)"MTrk", (const unsigned char *)"MTrk" + 4);
  be32(smf, tr.size());
  smf.insert(smf.end(), tr.begin(), tr.end());
}

} // namespace

bool mmd_to_smf(const unsigned char *d, unsigned long len,
                std::vector<unsigned char> &smf, std::string &title)
{
  if (len < 0x4c) return false;
  unsigned bpm = d[0] | (d[1] << 8);
  if (!bpm || bpm > 999) return false;

  struct Ent { unsigned long off; int ch; } ent[16];
  int used = 0;
  unsigned long first = len;
  for (int i = 0; i < 16; i++) {
    ent[i].off = d[2 + 4*i] | (d[3 + 4*i] << 8);
    // the id byte is the MIDI channel (0-15); 0xFF = slot unused.  The slot
    // number is irrelevant (MT-32 files use channels 1-8, not 0-7).
    ent[i].ch = (d[5 + 4*i] == 0xff) ? -1 : (d[5 + 4*i] & 15);
    if (ent[i].off >= len) return false;
    if (ent[i].ch >= 0) { used++; if (ent[i].off < first) first = ent[i].off; }
  }
  if (!used || first < 0x4a) return false;

  // Newer files (B1/G17...) have a SysEx table pointer at 0x4a, 4 unknown
  // bytes and a Shift-JIS title before the track data; older ones (PM1..PM15)
  // start the first track directly at 0x4a.
  unsigned long tail = len;                                   // end of track data
  title.clear();
  bool hdr = (first > 0x4a);
  if (hdr) {
    tail = d[0x4a] | (d[0x4b] << 8);
    if (first < 0x50 || tail + 16 > len || tail < first) return false;
    for (unsigned long i = 0x50; i < first && d[i]; i++) title += (char)d[i];
  }

  // sort entry offsets to know where every track ends
  std::vector<unsigned long> offs;
  for (int i = 0; i < 16; i++) offs.push_back(ent[i].off);
  offs.push_back(tail);
  std::sort(offs.begin(), offs.end());

  smf.clear();
  smf.insert(smf.end(), (const unsigned char *)"MThd", (const unsigned char *)"MThd" + 4);
  be32(smf, 6);
  smf.push_back(0); smf.push_back(1);                         // type 1
  smf.push_back(0); smf.push_back(used + 1);                  // tracks
  smf.push_back(0); smf.push_back(48);                        // 48 ticks / quarter

  unsigned long maxt = 0;
  std::vector<std::vector<Ev> > tracks;

  for (int k = 0; k < 16; k++) {
    if (ent[k].ch < 0) continue;
    const int mch = ent[k].ch;                // MIDI channel
    unsigned long p = ent[k].off, end = tail;
    for (size_t j = 0; j < offs.size(); j++) if (offs[j] > p) { end = offs[j]; break; }

    std::vector<Ev> ev;
    int pendoff[128];                       // index of the pending note-off per key
    for (int i = 0; i < 128; i++) pendoff[i] = -1;
    unsigned char last[4] = { 0, 0, 0, 0 };
    unsigned long t = 0;
    while (p < end) {
      unsigned char b = d[p];
      if (b == 0xfe) break;
      unsigned char e[4];
      if ((b & 0xf0) == 0x80) {
        unsigned m = b & 15; p++;
        for (int i = 0; i < 4; i++) {
          if (m & (8 >> i)) { if (p >= end) return false; e[i] = d[p++]; }
          else e[i] = last[i];
        }
      } else {
        if (p + 4 > end) return false;
        memcpy(e, d + p, 4); p += 4;
      }
      memcpy(last, e, 4);

      Ev x; x.t = t; x.prio = 1;
      if (e[0] < 0x80) {                                       // note
        if (e[2] && e[3]) {
          x.prio = 2;
          int key = e[0] & 0x7f;
          // a note re-struck while still sounding: end the old one first, so
          // its note-off cannot cut the new note
          if (pendoff[key] >= 0 && ev[pendoff[key]].t > t) ev[pendoff[key]].t = t;
          x.data.push_back(0x90 | mch); x.data.push_back(e[0] & 0x7f); x.data.push_back(e[3] & 0x7f);
          ev.push_back(x);
          Ev o; o.t = t + e[2]; o.prio = 0;
          o.data.push_back(0x80 | mch); o.data.push_back(e[0] & 0x7f); o.data.push_back(0);
          pendoff[key] = (int)ev.size();
          ev.push_back(o);
        }
      } else if (e[0] == 0xeb) { x.data.push_back(0xb0 | mch); x.data.push_back(e[2] & 0x7f); x.data.push_back(e[3] & 0x7f); ev.push_back(x); }
      else if (e[0] == 0xec) { x.data.push_back(0xc0 | mch); x.data.push_back(e[2] & 0x7f); ev.push_back(x); }
      else if (e[0] == 0xee) { x.data.push_back(0xe0 | mch); x.data.push_back(e[2] & 0x7f); x.data.push_back(e[3] & 0x7f); ev.push_back(x); }
      else if (e[0] == 0xea) { x.data.push_back(0xa0 | mch); x.data.push_back(e[2] & 0x7f); x.data.push_back(e[3] & 0x7f); ev.push_back(x); }
      else if (e[0] == 0xed) { x.data.push_back(0xd0 | mch); x.data.push_back(e[2] & 0x7f); ev.push_back(x); }
      else if (e[0] == 0x90 && e[2] < 8 && hdr) {                     // SysEx slot
        unsigned long sp = d[tail + 2*e[2]] | (d[tail + 2*e[2] + 1] << 8);
        std::vector<unsigned char> sx;
        while (sp < len && d[sp] != 0xf7) sx.push_back(d[sp++]);
        if (!sx.empty()) {
          sx.push_back(0xf7);
          x.data.push_back(0xf0); vlq(x.data, sx.size());
          x.data.insert(x.data.end(), sx.begin(), sx.end());
          ev.push_back(x);
        }
      } else if (e[0] == 0xf9 || e[0] == 0xf8) {               // loop markers -> text meta
        const char *s = (e[0] == 0xf9) ? "loopStart" : "loopEnd";
        x.data.push_back(0xff); x.data.push_back(0x06); x.data.push_back(strlen(s));
        x.data.insert(x.data.end(), s, s + strlen(s));
        ev.push_back(x);
      }
      t += e[1];
    }
    if (t > maxt) maxt = t;
    for (size_t i = 0; i < ev.size(); i++) if (ev[i].t > maxt) maxt = ev[i].t;
    tracks.push_back(ev);
  }

  // conductor track: tempo + title
  std::vector<Ev> cond;
  Ev tm; tm.t = 0; tm.prio = 0;
  unsigned long us = 60000000UL / bpm;
  tm.data.push_back(0xff); tm.data.push_back(0x51); tm.data.push_back(3);
  tm.data.push_back(us >> 16); tm.data.push_back(us >> 8); tm.data.push_back(us);
  cond.push_back(tm);
  addtrack(smf, cond, maxt);
  for (size_t i = 0; i < tracks.size(); i++) addtrack(smf, tracks[i], maxt);
  return true;
}

#ifndef MMD_STANDALONE
namespace {
// CFileProvider that serves the converted SMF from memory
class MemProvider : public CFileProvider {
public:
  MemProvider(std::vector<unsigned char> &b) : buf(b) { }
  binistream *open(std::string) const { return new binisstream((void *)&buf[0], buf.size()); }
  void close(binistream *f) const { delete f; }
private:
  std::vector<unsigned char> &buf;
};
}

CPlayer *CmmdPlayer::factory(Copl *newopl) { return new CmmdPlayer(newopl); }

CmmdPlayer::~CmmdPlayer() { delete mid; }
bool CmmdPlayer::update() { return mid ? mid->update() : false; }
void CmmdPlayer::rewind(int subsong) { if (mid) mid->rewind(subsong); }
float CmmdPlayer::getrefresh() { return mid ? mid->getrefresh() : 0.0f; }
unsigned int CmmdPlayer::getinstruments() { return mid ? mid->getinstruments() : 0; }

bool CmmdPlayer::load(const std::string &filename, const CFileProvider &fp)
{
  if (filename.length() < 4 || !CFileProvider::extension(filename, ".mmd")) return false;
  binistream *f = fp.open(filename);
  if (!f) return false;
  unsigned long size = CFileProvider::filesize(f);
  if (size < 0x52 || size > 0x100000) { fp.close(f); return false; }
  std::vector<unsigned char> raw(size);
  for (unsigned long i = 0; i < size; i++) raw[i] = (unsigned char)f->readInt(1);
  fp.close(f);

  std::vector<unsigned char> smf;
  if (!mmd_to_smf(&raw[0], size, smf, title)) return false;

  MemProvider mp(smf);
  delete mid;
  mid = new CmidPlayer(opl);
  if (!mid->load("mmd.mid", mp)) { delete mid; mid = 0; return false; }
  return true;
}
#endif
