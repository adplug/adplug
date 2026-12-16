/*
 * Adplug - Replayer for many OPL2/OPL3 audio file formats.
 *
 * pmd.cpp - PMD (Professional Music Driver, IBM PC/OPL v4.6a) player
 *
 * The file format and every algorithm below were taken from the 16-bit code
 * of PMDIBM.COM v4.6a (the resident driver; PMP.COM is only a loader that
 * calls the driver through INT 60h).  Comments such as "[+3c]" refer to the
 * field offset inside the driver's 0x5c-byte per-part work area, and
 * "(0xNNN)" to the routine's address in the COM image, to ease cross-checks.
 *
 * File layout (".M", OPL flavour):
 *   byte 0        mode: 2 = native OPL data (0 = converted PC-98 data)
 *   word[0..9]    part start offsets (FM1..FM9, R-part); a file offset is
 *                 (value + 1).  Parts starting with 0x80 are empty.
 *   word[10..11]  (R-part / extra pointers, unused here)
 *   word[12]      (only if word[0]==0x1a) offset of the in-file tone table
 *   tone table    records of 10 bytes: id, then the 9 OPL bytes
 *                 20/23 (op1,op2), 40/43, 60/63, 80/83, C0
 *   at (tone table - 4): word tag-table offset, byte version, 0xFE
 *   tag table     word offsets (+1) of NUL-terminated strings:
 *                 [PPS file (ver>=0x42)], PCM file, title, composer,
 *                 arranger, memo...
 *
 * Part stream: 0x00-0x7f note (hi nibble octave, low nibble key, 0xf rest)
 * followed by a length byte (ticks); 0x80 end of part; 0xB5-0xFF commands.
 * Tick rate: PIT count = 344 * (256 - tempo) at 1193182 Hz.
 */

#include <cstring>
#include <cstdlib>
#include "pmd.h"

static const unsigned short fnum_tab[12] = {
  0x159, 0x16d, 0x183, 0x19a, 0x1b2, 0x1cc, 0x1e8, 0x205, 0x223, 0x244, 0x267, 0x28b
};
static const unsigned char vol_tab[17] = {   // used by mode-0 data on parts 7-9
  0x00, 0x55, 0x57, 0x5a, 0x5d, 0x5f, 0x62, 0x65, 0x67, 0x6a, 0x6d, 0x6f, 0x72, 0x75, 0x77, 0x7a, 0x7d
};
static const unsigned char deftone[9] = {      // 0x13fb
  0x22, 0x21, 0x1b, 0x00, 0xf0, 0xf0, 0x0f, 0x0f, 0x0e
};

CPlayer *CpmdPlayer::factory(Copl *newopl)
{
  return new CpmdPlayer(newopl);
}

unsigned char CpmdPlayer::opoff(int ch)           // table at 0x13e0
{
  static const unsigned char t[9] = { 0, 1, 2, 8, 9, 10, 16, 17, 18 };
  return t[ch];
}

bool CpmdPlayer::load(const std::string &filename, const CFileProvider &fp)
{
  binistream *f = fp.open(filename);
  if (!f) return false;

  // extension check (".m")
  if (filename.length() < 3 ||
      (filename[filename.length()-2] != '.') ||
      (filename[filename.length()-1] != 'm' && filename[filename.length()-1] != 'M')) {
    fp.close(f); return false;
  }

  unsigned long size = fp.filesize(f);
  if (size < 0x20 || size > 0xc000) { fp.close(f); return false; }

  delete [] data;
  data = new unsigned char[size];
  orig = new unsigned char[size];
  datalen = size;
  for (unsigned long i = 0; i < size; i++) data[i] = (unsigned char)f->readInt(1);
  fp.close(f);
  memcpy(orig, data, size);

  mode = data[0];
  unsigned first = rw(1);
  if (mode > 2 || (first != 0x18 && first != 0x1a)) return false;
  for (int i = 0; i < 10; i++) if (rw(1 + 2*i) + 1u >= datalen) return false;

  // tone table / tags
  tonetab = 0; ninst = 0;
  title = composer = memo = "";
  if (first == 0x1a) {
    tonetab = rw(0x19) + 1;
    if (tonetab + 4 > datalen) { tonetab = 0; }
  }
  if (tonetab) {
    for (unsigned p = tonetab; p + 10 <= datalen; p += 10) {          // informational
      if (rb(p) == 0xff || (rb(p) == 0 && rb(p+1) == 0xff)) break;
      ninst++;
    }
    unsigned s = tonetab - 4;                                          // (0xfa7)
    unsigned char ver = rb(s + 2);
    if (ver == 0x40 || (rb(s + 3) == 0xfe && ver >= 0x41)) {
      unsigned tags = rw(s) + 1;
      int shift = (ver >= 0x42) ? 1 : 0;
      for (int i = 0; i < 8 && tags + 2*i + 1 < datalen; i++) {
        unsigned sp = rw(tags + 2*i);
        if (!sp) break;
        std::string str;
        for (unsigned q = sp + 1; q < datalen && data[q]; q++) str += (char)data[q];
        int idx = i - shift;
        if (idx == 1) title = str;
        else if (idx == 2) composer = str;
        else if (idx >= 4 && !str.empty()) { if (!memo.empty()) memo += "\n"; memo += str; }
      }
    }
  }

  rewind(0);
  return true;
}

void CpmdPlayer::rewind(int)
{
  memcpy(data, orig, datalen);
  opl->init();
  initparts();
}

void CpmdPlayer::initparts()                         // (0x1b8 .. 0x274)
{
  memset(part, 0, sizeof(part));
  for (int i = 0; i < NPARTS; i++) {
    Part &p = part[i];
    unsigned ptr = rw(1 + 2*i) + 1;
    p.ptr = (ptr < datalen && data[ptr] != 0x80) ? ptr : 0;
    p.len = 1;
    p.keyoff = 0xff;
    p.vol = 0x2c;
    p.carrier = 0x40;
  }
  tie = vtemp_flag = 0;
  songend = false;
  rndstate = 0;
  subacc = subcount = subcount_last = 0;

  w(0x04, 0x80); w(0x08, 0x00); w(0xbd, 0x00);       // (0x245)
  for (cur = 0; cur < NPARTS; cur++) {                // default tone on all channels
    Part &p = part[cur];
    unsigned char t[9];
    memcpy(t, deftone, 9);
    // (0xa45) – no silence/key-off here, only the tone registers
    int off = opoff(cur);
    w(0xc0 + cur, t[8]);
    unsigned char al = ((t[8] & 1) * 2 + 1) << 6;
    if (!(p.volmask & 0xf)) p.volmask = al;
    p.carrier = al;
    w(0x20 + off, t[0]); w(0x23 + off, t[1]);
    if (!(al & 0x80)) w(0x40 + off, t[2]);
    if (!(al & 0x40)) w(0x43 + off, t[3]);
    w(0x60 + off, t[4]); w(0x63 + off, t[5]);
    w(0x80 + off, t[6]); w(0x83 + off, t[7]);
    p.tl1 = t[2]; p.tl2 = t[3];
  }
  tempo = 0xc8;                                       // (0xcf2)
  pitperiod = 344 * (256 - tempo);
}

float CpmdPlayer::getrefresh()
{
  unsigned p = pitperiod ? pitperiod : 65536;
  return 1193182.0f / (float)p;
}

/* ---- OPL helpers ------------------------------------------------------- */

void CpmdPlayer::keyoff_now(Part &p)                  // (0xa29)
{
  if (!p.fnum) return;
  w(0xb0 + cur, p.b0val & 0x1f);
}

void CpmdPlayer::silence(Part &p)                     // (0xb12)
{
  int off = opoff(cur);
  w(0x40 + off, 0x3f); w(0x43 + off, 0x3f);
  w(0x60 + off, 0x0f); w(0x63 + off, 0x0f);
  w(0x80 + off, 0x0f); w(0x83 + off, 0x0f);
  w(0xb0 + cur, p.b0val & 0x1f);                      // (0xa30)
}

void CpmdPlayer::setinst(Part &p, unsigned char id)   // (0xa3f)
{
  silence(p);

  unsigned char t[9];
  memcpy(t, deftone, 9);
  if (mode == 2 && tonetab) {                         // (0xad2)
    unsigned q = tonetab;
    while (q + 10 <= datalen && rb(q) != id) {
      if (rb(q) == 0xff || (rb(q) == 0 && rb(q+1) == 0xff)) { q = 0; break; }
      q += 10;
    }
    if (q && q + 10 <= datalen)
      for (int i = 0; i < 9; i++) t[i] = data[q + 1 + i];
  }

  int off = opoff(cur);
  w(0xc0 + cur, t[8]);                                // (0xa45)
  unsigned char al = ((t[8] & 1) * 2 + 1) << 6;       // carrier slot mask
  if (!(p.volmask & 0xf)) p.volmask = al;
  p.carrier = al;
  w(0x20 + off, t[0]); w(0x23 + off, t[1]);
  if (!(al & 0x80)) w(0x40 + off, t[2]);              // modulator TL written now,
  if (!(al & 0x40)) w(0x43 + off, t[3]);              // carrier TL by writevol()
  w(0x60 + off, t[4]); w(0x63 + off, t[5]);
  w(0x80 + off, t[6]); w(0x83 + off, t[7]);
  p.tl1 = t[2]; p.tl2 = t[3];
}

void CpmdPlayer::writefreq(Part &p)                   // (0x8ea, 0x933)
{
  if (!p.fnum) return;
  unsigned cx = p.fnum & 0x1c00;
  int ax = (short)((p.fnum & 0x3ff) + p.porta);
  if (p.flags & 1) ax = (short)(ax + p.lfo);
  ax = (short)(ax + p.detune);

  for (;;) {
    if (ax < 0 || ax < 0x159) {
      if (cx < 0x400) { cx = 0; ax = 0x159; break; }
      cx -= 0x400; ax += 0x159;
    } else if (ax < 0x2b2) break;
    else {
      cx += 0x400;
      if (cx == 0x2000) { cx = 0x1c00; ax = 0x2b2; break; }
      ax -= 0x159;
    }
  }
  unsigned v = (unsigned)ax | cx;
  unsigned char hi = v >> 8;
  if (!p.keyoff) hi |= 0x20;
  w(0xa0 + cur, v & 0xff);
  w(0xb0 + cur, hi);
  p.b0val = hi;
}

void CpmdPlayer::writevol(Part &p)                    // (0x968, 0x9d9)
{
  unsigned char cl = p.tmpvol ? p.tmpvol - 1 : p.vol;  // (fade-out not modelled)
  unsigned char bh = 0, bl = 0xff;
  int ax = 0;
  if (cl && (p.flags & 2)) { bh = p.volmask & bl; ax = p.lfo; }
  cl = ~cl & 0x3f;
  bl &= p.carrier;

  int off = opoff(cur);
  for (int op = 0; op < 2; op++) {
    unsigned char reg = 0x40 + off + op * 3;
    unsigned char dl = op ? p.tl2 : p.tl1;
    unsigned char ch = dl & 0xc0;                      // KSL bits
    dl &= 0x3f;
    unsigned char c1 = bh >> 7; bh = (bh << 1) | c1;   // rol bh,1
    if (!c1) {
      unsigned char c2 = bl >> 7; bl = (bl << 1) | c2; // rol bl,1
      if (!c2) continue;                               // not a carrier: untouched
      dl += cl; if (dl >= 0x40) dl = 0x3f;
      w(reg, dl | ch);
    } else {
      unsigned char c2 = bl >> 7; bl = (bl << 1) | c2;
      if (c2) {                                        // carrier following volume
        dl += cl; if (dl >= 0x40) dl = 0x3f;
        w(reg, dl | ch);
      } else {                                         // modulator + volume LFO (0xa0a)
        // NB: the original reuses CH for the register number here, so the
        // register number (not the KSL bits) gets OR-ed in.  Kept as-is.
        int dx = dl - ax;
        if (dx < 0) w(reg, reg);
        else { if (dx >= 0x40) dx = 0x3f; w(reg, dx | reg); }
      }
    }
  }
}

/* ---- note handling ----------------------------------------------------- */

unsigned char CpmdPlayer::transp(Part &p, unsigned char al)   // (0x869)
{
  if (al == 0xf) return al;
  unsigned char dl = (unsigned char)p.transpose;
  if (!dl) return al;
  unsigned char bl = al & 0xf, bh = (al & 0xf0) >> 4;
  if (dl & 0x80) {
    unsigned s = bl + dl; bl = s & 0xff;
    if (!(s & 0x100)) {
      do { bh--; s = bl + 0xc; bl = s & 0xff; } while (!(s & 0x100));
    }
  } else {
    bl += dl;
    while (bl >= 0xc) { bh++; bl -= 0xc; }
  }
  return (unsigned char)(((bh << 4) | (bh >> 4)) | bl);
}

void CpmdPlayer::setnote(Part &p, unsigned char al)           // (0x8be)
{
  unsigned key = al & 0xf;
  if (key >= 12) { p.fnum = 0; return; }                      // rest (0xf)
  unsigned ch = ((al >> 2) | (al << 6)) & 0x1c;
  p.fnum = fnum_tab[key] | (ch << 8);
}

void CpmdPlayer::gatecalc(Part &p)                            // (0x41b)
{
  if (p.gatepct) p.gate = (((unsigned)p.len * p.gatepct) >> 8) + p.gateq;
  else p.gate = p.gateq;
}

void CpmdPlayer::lfo_reset(Part &p)                           // (0xc87)
{
  p.lfo = 0;
  p.lfo_delay = p.lfo_delay0; p.lfo_speed = p.lfo_speed0;
  p.lfo_step = p.lfo_step0;   p.lfo_times = p.lfo_times0;
  if (p.lfo_wave == 2 && p.lfo_delay == 0) lfo_tick(p);
}

void CpmdPlayer::noteprep(Part &p, unsigned char al)          // (0xc59)
{
  if ((al & 0xf) == 0xf) { tie = 0; return; }
  p.porta = 0;
  if (tie == 1) { tie = 0; return; }
  if ((p.flags & 3) && !(p.flags & 4)) lfo_reset(p);
}

unsigned CpmdPlayer::randscale(unsigned cx)                   // (0xc3d)
{
  rndstate = (0x103 * rndstate + 3) & 0x7fff;
  return (unsigned)(((unsigned long)rndstate * cx) / 0x7fff);
}

void CpmdPlayer::lfo_md(Part &p)                              // (0xc19)
{
  if (--p.md_cnt != 0) return;
  p.md_cnt = p.md_cnt0;
  int v = (signed char)p.lfo_step;
  v = (v < 0) ? v - (signed char)p.md_amount : v + (signed char)p.md_amount;
  if (v > 127 || v <= -128) return;
  p.lfo_step = (unsigned char)v;
}

void CpmdPlayer::lfo_step(Part &p)                            // (0xb70)
{
  if (p.lfo_wave == 2) {                                      // square (0xbdf)
    p.lfo = (short)((signed char)p.lfo_step * (signed char)p.lfo_times);
    if (p.lfo_speed != 1) { p.lfo_speed--; return; }
    p.lfo_speed = p.lfo_speed0;
    lfo_md(p);
    p.lfo_step = -p.lfo_step;
    return;
  }
  if (p.lfo_speed != 1) { p.lfo_speed--; return; }
  p.lfo_speed = p.lfo_speed0;

  if (p.lfo_wave == 0) {                                      // triangle
    p.lfo += (signed char)p.lfo_step;
    if (p.lfo == 0) lfo_md(p);
    unsigned char al = p.lfo_times;
    if (al == 0xff) return;
    if (--al != 0) { p.lfo_times = al; return; }
    p.lfo_times = p.lfo_times0 * 2;
    p.lfo_step = -p.lfo_step;
  } else if (p.lfo_wave == 1) {                               // sawtooth (0xbb8)
    p.lfo += (signed char)p.lfo_step;
    unsigned char al = p.lfo_times;
    if (al == 0xff) return;
    if (--al != 0) { p.lfo_times = al; return; }
    p.lfo = -p.lfo;
    lfo_md(p);
    p.lfo_times = p.lfo_times0 * 2;
  } else {                                                    // random (0xbff)
    int s = (signed char)p.lfo_step; if (s < 0) s = -s;
    unsigned prod = (s * p.lfo_times) & 0xffff;
    p.lfo = (short)(randscale((prod * 2) & 0xffff) - prod);
    lfo_md(p);
  }
}

void CpmdPlayer::lfo_tick(Part &p)                            // (0xb4e)
{
  if (p.lfo_delay) { p.lfo_delay--; return; }
  if (p.lfo_sync & 2) {
    unsigned char n = (unsigned char)(subcount - subcount_last);
    while (n--) lfo_step(p);
  } else lfo_step(p);
}

void CpmdPlayer::porta_step(Part &p)                          // (0x5c8)
{
  p.porta += p.portastep;
  if (p.portarem == 0) return;
  if (p.portarem > 0) { p.portarem--; p.porta++; }
  else { p.portarem++; p.porta--; }
}

/* ---- command interpreter (table at 0x4ae, index = 0xff - cmd) ----------- */

void CpmdPlayer::docommand(Part &p, unsigned char cmd)
{
  unsigned &si = p.ptr;
  unsigned char a;
  bool hi = (mode == 0 && cur >= 6);   // PC-98 data on parts 7..9: depths scaled

  switch (cmd) {
  case 0xff: a = rb(si++); p.inst = a; setinst(p, a); break;
  case 0xfe: p.gateq = rb(si++); break;
  case 0xfd:
    a = rb(si++);
    if (hi) a = (a <= 16) ? vol_tab[a] : 0;
    p.vol = (a >= 0x40) ? a - 0x40 : 0;
    break;
  case 0xfc:                                                   // tempo (0x6f2)
    a = rb(si++);
    if (a >= 0xfb) { si++; break; }
    tempo = a;
    { unsigned v = 344u * ((256 - a) & 0xff); pitperiod = v > 0xffff ? 0xffff : v; }
    break;
  case 0xfb: tie = 1; break;
  case 0xfa: case 0xd5: {                                      // detune set / add
    int v = (short)rw(si); si += 2;
    if (hi) v >>= 1;
    if (mode != 2) v >>= 1;
    p.detune = (cmd == 0xfa) ? v : (short)(p.detune + v);
    break; }
  case 0xf9: { unsigned c = rw(si) + 2; si += 2; if (c < datalen) data[c] = 0; break; }
  case 0xf8: {                                                 // loop end (0x765)
    a = rb(si++);
    if (a == 0) { si++; p.endstate = 1; si = rw(si) + 3; break; }
    unsigned char cnt = ++data[si < datalen ? si : 0];
    si++;
    if (cnt == a) si += 2; else si = rw(si) + 3;
    break; }
  case 0xf7: {                                                 // loop exit (0x791)
    unsigned bx = rw(si) + 1; si += 2;
    unsigned char dl = rb(bx) - 1;
    if (dl == rb(bx + 1)) si = bx + 1 + 3;
    break; }
  case 0xf6: p.loop = si; break;
  case 0xf5: p.transpose = (signed char)rb(si++); break;
  case 0xf4: a = p.vol + 4; p.vol = a < 0x40 ? a : 0x3f; break;
  case 0xf3: a = p.vol; p.vol = a >= 4 ? a - 4 : 0; break;
  case 0xf2:                                                   // LFO set (0x815)
    p.lfo_delay = p.lfo_delay0 = rb(si++);
    p.lfo_speed = p.lfo_speed0 = rb(si++);
    { signed char s = (signed char)rb(si++);
      if (hi) s >>= 1;
      if (mode != 2) s >>= 1;
      p.lfo_step = p.lfo_step0 = (unsigned char)s; }
    p.lfo_times = p.lfo_times0 = rb(si++);
    lfo_reset(p);
    break;
  case 0xf1:                                                   // LFO switch (0x84d)
    a = rb(si++);
    if (a & 0xf8) a = 1;
    p.flags = (p.flags & 0xf8) | (a & 7);
    lfo_reset(p);
    break;
  case 0xef: { unsigned char r = rb(si++); a = rb(si++); w(r, a); break; }
  case 0xe7: p.transpose += (signed char)rb(si++); break;
  case 0xe3: case 0xe2: {                                      // volume +/- n
    a = rb(si++); if (hi) a <<= 2;
    if (cmd == 0xe3) { a += p.vol; p.vol = a < 0x40 ? a : 0x3f; }
    else p.vol = (p.vol >= a) ? p.vol - a : 0;
    break; }
  case 0xe0: w(0xbd, (rb(si++) & 3) << 6); break;             // AM/VIB depth
  case 0xdf: si++; break;                                      // clock (Z)
  case 0xde: case 0xdd: {                                      // one-note volume
    a = rb(si++); if (hi) a <<= 2;
    if (cmd == 0xde) { a += p.vol; if (a >= 0x40) a = 0x3f; }
    else a = (p.vol >= a) ? p.vol - a : 0;
    p.tmpvol = a + 1;
    vtemp_flag = 1;
    break; }
  case 0xdc: case 0xdb: si++; break;                           // status byte
  case 0xd6:                                                   // MD (0x5aa)
    a = rb(si++); p.md_cnt = p.md_cnt0 = a;
    a = rb(si++); if (mode == 0 && cur >= 6) a = (signed char)a >> 2;
    p.md_amount = a;
    break;
  case 0xd3: case 0xd2: si++; break;                           // SE trigger, fade (not modelled)
  case 0xcb: p.lfo_wave = rb(si++); break;
  case 0xca: p.lfo_sync = (rb(si++) & 1) << 1; break;
  case 0xc5:                                                   // volume mask (0x551)
    a = rb(si++) & 3;
    p.volmask = a ? ((a << 6) | 0x0f) : p.carrier;
    break;
  case 0xc4: p.gatepct = rb(si++); break;
  case 0xc0: a = rb(si++); if (a >= 2) si++; break;
  default: {
    // pure "skip N bytes" commands (stubs at 0x54a-0x550)
    static const struct { unsigned char c, n; } skips[] = {
      {0xf0,4},{0xee,1},{0xed,1},{0xec,1},{0xeb,1},{0xea,1},{0xe9,1},{0xe8,1},
      {0xe6,1},{0xe5,2},{0xe4,1},{0xe1,1},{0xd9,1},{0xd8,1},{0xd7,1},{0xd4,1},
      {0xd1,1},{0xd0,1},{0xcf,1},{0xce,6},{0xcd,5},{0xcc,1},{0xc9,1},{0xc8,3},
      {0xc7,3},{0xc6,6},{0xc3,2},{0xc2,1},{0xc1,0},{0xbf,4},{0xbe,1},{0xbd,2},
      {0xbc,1},{0xbb,1},{0xba,1},{0xb9,1},{0xb8,2},{0xb7,1},{0xb6,1},{0xb5,2}
    };
    for (unsigned i = 0; i < sizeof(skips)/sizeof(skips[0]); i++)
      if (skips[i].c == cmd) { si += skips[i].n; return; }
    // below 0xb5 the original table runs into code: treat as end of part
    si = (si > 0) ? si - 1 : 0;
    p.endstate = 3; p.loop = 0;
    data[si < datalen ? si : 0] = 0x80;
    break; }
  }
}

/* ---- per-part tick (0x34f) --------------------------------------------- */

void CpmdPlayer::tickpart(Part &p)
{
  if (!p.ptr) return;
  unsigned char al = --p.len;

  if (!(p.keyoff & 1) && al <= p.gate && rb(p.ptr) != 0xfb) {
    keyoff_now(p);
    p.keyoff = 0xff;
  }

  if (al != 0) {                                               // (0x3df)
    unsigned char cl = p.flags;
    if (cl & 3) lfo_tick(p);
    if (cl & 9) {
      if (cl & 8) porta_step(p);
      writefreq(p);
    }
    if (p.flags & 2) writevol(p);
  } else {
    p.flags &= ~8;
    bool notetail = false;
    for (;;) {
      unsigned char c = rb(p.ptr++);
      if (c < 0x80) {                                          // note (0x3a6)
        noteprep(p, c);
        c = transp(p, c);
        setnote(p, c);
        p.len = rb(p.ptr++);
        gatecalc(p);
        notetail = true;
        break;
      } else if (c == 0x80) {
        p.ptr--;
        p.endstate = 3;
        if (!p.loop) break;                                    // part finished
        p.ptr = p.loop;
        p.endstate = 1;
      } else if (c == 0xda) {                                  // portamento (0x5e4)
        unsigned char n1 = rb(p.ptr++);
        noteprep(p, n1);
        n1 = transp(p, n1); setnote(p, n1);
        unsigned start = p.fnum;
        unsigned char n2 = rb(p.ptr++);
        n2 = transp(p, n2); setnote(p, n2);
        unsigned target = p.fnum;
        p.fnum = start;
        int ax = 0;
        signed char d = (signed char)(((target >> 8) & 0x1c) - ((start >> 8) & 0x1c));
        if (d) { d >>= 2; ax = (short)(d * 0x159); }
        ax = (short)(ax + (int)(target & 0x3ff) - (int)(start & 0x3ff));
        p.len = rb(p.ptr++);
        gatecalc(p);
        if (p.len) {
          p.portastep = (short)(ax / p.len);
          p.portarem  = (short)(ax % p.len);
        } else p.portastep = p.portarem = 0;
        p.flags |= 8;
        notetail = true;
        break;
      } else docommand(p, c);
    }

    if (notetail) {                                            // (0x3b6)
      writevol(p);
      p.keyoff = 0;
      writefreq(p);
      if (p.fnum && p.tmpvol) {
        if (vtemp_flag == 1) vtemp_flag = 0;                   // keep for this note
        else { p.tmpvol = 0; writevol(p); }
      }
    } else {
      // reached end of a non-looping part: keep sounding state, (0x3df)
      unsigned char cl = p.flags;
      if (cl & 3) lfo_tick(p);
      if (cl & 9) { if (cl & 8) porta_step(p); writefreq(p); }
      if (p.flags & 2) writevol(p);
    }
  }
  allend &= p.endstate;
  vtemp_flag = 0;
}

/* ---- main tick (0x2ab) --------------------------------------------------- */

bool CpmdPlayer::update()
{
  allend = 3;
  for (cur = 0; cur < NPARTS; cur++) tickpart(part[cur]);

  if (allend) {                                                // (0x31b)
    for (int i = 0; i < NPARTS; i++)
      if (part[i].endstate != 3) part[i].endstate = 0;
    songend = true;                                            // looped, or all parts ended
  }

  // (0x12b4/0x1259): sub-tick counter used by LFO sync (CA command)
  subcount_last = subcount;
  subacc += pitperiod ? pitperiod : 65536;
  while (subacc >= 0x533b) { subacc -= 0x533b; subcount++; }

  return !songend;
}
