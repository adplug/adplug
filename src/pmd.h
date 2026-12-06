/*
 * Adplug - Replayer for many OPL2/OPL3 audio file formats.
 *
 * pmd.h - PMD (Professional Music Driver, IBM PC/OPL version 4.6a) player
 *
 * Format and replay algorithm derived by disassembling PMDIBM.COM v4.6a
 * (M.Kajihara / KAJA) and its front-end PMP.COM.
 */
#ifndef H_ADPLUG_PMD
#define H_ADPLUG_PMD

#include <string>
#include "player.h"

class CpmdPlayer : public CPlayer
{
public:
  static CPlayer *factory(Copl *newopl);

  CpmdPlayer(Copl *newopl) : CPlayer(newopl), data(0), datalen(0) { }
  ~CpmdPlayer() { delete [] data; }

  bool load(const std::string &filename, const CFileProvider &fp);
  bool update();
  void rewind(int subsong);
  float getrefresh();

  std::string gettype() { return std::string("Professional Music Driver (PMD) for OPL"); }
  std::string gettitle() { return title; }
  std::string getauthor() { return composer; }
  std::string getdesc() { return memo; }
  unsigned int getinstruments() { return ninst; }

private:
  enum { NPARTS = 9 };

  struct Part {
    unsigned ptr;         // current read pointer (file offset), 0 = unused
    unsigned loop;        // L-mark (file offset) or 0
    unsigned char len;    // tick counter
    unsigned char gate;   // key-off threshold
    unsigned short fnum;  // fnum | block<<10, 0 = rest
    short detune;         // FA / D5
    short lfo;            // current pitch LFO value
    short porta;          // portamento offset
    short portastep;
    short portarem;
    unsigned char vol;    // 0..63 (63 = loudest)
    signed char transpose;
    unsigned char lfo_delay, lfo_speed, lfo_step, lfo_times;     // running
    unsigned char lfo_delay0, lfo_speed0, lfo_step0, lfo_times0; // as set
    unsigned char flags;  // bit0 pitch LFO, bit1 volume LFO, bit2 no-restart, bit3 portamento
    unsigned char tmpvol; // temp volume +1, 0 = none
    unsigned char md_amount, md_cnt, md_cnt0;
    unsigned char lfo_sync;   // [+2e] bit1
    unsigned char inst;
    unsigned char endstate;   // 0 running, 1 looped, 3 ended
    unsigned char carrier;    // [+33]
    unsigned char tl1, tl2;   // [+34],[+35]
    unsigned char b0val;      // last 0xB0+n value
    unsigned char lfo_wave;   // [+3a]
    unsigned char keyoff;     // [+3c] 0 = key on, 0xff = key off
    unsigned char volmask;    // [+3d]
    unsigned char gateq;      // [+3e]
    unsigned char gatepct;    // [+3f]
  };

  unsigned char *data;      // mutable copy of the .M file (loop counters live in the data)
  unsigned char *orig;      // pristine copy for rewind
  unsigned datalen;
  unsigned char mode;       // file byte 0 (2 = native OPL)
  unsigned tonetab;         // file offset of in-file tone table, 0 = none
  unsigned ninst;
  std::string title, composer, memo;

  Part part[NPARTS];
  int cur;                  // current part 0..8 (== [140e]-1)
  unsigned char tie;        // [140f]
  unsigned char vtemp_flag; // [1410]
  unsigned char allend;     // [1411]
  unsigned short pitperiod; // [1430]
  unsigned char tempo;
  bool songend;
  unsigned subacc, subcount, subcount_last;

  // helpers
  unsigned char rb(unsigned o) const { return o < datalen ? data[o] : 0x80; }
  unsigned short rw(unsigned o) const { return rb(o) | (rb(o+1) << 8); }
  void w(unsigned char reg, unsigned char val) { opl->write(reg, val); }
  static unsigned char opoff(int ch);
  void setinst(Part &p, unsigned char id);
  void silence(Part &p);
  void keyoff_now(Part &p);
  void writefreq(Part &p);
  void writevol(Part &p);
  void tickpart(Part &p);
  void docommand(Part &p, unsigned char cmd);
  unsigned char transp(Part &p, unsigned char n);
  void setnote(Part &p, unsigned char n);
  void gatecalc(Part &p);
  void noteprep(Part &p, unsigned char n);
  void lfo_reset(Part &p);
  void lfo_tick(Part &p);
  void lfo_step(Part &p);
  void lfo_md(Part &p);
  void porta_step(Part &p);
  unsigned randscale(unsigned v);
  unsigned rndstate;
  void initparts();
};

#endif
