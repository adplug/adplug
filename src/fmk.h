/*
 * Adplug - Replayer for many OPL2/OPL3 audio file formats.
 * Copyright (C) 1999 - 2007 Simon Peter, <dn.tlp@gmx.net>, et al.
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
 * fmk.cpp - FM-Kingtracker v1.06 (.FMK) player
 *           by Ceroler Gray <cerolergray@gmail.com>
 *
 * NOTES:
 * The player is fully reverse engineered from FMKING.EXE
 *
 * REFERENCES:
 * FM-Kingtracker (freeware) Copyright (c) 1998,1999 Sami Wilenius
 * https://web.archive.org/web/20050905064338/http://www.kolumbus.fi/sami.wilenius/
 *
 */

#ifndef H_ADPLUG_FMKPLAYER
#define H_ADPLUG_FMKPLAYER

#include <binstr.h>
#include "player.h"
#include <vector>

struct instrument {
	char DOS_name[12];
	char instr_name[27];
	uint8_t Mam;
	uint8_t Cam;
	uint8_t Mle;
	uint8_t Cle;
	uint8_t Mat;
	uint8_t Cat;
	uint8_t Msu;
	uint8_t Csu;
	uint8_t Mwa;
	uint8_t Cwa;
	uint8_t Fee;
};

struct track {
	/*Base settings*/
	uint8_t init_pan_position;
	uint8_t pan_position;
	uint8_t type;
	uint8_t opl_ch;
	/*Playback data*/
	const int8_t* LFO_TABLE_PTR = nullptr;
	uint8_t cur_instr_index = 0x63;
	uint8_t cur_instr_Mam = 0;
	uint8_t cur_instr_Cam = 0;
	uint8_t cur_instr_Mat = 0;
	uint8_t cur_instr_Cat = 0;
	uint8_t cur_instr_Msu = 0;
	uint8_t cur_instr_Csu = 0;
	uint8_t cur_instr_Mle = 0;
	uint8_t cur_instr_Cle = 0;
	uint8_t cur_instr_Mwa = 0;
	uint8_t cur_instr_Cwa = 0;
	uint8_t cur_instr_Fee = 0;
	uint8_t base_Mle = 0;
	uint8_t base_Cle = 0;
	uint8_t cur_cmd = 0;
	uint8_t cur_cmd_info = 0;
	bool key_on = false;
	uint16_t note = 1;
	uint16_t fnum = 0;
	uint8_t new_target_note = 0;
	uint8_t target_note = 0;
	uint16_t target_fnum;
	uint8_t phase = 0;
	uint8_t cur_vol = 0;
	bool effect_active = 0;
	uint8_t slide_direction;
	bool zero_effect_val;
	uint8_t track_tick = 0;
};


struct row_cell {
	uint8_t note = 0xFF;
	uint8_t instr = 0xFF;
	uint8_t vol = 0xFF;
	uint8_t cmd;
	uint8_t cmd_info;
};

class CfmkPlayer : public CPlayer {
public:
	static CPlayer* factory(Copl* newopl);
	CfmkPlayer(Copl* newopl);
	~CfmkPlayer();
	bool load(const std::string& filename, const CFileProvider& fp);
	void rewind(int subsong);
	bool update();

	float getrefresh();
	std::string gettype();
	std::string gettitle();
	std::string getauthor();
	std::string getdesc();
	unsigned int getpatterns();
	unsigned int getpattern();
	unsigned int getorders();
	unsigned int getorder();
	unsigned int getrow();
	unsigned int getspeed();
	unsigned int getinstruments();
	std::string getinstrument(unsigned int n);

private:
	void fmk_opl_write(int reg, int val);
	void fmk_opl_write(int ch, int val, int reg);
	void handle_row();
	void next_row();
	void new_pattern();
	void handle_effects(track& track);

	// song status
	unsigned char* _data = nullptr;
	binisstream* m_data = nullptr;
	bool m_is_newtype;
	char m_song_name[29];
	char m_composer_name[29];
	bool m_if_stereo;
	bool m_if_opl3;
	bool m_if_rhythm;
	bool m_global_tremolo;
	bool m_global_vibrato;
	static const int BASE_SPEED = 50;
	uint8_t m_initial_speed;
	uint8_t m_order_count;
	uint8_t m_instrument_count;
	uint8_t m_pattern_count;
	std::vector<track> m_tracks;
	std::vector<instrument> m_instruments;
	std::vector<uint8_t> m_order_list;
	uint16_t m_song_message_ptr;
	std::vector<uint32_t> m_pattern_ptr;
	//playback status
	bool m_song_end = false;
	bool m_row_start;
	bool m_fifth_tick;
	bool m_break = false;
	uint64_t m_perm_tick = 0;
	uint8_t m_tick = 0;
	uint8_t m_current_speed;
	uint8_t m_current_order = 0;
	std::vector<row_cell> m_cur_pattern_data[64];
	uint8_t m_cur_row_index = 0;
	uint8_t m_target_row = 0;

};

#endif
