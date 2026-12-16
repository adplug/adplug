/*
 * Adplug - Replayer for many OPL2/OPL3 audio file formats.
 *
 * mmd.h - MMD ("MIDI music data" as used by Princess Maker 2 / PM2 *.MMD)
 *
 * MMD is a Recomposer-style event list (not an SMF).  The file is converted
 * to a Standard MIDI File in memory and handed to AdPlug's own CmidPlayer,
 * which already owns the GM -> OPL instrument bank and the MIDI engine.
 */
#ifndef H_ADPLUG_MMD
#define H_ADPLUG_MMD

#include <string>
#include <vector>

// Converts an MMD image to an SMF (type 1, 48 ticks/quarter).  Returns false
// if the data is not a valid MMD file.  Pure function, no AdPlug dependency.
bool mmd_to_smf(const unsigned char *d, unsigned long len,
                std::vector<unsigned char> &smf, std::string &title);

#ifndef MMD_STANDALONE
#include "player.h"

class CmidPlayer;   // full definition only in mmd.cpp (mid.h has no include guard)

class CmmdPlayer : public CPlayer
{
public:
  static CPlayer *factory(Copl *newopl);

  CmmdPlayer(Copl *newopl) : CPlayer(newopl), mid(0) { }
  ~CmmdPlayer();

  bool load(const std::string &filename, const CFileProvider &fp);
  bool update();
  void rewind(int subsong);
  float getrefresh();

  std::string gettype()  { return "MMD (MIDI music data, via MIDI-to-OPL)"; }
  std::string gettitle() { return title; }
  unsigned int getinstruments();

private:
  CmidPlayer *mid;
  std::string title;
};
#endif

#endif
