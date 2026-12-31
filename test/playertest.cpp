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
 * playertest.cpp - Test AdPlug replayers, by Simon Peter <dn.tlp@gmx.net>
 */

#include <math.h>
#include <stdlib.h>
#include <stdio.h>
#include <cstring>
#include <string>
#include <sys/stat.h>

#include "../src/adplug.h"
#include "../src/opl.h"

#if defined(MSDOS) || defined(_WIN32)
#	define DIR_DELIM	"\\"
#else
#	define DIR_DELIM	"/"
#endif

#define TEST_SUBDIR  "testmus"
#define REF_SUBDIR   "testref"
#define NUM_PASSES   2

/***** Local variables *****/

// List of all filenames to test
static const char *filelist[] = {
  "SONG1.sng",		// Adlib Tracker
  "2001.MKJ",		// MK-Jamz
  "ADAGIO.DFM",		// Digital-FM
  "adlibsp.s3m",	// Scream Tracker 3
  "ds9.s3m",		// Scream Tracker 3 (Bisqwit, AdMel + SCRS magic)
  "tstslide.s3m",	// Scream Tracker 3 (slide/portamento test)
  "ALLOYRUN.RAD",	// Reality AdLib Tracker (v1)
  "dystopia.rad",   // Reality AdLib Tracker (v2)
  "canonind.rad",   // Reality AdLib Tracker (v2 + MIDI)
  "nest-rxx.rad",   // Reality AdLib Tracker (v2), recursive RIFF command
  "nest-txx.rad",   // Reality AdLib Tracker (v2), recursive TRANSPOSE command
  "ARAB.BAM",		// Bob's AdLib Music
  "BEGIN.KSM",		// Ken Silverman
  "BOOTUP.M",		// Ultima 6
  "CHILD1.XSM",		// eXtra Simple Music
  "DTM-TRK1.DTM",	// DeFy Adlib Tracker
  "fdance03.dmo",	// TwinTrack
  "ice_thnk.sci",	// Sierra SCI0 (AdLib mask, bend, hold, 4B/4E)
  "cc1_arabic2.sci",	// Sierra SCI0 (heavy pitch bend, mixed MT-32/AdLib)
  "kq1_piano.sci",	// Sierra SCI0 (AdLib uses one channel; MT-32 parts filtered)
  "SQ5_0001.SCI",	// Sierra SCI1.1 (0xF0 digital track header)
  "SQ5_0029.SCI",	// Sierra SCI1.1 (no resource header)
  "inc.raw",		// RAW
  "crusader.raw",	// RAW (non-standard clock rate)
  "GENORI.LDS",		// Loudness (older)
  "loudness.lds",	// Loudness
  "MARIO.A2M",		// AdLib Tracker 2
  "AB_JULIA.A2T",	// Adlib Tracker 2 (tiny module v11)
  "fank5.a2m",      // Adlib Tracker 2 (v11)
  "fm-troni.a2m",   // Adlib Tracker 2 (v14)
  "mi1_elaine.laa",	// LucasArts MI1 (old AD dump)
  "mi2.laa",		// LucasArts
  "mi2_woodtick1.laa",	// LucasArts MI2 (globals, program slots, bend, loop)
  "michaeld.cmf",	// Creative Music Format
  "2.CMF",			// Creative Music Format (with transpose effect)
  "SNDTRACK.CMF",	// Creative Music Format (with note-off)
  "PLAYMUS1.SNG",	// SNGPlay
  "rat.xad",		// xad: rat
  "REVELAT.SNG",	// Faust Music Creator
  "SAILOR.CFF",		// Boomtracker
  "dune1_v0.dro", // DOSBox Raw OPL v0 (no version tag)
  "samur_v0.dro", // DOSBox Raw OPL v0 (no version tag)
  "samurai.dro",	// DOSBox Raw OPL v1.0 (one-byte hardware type)
  "doofus.dro",		// DOSBox Raw OPL v1.0 (four-byte hardware type)
  "dro_v2.dro",   // DOSBox Raw OPL v2.0
  "SCALES.SA2",		// Surprise! Adlib Tracker 2
  "SMKEREM.HSC",	// HSC-Tracker
  "TOCCATA.MAD",	// Mlat Adlib Tracker
  "TUBES.SAT",		// Surprise! Adlib Tracker
  "TU_BLESS.AMD",	// AMUSIC
  "VIB_VOL3.D00",	// EdLib Packed
  "TheAlibi.d00",       // EdLib, reheadered
  "WONDERIN.WLF",	// Apogee
  "bmf1_1.bmf",		// BMF (without XAD header)
  "bmf1_2.xad",		// xad: BMF
  "flash.xad",		// xad: flash
  "HIP_D.ROL",		// Visual Composer
  "hybrid.xad", 	// xad: hybrid
  "hyp.xad",		// xad: hyp
  "psi1.xad",		// xad: PSI
  "SATNIGHT.HSP",	// HSC Packed
  "blaster2.msc",	// AdLib MSCplay
  "RI051.RIX",		// Softstar RIX OPL Music
  "EOBSOUND.ADL",	// Westwood ADL v1
  "DUNE19.ADL",		// Westwood ADL v3
  "LOREINTR.ADL",	// Westwood ADL v4
  "DEMO4.JBM",		// JBM Adlib Music
  "menu.got",       // God of Thunder Music (at 140 Hz)
  "opensong.got",   // God of Thunder Music (at 120 Hz)
  "lines1.mus",		// AdLib MIDI Format (melodic mode)
  "tafa.mus",		// AdLib MIDI Format (rhythm mode)
  "revival.ims",	// IMPlay Song (standard bank)
  "go-_-go.ims",	// IMPlay Song (custom bank)
  "MU15UNP.MIX",    // Softstar MIX Format
  "MU18.MIX",       // Softstar MIX Format (packed)
  "Flying.mdi",		// AdLib MIDIPlay (melodic mode)
  "RIK6.MDI",		// AdLib MIDIPlay (rhythm mode)
  "NECRONOM.CMF",   // SoundFX Macs Opera CMF
  "YsBattle.vgm",	// Video Game Music 1.51 (OPL2)
  "MainBGM5.vgm",	// Video Game Music 1.51 (Dual OPL2)
  "BeyondSN.vgm",	// Video Game Music 1.51 (OPL3)
  "Restart.vgz",	// Video Game Music gzip-compressed (OPL3)
  "Sonic.vgz",		// Video Game Music gzip-compressed (OPL3)
  "RRThiel.vgz",	// Video Game Music gzip-compressed (OPL1)
  "NOTAG.vgm",		// Video Game Music 1.51 without GD3 tag
  "GALWAY.SOP",		// Note Sequencer v1.0 by sopepos
  "ending.sop",		// Note Sequencer v2.0 by sopepos
  "sop2pan.sop",		// Note Sequencer v2.0 panning
  "MORNING.HSQ",	// HERAD SDB v1 (HSQ packed)
  "GORBI2.SQX",		// HERAD SDB v1 (SQX packed)
  "ARRAKIS.SDB",	// HERAD SDB v1
  "SAVAGE.HSQ",		// HERAD SDB v1 (with instmode v2)
  "NEWSAN.HSQ",		// HERAD SDB v2 (HSQ packed)
  "NEWPAGA.HA2",	// HERAD SDB v2
  "WORMINTR.AGD",	// HERAD AGD
  "well.adl",		// Coktel Vision ADL
  "instmod.adl",	// Coktel Vision ADL (with instrument modification)
  "TEST16.MID",		// MIDI Type 0
  "GRABBAG.MID",	// MIDI Type 1
  "DREAMING.MID",	// MIDI Type 1, same-note retrigger
  "ACTION.PIS",		// Beni Tracker
  "CHIP.MTR",		// Master Tracker v1
  "AKMTEC.MTR",		// Master Tracker v2
  "logical.plx",	// Palladix Sound System
  "DEMO.XMI",       // XMI (Miles Design)
  "VACANCE.WM",     // Silky's MusicV WM
  "CHARGEN.CMF",    // Creative Music Format with midi-like drums on channel 9
  "CARPET.FMK",     // FM-Kingtracker
  "SURROUND.FMK",   // FM-Kingtracker (OPL3 stereo)
  "cruisin.fmk",    // FM-Kingtracker (slides, portamento, arpeggio)
  NULL
};

// String holding the relative path to the source directory
static const char *testdir;
static bool use_subdir = false;

/***** Testopl *****/

class Testopl: public Copl
{
public:
  Testopl(const std::string filename)
    : f(NULL)
  {
    setfile(filename);

    currType = TYPE_OPL3;
  }

  virtual ~Testopl()
  {
    if(f) fclose(f);
  }

  void setfile(const std::string filename = "")
  {
    writes = 0;
    if(f) { fclose(f); f = NULL; };
    if(filename.empty())
      return;
    f = fopen(filename.c_str(), "w");
    if(!f) std::cerr << "Error opening for writing: " << filename << std::endl;
  }

  void update(CPlayer *p)
  {
    if(!f) return;
    const float fl = p->getrefresh();
    const int in = roundf (fl * 100);
    fprintf(f, "r%d.%02d\n", in/100, in%100);
  }

  // template methods
  void write(int reg, int val)
  {
    writes++;
    if(reg > 255 || val > 255 || reg < 0 || val < 0)
      std::cerr << "Warning: The player is writing data out of range! (reg = "
    << std::hex << reg << ", val = " << val << ")" << std::dec << std::endl;
    if(!f) return;
    fprintf(f, "%x <- %x\n", reg, val);
  }

  void setchip(int n)
  {
    Copl::setchip(n);

    if(!f) return;
    fprintf(f, "setchip(%d)\n", n);
  }

  void init()
  {
    if(!f) return;
    fprintf(f, "init\n");
  }

  int getwrites() const
  {
    return writes;
  }

private:
  FILE	*f;
  int	writes;
};

/***** Local functions *****/

static bool dir_exists(std::string path)
{
  struct stat info;

  int rc = stat(path.c_str(), &info);

  if (rc != 0)
    return false;

  return (info.st_mode & S_IFDIR);
}

static bool diff(const std::string fn1, const std::string fn2)
  /*
   * Compares files 'fn1' and 'fn2' line by line and returns true if they are
   * equal or false otherwise. A line is at most 79 characters in length or the
   * comparison will fail.
   */
{
  FILE	*f1, *f2;
  bool	retval = true;

  // open both files
  if(!(f1 = fopen(fn1.c_str(), "r"))) return false;
  if(!(f2 = fopen(fn2.c_str(), "r"))) { fclose(f1); return false; }

  // compare both files line by line
  char	*s1 = (char *)malloc(80), *s2 = (char *)malloc(80);
  while(!(feof(f1) || feof(f2))) {
    if (!fgets(s1, 80, f1)) s1[0] = 0;
    if (!fgets(s2, 80, f2)) s2[0] = 0;
    if(strncmp(s1, s2, 79)) {
      retval = false;
      break;
    }
  }
  free(s1), free(s2);
  if(feof(f1) != feof(f2))
    retval = false;

  // close both files
  fclose(f1), fclose(f2);
  return retval;
}

static std::string gentestname(const std::string filename, int pass = 1)
{
#if defined(__WATCOMC__) || defined(DJGPP)
  std::string	testfn = tmpnam(NULL);
#else
  char buf[32];
  snprintf(buf, sizeof(buf), ".pass%d.test", pass);
  std::string testfn = filename + buf;
#endif
  return testfn;
}

static bool testplayer(const std::string filename)
  /*
   * Tests playback of file 'filename' by comparing its RAW output with a
   * prerecorded original and returns true if they match, false otherwise.
   */
{
  std::string	fn = std::string(testdir) + DIR_DELIM + filename;
  std::string	testfn = gentestname(filename);
  std::string	reffn = fn.substr(0, fn.find_last_of(".")) + ".ref";
  if(use_subdir) {
    fn.insert(fn.find_last_of(DIR_DELIM), DIR_DELIM TEST_SUBDIR);
    reffn.insert(reffn.find_last_of(DIR_DELIM), DIR_DELIM REF_SUBDIR);
  }
  Testopl	*opl = new Testopl(testfn);
  CPlayer	*p = CAdPlug::factory(fn, opl);

  if(!p) {
    std::cout << "Error loading: " << fn << std::endl;
    delete opl; return false;
  }

  // Output file information
  std::cout << "Testing format: " << p->gettype() << " - ";

  int fail = 0;
  for (int pass = 1; pass <= NUM_PASSES; pass++) {
    if (pass > 1) {
      testfn = gentestname(filename, pass);
      opl->setfile(testfn);
      p->rewind();
    }

    // Write whole file to disk
    while(p->update())
      opl->update(p);

    // Flush and close the current log file
    opl->setfile();

    if(diff(reffn, testfn))
      remove(std::string(testfn).c_str());
    else {
      fail = pass;
      break;
    }
  }

  /*
   * Make sure songlength() returns something meaningful
   * and that there were no real OPL chip writes during it.
   */
  int len_chk = 0;
  if(!fail) {
    unsigned long len = p->songlength();
    if(len == 0)
       fail = len_chk = 1;
    else if(opl->getwrites() > 0)
       fail = len_chk = 2;
  }

  delete p;
  delete opl;

  if(!fail) {
    std::cout << "OK\n";
    return true;
  } else {
    if(len_chk)
      std::cout << (len_chk == 1 ? "LENGTH FAIL\n" : "OPL WRITE LEAK\n");
    else
      std::cout << "PASS " << fail << " FAIL\n";
    return false;
  }
}

/***** Main program *****/

int main(int argc, char *argv[])
{
  int	i;
  bool	retval = true;

  // Set path to source directory
  testdir = getenv("testdir");
  if(!testdir) testdir = ".";

  use_subdir = dir_exists(std::string(testdir) + DIR_DELIM TEST_SUBDIR);

#ifdef DJGPP
  // DJGPP/DosEMU has weird behaviour when parsing command line arguments (adds path and name of executable as seperate vars)
  // Don't parse the rest by setting argument count to 1
  std::cout << "Warning: Running test with DJGPP, ignoring command line arguments, executing all test files!" << std::endl;
  argc = 1;
#endif
  // Try all files one by one
  if(argc > 1) {
    for(i = 1; i < argc; i++)
      if(!testplayer(argv[i]))
        retval = false;
  } else {
    for(i = 0; filelist[i] != NULL; i++)
      if(!testplayer(filelist[i]))
        retval = false;
  }
  return retval ? EXIT_SUCCESS : EXIT_FAILURE;
}
