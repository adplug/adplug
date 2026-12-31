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

#include "fmk.h"
#include <vector>


static const uint16_t g_fmk_fnum[12] = { 345,365,387,410,
										 435,460,488,517,
										 547,580,615,651 };

static const uint8_t g_speed_table[16] = { 0, 1, 3, 5, 
										   7, 9, 11, 13, 
										   15, 17, 19, 21, 
										   23, 25, 27, 29 };

// N01 SINE WAVE LFO
static const int8_t g_sine_lfo[256] = {
	   1,    4,    7,   10,   13,   16,   20,   23,   26,   29,   32,   35,   38,   41,   44,   47,
	  49,   52,   55,   58,   61,   63,   66,   69,   71,   74,   76,   79,   81,   84,   86,   88,
	  90,   93,   95,   97,   99,  101,  103,  104,  106,  108,  109,  111,  112,  114,  115,  116,
	 118,  119,  120,  121,  122,  123,  123,  124,  125,  125,  126,  126,  126,  127,  127,  127,
	 127,  127,  127,  127,  126,  126,  125,  125,  124,  124,  123,  122,  121,  120,  119,  118,
	 117,  116,  114,  113,  112,  110,  108,  107,  105,  103,  101,  100,   98,   96,   93,   91,
	  89,   87,   85,   82,   80,   77,   75,   72,   70,   67,   65,   62,   59,   56,   53,   51,
	  48,   45,   42,   39,   36,   33,   30,   27,   24,   21,   18,   15,   12,    8,    5,    2,
	  -1,   -4,   -7,  -10,  -13,  -16,  -20,  -23,  -26,  -29,  -32,  -35,  -38,  -41,  -44,  -47,
	 -49,  -52,  -55,  -58,  -61,  -63,  -66,  -69,  -71,  -74,  -76,  -79,  -81,  -84,  -86,  -88,
	 -90,  -93,  -95,  -97,  -99, -101, -103, -104, -106, -108, -109, -111, -112, -114, -115, -116,
	-118, -119, -120, -121, -122, -123, -123, -124, -125, -125, -126, -126, -126, -127, -127, -127,
	-127, -127, -127, -127, -126, -126, -125, -125, -124, -124, -123, -122, -121, -120, -119, -118,
	-117, -116, -114, -113, -112, -110, -108, -107, -105, -103, -101, -100,  -98,  -96,  -93,  -91,
	 -89,  -87,  -85,  -82,  -80,  -77,  -75,  -72,  -70,  -67,  -65,  -62,  -59,  -56,  -53,  -51,
	 -48,  -45,  -42,  -39,  -36,  -33,  -30,  -27,  -24,  -21,  -18,  -15,  -12,   -8,   -5,   -2
};

// N02 RAMP DOWN LFO
static const int8_t g_ramp_down_lfo[256] = {
	 127,  126,  125,  124,  123,  122,  121,  120,  119,  118,  117,  116,  115,  114,  113,  112,
	 111,  110,  109,  108,  107,  106,  105,  104,  103,  102,  101,  100,   99,   98,   97,   96,
	  95,   94,   93,   92,   91,   90,   89,   88,   87,   86,   85,   84,   83,   82,   81,   80,
	  79,   78,   77,   76,   75,   74,   73,   72,   71,   70,   69,   68,   67,   66,   65,   64,
	  63,   62,   61,   60,   59,   58,   57,   56,   55,   54,   53,   52,   51,   50,   49,   48,
	  47,   46,   45,   44,   43,   42,   41,   40,   39,   38,   37,   36,   35,   34,   33,   32,
	  31,   30,   29,   28,   27,   26,   25,   24,   23,   22,   21,   20,   19,   18,   17,   16,
	  15,   14,   13,   12,   11,   10,    9,    8,    7,    6,    5,    4,    3,    2,    1,    0,
	  -1,   -2,   -3,   -4,   -5,   -6,   -7,   -8,   -9,  -10,  -11,  -12,  -13,  -14,  -15,  -16,
	 -17,  -18,  -19,  -20,  -21,  -22,  -23,  -24,  -25,  -26,  -27,  -28,  -29,  -30,  -31,  -32,
	 -33,  -34,  -35,  -36,  -37,  -38,  -39,  -40,  -41,  -42,  -43,  -44,  -45,  -46,  -47,  -48,
	 -49,  -50,  -51,  -52,  -53,  -54,  -55,  -56,  -57,  -58,  -59,  -60,  -61,  -62,  -63,  -64,
	 -65,  -66,  -67,  -68,  -69,  -70,  -71,  -72,  -73,  -74,  -75,  -76,  -77,  -78,  -79,  -80,
	 -81,  -82,  -83,  -84,  -85,  -86,  -87,  -88,  -89,  -90,  -91,  -92,  -93,  -94,  -95,  -96,
	 -97,  -98,  -99, -100, -101, -102, -103, -104, -105, -106, -107, -108, -109, -110, -111, -112,
	-113, -114, -115, -116, -117, -118, -119, -120, -121, -122, -123, -124, -125, -126, -127, -127
};

// N03 SQUARE WAVE LFO
static const int8_t g_square_lfo[256] = {
	 127,  127,  127,  127,  127,  127,  127,  127,  127,  127,  127,  127,  127,  127,  127,  127,
	 127,  127,  127,  127,  127,  127,  127,  127,  127,  127,  127,  127,  127,  127,  127,  127,
	 127,  127,  127,  127,  127,  127,  127,  127,  127,  127,  127,  127,  127,  127,  127,  127,
	 127,  127,  127,  127,  127,  127,  127,  127,  127,  127,  127,  127,  127,  127,  127,  127,
	 127,  127,  127,  127,  127,  127,  127,  127,  127,  127,  127,  127,  127,  127,  127,  127,
	 127,  127,  127,  127,  127,  127,  127,  127,  127,  127,  127,  127,  127,  127,  127,  127,
	 127,  127,  127,  127,  127,  127,  127,  127,  127,  127,  127,  127,  127,  127,  127,  127,
	 127,  127,  127,  127,  127,  127,  127,  127,  127,  127,  127,  127,  127,  127,  127, -127,
	-127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127,
	-127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127,
	-127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127,
	-127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127,
	-127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127,
	-127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127,
	-127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127,
	-127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127
};

// N04 ABS-SINE LFO
static const int8_t g_abs_sine_lfo[256] = {
	   3,    6,    9,   12,   16,   19,   22,   25,   28,   31,   34,   37,   40,   43,   46,   49,
	  51,   54,   57,   60,   63,   65,   68,   71,   73,   76,   78,   81,   83,   85,   88,   90,
	  92,   94,   96,   98,  100,  102,  104,  106,  107,  109,  111,  112,  113,  115,  116,  117,
	 118,  120,  121,  122,  122,  123,  124,  125,  125,  126,  126,  126,  127,  127,  127,  127,
	 127,  127,  127,  126,  126,  126,  125,  125,  124,  123,  122,  122,  121,  120,  118,  117,
	 116,  115,  113,  112,  111,  109,  107,  106,  104,  102,  100,   98,   96,   94,   92,   90,
	  88,   85,   83,   81,   78,   76,   73,   71,   68,   65,   63,   60,   57,   54,   51,   49,
	  46,   43,   40,   37,   34,   31,   28,   25,   22,   19,   16,   12,    9,    6,    3,    0,
	   3,    6,    9,   12,   16,   19,   22,   25,   28,   31,   34,   37,   40,   43,   46,   49,
	  51,   54,   57,   60,   63,   65,   68,   71,   73,   76,   78,   81,   83,   85,   88,   90,
	  92,   94,   96,   98,  100,  102,  104,  106,  107,  109,  111,  112,  113,  115,  116,  117,
	 118,  120,  121,  122,  122,  123,  124,  125,  125,  126,  126,  126,  127,  127,  127,  127,
	 127,  127,  127,  126,  126,  126,  125,  125,  124,  123,  122,  122,  121,  120,  118,  117,
	 116,  115,  113,  112,  111,  109,  107,  106,  104,  102,  100,   98,   96,   94,   92,   90,
	  88,   85,   83,   81,   78,   76,   73,   71,   68,   65,   63,   60,   57,   54,   51,   49,
	  46,   43,   40,   37,   34,   31,   28,   25,   22,   19,   16,   12,    9,    6,    3,    0
};

// N05 PULSE-SINE LFO
static const int8_t g_pulse_sine_lfo[256] = {
	   1,    4,    7,   10,   13,   16,   20,   23,   26,   29,   32,   35,   38,   41,   44,   47,
	  49,   52,   55,   58,   61,   63,   66,   69,   71,   74,   76,   79,   81,   84,   86,   88,
	  90,   93,   95,   97,   99,  101,  103,  104,  106,  108,  109,  111,  112,  114,  115,  116,
	 118,  119,  120,  121,  122,  123,  123,  124,  125,  125,  126,  126,  126,  127,  127,  127,
	   1,    4,    7,   10,   13,   16,   20,   23,   26,   29,   32,   35,   38,   41,   44,   47,
	  49,   52,   55,   58,   61,   63,   66,   69,   71,   74,   76,   79,   81,   84,   86,   88,
	  90,   93,   95,   97,   99,  101,  103,  104,  106,  108,  109,  111,  112,  114,  115,  116,
	 118,  119,  120,  121,  122,  123,  123,  124,  125,  125,  126,  126,  126,  127,  127,  127,
	   1,    4,    7,   10,   13,   16,   20,   23,   26,   29,   32,   35,   38,   41,   44,   47,
	  49,   52,   55,   58,   61,   63,   66,   69,   71,   74,   76,   79,   81,   84,   86,   88,
	  90,   93,   95,   97,   99,  101,  103,  104,  106,  108,  109,  111,  112,  114,  115,  116,
	 118,  119,  120,  121,  122,  123,  123,  124,  125,  125,  126,  126,  126,  127,  127,  127,
	   1,    4,    7,   10,   13,   16,   20,   23,   26,   29,   32,   35,   38,   41,   44,   47,
	  49,   52,   55,   58,   61,   63,   66,   69,   71,   74,   76,   79,   81,   84,   86,   88,
	  90,   93,   95,   97,   99,  101,  103,  104,  106,  108,  109,  111,  112,  114,  115,  116,
	 118,  119,  120,  121,  122,  123,  123,  124,  125,  125,  126,  126,  126,  127,  127,  127
};


CfmkPlayer::CfmkPlayer(Copl* newopl) : CPlayer(newopl) {};
CfmkPlayer::~CfmkPlayer() {
	if(m_data) delete m_data;
	if (_data) delete[] _data;
}

CPlayer* CfmkPlayer::factory(Copl* newopl) {
	return new CfmkPlayer(newopl);
}

void normalize_name(char* str) {
	int i = 0;
	for (; i < 28; i++) {
		if (str[i] < 0x20 || str[i] == 0x7F) break;
	}
	while (i > 0 && str[i - 1] == 0x20) i--;

	str[i] = '\0';
}

void CfmkPlayer::fmk_opl_write(int reg, int val) {
	opl->setchip(!!(reg & 0x100));
	opl->write(reg & 0xFF, val);
}
void CfmkPlayer::fmk_opl_write(int ch, int val, int reg) {
	if (ch == 0 || ch >= 19) return;
	int real_reg = 0;
	if (reg == 0xA0 || reg == 0xB0 || reg == 0xC0) {
		real_reg = reg + (((ch - 1) % 9) | ((ch > 9) << 8));
	}
	else {
		real_reg = reg + ((op_table[(ch - 1) % 9]) | ((ch > 9) << 8));
	}
	
	opl->setchip(!!(real_reg & 0x100));
	opl->write(real_reg & 0xFF, val);
}

bool CfmkPlayer::load(const std::string& filename, const CFileProvider& fp) {
	binistream* f = fp.open(filename);
	if (!f) return false;
	char magic[3]{ 0 };
	f->setFlag(binio::BigEndian, false);
	f->readString(magic, 3);
	if (strncmp(magic, "FMK!", 3)) return false;
	f->seek(60);
	if (f->readInt(1) != 0xF4) return false;
	m_is_newtype = f->readInt(1) - 1;
	m_is_newtype ? m_tracks.resize(18) : m_tracks.resize(20);
	for (std::vector<row_cell>& cell : m_cur_pattern_data) {
		m_is_newtype ? cell.resize(18) : cell.resize(20);
	}
	f->seek(4);
	f->readString(m_song_name, 28);
	f->readString(m_composer_name, 28);
	m_song_name[28] = '\0';
	m_composer_name[28] = '\0';
	normalize_name(m_song_name);
	normalize_name(m_composer_name);
	f->seek(62);
	uint8_t global_vars = f->readInt(1);
	m_if_stereo = global_vars & 0b00001;
	m_if_opl3 = global_vars & 0b00010;
	m_if_rhythm = global_vars & 0b00100;
	m_global_tremolo = global_vars & 0b01000;
	m_global_vibrato = global_vars & 0b10000;
	f->seek(64);
	m_initial_speed = f->readInt(1);
	f->seek(74);
	m_order_count = f->readInt(1);
	m_instrument_count = f->readInt(1);
	m_pattern_count = f->readInt(1);
	size_t n = 0;
	for (int i = 0; i < 5; i++) {
		uint8_t pan_set = f->readInt(1);
		for (int j = 0; j < 4 && n < m_tracks.size(); j++) {
			switch ((pan_set & (0b11 << (j * 2))) >> (j * 2)) {
			case 0:
				m_tracks[n].init_pan_position = 0x20;
				m_tracks[n].pan_position = 0x20;
				break;
			case 1:
				m_tracks[n].init_pan_position = 0x30;
				m_tracks[n].pan_position = 0x30;
				break;
			case 2:
				m_tracks[n].init_pan_position = 0x10;
				m_tracks[n].pan_position = 0x10;
				break;
			}
			n++;
		}
	}
	for (track& track : m_tracks) {
		uint8_t init_setting = f->readInt(1);
		track.type = init_setting & 0b111;
		track.opl_ch = init_setting >> 3;
	}
	long order_pos = f->pos();
	if (m_order_count) {
		for (int i = 0; i < m_order_count; i++) {
			uint8_t o = f->readInt(1);
			if (o == 0xFF) break;
			m_order_list.push_back(o);
		}
	}
	f->seek(order_pos + m_order_count);
	if (!m_order_list.size()) return false;
	m_song_message_ptr = f->readInt(2);
	std::vector<uint16_t> instr_ptr;
	if (m_instrument_count) {
		instr_ptr.resize(m_instrument_count);
		m_instruments.resize(m_instrument_count);
		f->readString((char*)instr_ptr.data(), m_instrument_count * 2);
	}
	if (m_pattern_count) {
		m_pattern_ptr.resize(m_pattern_count);
		f->readString((char*)m_pattern_ptr.data(), m_pattern_count * 4);
	}
	for (int i = 0; i < m_instrument_count; i++) {
		f->seek(instr_ptr[i]);
		f->readString((char*)m_instruments.data() + i*50, 50);
	}
	f->seek(0);
	unsigned long filesize = fp.filesize(f);
	_data = new unsigned char[filesize];
	f->readString((char*)_data, filesize);
	m_data = new binisstream(_data, filesize);
	if (!m_data) return false;
	m_data->setFlag(binio::BigEndian, false);
	fp.close(f);
	rewind(0);
	return true;


}



void CfmkPlayer::rewind(int subsong) {
	opl->init();
	fmk_opl_write(0x1, 0x20);
	fmk_opl_write(0x105, m_if_opl3);
	fmk_opl_write(0x8, 0x40);
	fmk_opl_write(0xBD, (m_global_tremolo << 7) | (m_global_vibrato << 6) | (m_if_rhythm << 5));
	uint8_t four_op_enable = 0;
	for (track& track : m_tracks) {
		if (track.type == 6) {
			if (track.opl_ch - 1 == 0 || track.opl_ch - 1 == 3) four_op_enable |= 0x1;
			if (track.opl_ch - 1 == 1 || track.opl_ch - 1 == 4) four_op_enable |= 0x2;
			if (track.opl_ch - 1 == 2 || track.opl_ch - 1 == 5) four_op_enable |= 0x4;
			if (track.opl_ch - 1 == 9 || track.opl_ch - 1 == 12) four_op_enable |= 0x8;
			if (track.opl_ch - 1 == 10 || track.opl_ch - 1 == 13) four_op_enable |= 0x10;
			if (track.opl_ch - 1 == 11 || track.opl_ch - 1 == 14) four_op_enable |= 0x20;
		}
		if (m_if_stereo) {
			fmk_opl_write((0xC0 + (track.opl_ch - 1) % 9) | ((track.opl_ch > 9) << 8), track.pan_position);
		}
		else {
			fmk_opl_write((0xC0 + (track.opl_ch - 1) % 9) | ((track.opl_ch > 9) << 8), 0x30);
		}
	}
	fmk_opl_write(0x104, four_op_enable);
	m_song_end = false;
	m_perm_tick = 0;
	m_tick = 0;
	m_current_speed = m_initial_speed;
	m_current_order = 0;
	m_target_row = 0;
	for (auto& row : m_cur_pattern_data) {
		std::fill(row.begin(), row.end(), row_cell{});
	}
	for (auto& t : m_tracks) {
		uint8_t type = t.type;
		uint8_t opl_ch = t.opl_ch;
		uint8_t pan = t.init_pan_position;

		t = track{};

		t.type = type;
		t.opl_ch = opl_ch;
		t.init_pan_position = pan;
		t.pan_position = pan;
		t.LFO_TABLE_PTR = g_sine_lfo;
	}
	m_cur_row_index = 0;
	new_pattern();
	
}

bool CfmkPlayer::update() {
	m_perm_tick++;
	m_fifth_tick = !(m_perm_tick % 5);
	m_row_start = 0;
	if (!m_tick) {
		handle_row();
	}
	for (auto& track : m_tracks) {
		if (!track.cur_cmd || track.type == 7) continue;
		handle_effects(track);
	}
	m_tick++;
	if (m_tick >= m_current_speed) {
		m_tick = 0;
		next_row();
	}
	return !m_song_end;
}

void CfmkPlayer::next_row() {
	if (!m_break && m_cur_row_index < 63) {
		m_cur_row_index++;
		return;
	}

	if (!m_break) m_current_order++;

	m_break = false;
	new_pattern();
}

void CfmkPlayer::new_pattern() {
	if (m_current_order >= m_order_list.size()) {
		m_song_end = true;
		return;
	}
  size_t cur_pattern = m_order_list[m_current_order];
	if (cur_pattern > 0x3F || cur_pattern >= m_pattern_ptr.size()) {
		m_song_end = true;
		return;
	}
	m_cur_row_index = m_target_row;
	m_target_row = 0;
	for (auto& row : m_cur_pattern_data) {
		std::fill(row.begin(), row.end(), row_cell{});
	}
	m_data->seek(m_pattern_ptr[cur_pattern]);
	m_data->readInt(2);
	uint8_t* row_ptr = (uint8_t*)(_data + m_data->pos());
	for (std::vector<row_cell>& row : m_cur_pattern_data) {
		if (!(*row_ptr)) {
			row_ptr++;
			continue;
		}
		while (*row_ptr) {
			uint8_t follow_bytes = 1;
			uint8_t cur_track = (*row_ptr & 0b000'11111) - 1;
			if (*row_ptr & 0b001'00000) {
				row[cur_track].note = *(row_ptr + 1);
				row[cur_track].instr = *(row_ptr + 2);
				follow_bytes += 2;
			}
			if (*row_ptr & 0b010'00000) {
				row[cur_track].vol = *(row_ptr + follow_bytes);
				follow_bytes += 1;
			}
			else {
				row[cur_track].vol = 0xFF;
			}
			if (*row_ptr & 0b100'00000) {
				uint8_t cmd = *(row_ptr + follow_bytes);
				if (cmd < 0x16) row[cur_track].cmd = cmd;
				row[cur_track].cmd_info = *(row_ptr + follow_bytes + 1);
				follow_bytes += 2;
			}
			row_ptr += follow_bytes;
		}
		row_ptr++;
		
	}
}

void CfmkPlayer::handle_row() {
	m_row_start = 1;
	for (int i = 0; i < m_tracks.size(); i++) {
		int opl_ch = m_tracks[i].opl_ch;
		if (opl_ch > 19) continue;
		uint8_t row_instr_index = 0;
		row_cell& cur_cell = m_cur_pattern_data[m_cur_row_index][i];
		if (cur_cell.instr < 0xFD && m_tracks[i].cur_instr_index != (cur_cell.instr - 1)) {
			row_instr_index = cur_cell.instr - 1;
			if (row_instr_index >= 0x63) row_instr_index = 0;
			m_tracks[i].key_on = 1;
			m_tracks[i].cur_instr_Mam = m_instruments[row_instr_index].Mam;
			m_tracks[i].cur_instr_Cam = m_instruments[row_instr_index].Cam;
			m_tracks[i].cur_instr_Mat = m_instruments[row_instr_index].Mat;
			m_tracks[i].cur_instr_Cat = m_instruments[row_instr_index].Cat;
			m_tracks[i].cur_instr_Msu = m_instruments[row_instr_index].Msu;
			m_tracks[i].cur_instr_Csu = m_instruments[row_instr_index].Csu;
			m_tracks[i].cur_instr_Mle = m_instruments[row_instr_index].Mle;
			m_tracks[i].cur_instr_Cle = m_instruments[row_instr_index].Cle;
			m_tracks[i].base_Mle = m_tracks[i].cur_instr_Mle;
			m_tracks[i].base_Cle = m_tracks[i].cur_instr_Cle;
			m_tracks[i].cur_instr_Mwa = m_instruments[row_instr_index].Mwa;
			m_tracks[i].cur_instr_Cwa = m_instruments[row_instr_index].Cwa;
			m_tracks[i].cur_instr_index = row_instr_index;
			m_tracks[i].cur_instr_Fee = m_instruments[row_instr_index].Fee;
			m_tracks[i].cur_cmd = cur_cell.cmd;
			if (cur_cell.cmd_info) m_tracks[i].cur_cmd_info = cur_cell.cmd_info;
			m_tracks[i].cur_vol = cur_cell.vol;
			m_tracks[i].track_tick = 0;
			fmk_opl_write(opl_ch, m_instruments[row_instr_index].Cam, 0x23);
			fmk_opl_write(opl_ch, m_instruments[row_instr_index].Cle, 0x43);
			fmk_opl_write(opl_ch, m_instruments[row_instr_index].Cat, 0x63);
			fmk_opl_write(opl_ch, m_instruments[row_instr_index].Csu, 0x83);
			fmk_opl_write(opl_ch, m_instruments[row_instr_index].Cwa, 0xE3);
			fmk_opl_write(opl_ch, m_instruments[row_instr_index].Mam, 0x20);
			fmk_opl_write(opl_ch, m_instruments[row_instr_index].Mle, 0x40);
			fmk_opl_write(opl_ch, m_instruments[row_instr_index].Mat, 0x60);
			fmk_opl_write(opl_ch, m_instruments[row_instr_index].Msu, 0x80);
			fmk_opl_write(opl_ch, m_instruments[row_instr_index].Mwa, 0xE0);
			uint8_t row_vol = cur_cell.vol;
			if (cur_cell.vol > 0x3F) row_vol = 0;
			m_tracks[i].cur_vol = row_vol;
      uint8_t new_Mvol = (m_instruments[m_tracks[i].cur_instr_index].Mle & 0x3F) + row_vol;
      if (((m_instruments[m_tracks[i].cur_instr_index].Mle & 0x3F) + row_vol) < 0) new_Mvol = 0;
      if (((m_instruments[m_tracks[i].cur_instr_index].Mle & 0x3F) + row_vol) > 0x3F) new_Mvol = 0x3F;
			m_tracks[i].cur_instr_Mle = m_tracks[i].cur_instr_Mle & 0xC0 | new_Mvol;
			m_tracks[i].base_Mle = m_tracks[i].cur_instr_Mle;
			fmk_opl_write(opl_ch, m_tracks[i].cur_instr_Mle, 0x40);
      uint8_t new_Cvol = (m_instruments[m_tracks[i].cur_instr_index].Cle & 0x3F) + row_vol;
      if (((m_instruments[m_tracks[i].cur_instr_index].Cle & 0x3F) + row_vol) < 0) new_Cvol = 0;
      if (((m_instruments[m_tracks[i].cur_instr_index].Cle & 0x3F) + row_vol) > 0x3F) new_Cvol = 0x3F;
			m_tracks[i].cur_instr_Cle = m_tracks[i].cur_instr_Cle & 0xC0 | new_Cvol;
			fmk_opl_write(opl_ch, m_tracks[i].cur_instr_Cle, 0x43);
			m_tracks[i].base_Cle = m_tracks[i].cur_instr_Cle;
			uint8_t new_C0 = (m_instruments[row_instr_index].Fee & 0xF) | m_tracks[i].pan_position;
			fmk_opl_write(opl_ch, new_C0, 0xC0);
		}
		if (cur_cell.note < 0xF0) {
			m_tracks[i].phase = 0;
			m_tracks[i].new_target_note = cur_cell.note;
			if (cur_cell.cmd != 7) {
				m_tracks[i].fnum = 0;
				m_tracks[i].note = cur_cell.note;
				uint8_t base_freq = cur_cell.note & 0xF;
				m_tracks[i].fnum = g_fmk_fnum[base_freq - 1];
			}

		}
		if (cur_cell.cmd) {
			m_tracks[i].cur_cmd = cur_cell.cmd;
			if (!cur_cell.cmd_info) {
				m_tracks[i].zero_effect_val = 1;
			}
			else {
				m_tracks[i].cur_cmd_info = cur_cell.cmd_info;
			}
		}
		else {
			m_tracks[i].zero_effect_val = 0;
			if (m_tracks[i].effect_active) {
				if (m_tracks[i].type==0 || m_tracks[i].type==6) {
					fmk_opl_write(opl_ch, m_tracks[i].fnum & 0xFF, 0xA0);
					uint8_t new_B0 = ((m_tracks[i].note & 0x70) >> 2) | (((m_tracks[i].fnum & 0x300) >> 8) & 0xFF);
					if (m_tracks[i].key_on) new_B0 |= 0x20;
					fmk_opl_write(opl_ch, new_B0, 0xB0);
				}
				m_tracks[i].effect_active = 0;
				m_tracks[i].cur_cmd = 0;
			}
		}
		if (cur_cell.cmd != 7) {
			if (cur_cell.note < 0xFD) {
				m_tracks[i].track_tick = 0;
				fmk_opl_write(opl_ch, 0x1C, 0xB0);
				fmk_opl_write(opl_ch, g_fmk_fnum[(cur_cell.note & 0xF) - 1] & 0xFF, 0xA0);
				uint8_t new_B0 = ((cur_cell.note & 0x70) >> 2) | ((g_fmk_fnum[(cur_cell.note & 0xF) - 1] & 0x300) >> 8);
				if (m_tracks[i].type==0 || m_tracks[i].type==6) {
					if (m_tracks[i].type!=7) fmk_opl_write(opl_ch, new_B0 | 0x20, 0xB0);
				}
				else {
					fmk_opl_write(opl_ch, new_B0, 0xB0);
					cur_cell.note = 0;
				}
				m_tracks[i].key_on = 1;
				m_tracks[i].track_tick = 0;
			}
			else if (cur_cell.note == 0xFE && (m_tracks[i].type==0 || m_tracks[i].type==6)) {
				uint8_t new_B0 = ((m_tracks[i].note & 0x70) >> 2) | ((g_fmk_fnum[(m_tracks[i].note & 0xF) - 1] & 0x300) >> 8);
				fmk_opl_write(opl_ch, new_B0 & 0xDF, 0xB0);
				m_tracks[i].key_on = 0;
			}
		}
		if (m_tracks[i].cur_vol == cur_cell.vol) continue;
		if (m_tracks[i].cur_instr_index >= m_instruments.size()) continue;
		if (cur_cell.vol < 0x40) {
			m_tracks[i].cur_vol = cur_cell.vol;
      uint8_t new_Mvol = (m_instruments[m_tracks[i].cur_instr_index].Mle & 0x3F) + cur_cell.vol;
      if (((m_instruments[m_tracks[i].cur_instr_index].Mle & 0x3F) + cur_cell.vol) < 0) new_Mvol = 0;
      if (((m_instruments[m_tracks[i].cur_instr_index].Mle & 0x3F) + cur_cell.vol) > 0x3F) new_Mvol = 0x3F;
			m_tracks[i].cur_instr_Mle = (m_tracks[i].cur_instr_Mle & 0xC0) | new_Mvol;
			m_tracks[i].base_Mle = m_tracks[i].cur_instr_Mle;
			fmk_opl_write(opl_ch, m_tracks[i].cur_instr_Mle, 0x40);
      uint8_t new_Cvol = (m_instruments[m_tracks[i].cur_instr_index].Cle & 0x3F) + cur_cell.vol;
      if (((m_instruments[m_tracks[i].cur_instr_index].Cle & 0x3F) + cur_cell.vol) < 0) new_Cvol = 0;
      if (((m_instruments[m_tracks[i].cur_instr_index].Cle & 0x3F) + cur_cell.vol) > 0x3F) new_Cvol = 0x3F;
			m_tracks[i].cur_instr_Cle = (m_tracks[i].cur_instr_Cle & 0xC0) | new_Cvol;
			fmk_opl_write(opl_ch, m_tracks[i].cur_instr_Cle, 0x43);
			m_tracks[i].base_Cle = m_tracks[i].cur_instr_Cle;
		}
		else {
			if (cur_cell.vol != 0xFF || cur_cell.instr >= 0x64) continue;
				fmk_opl_write(opl_ch, m_instruments[m_tracks[i].cur_instr_index].Mle, 0x40);
				m_tracks[i].base_Mle = m_instruments[m_tracks[i].cur_instr_index].Mle;
				m_tracks[i].cur_instr_Mle = m_instruments[m_tracks[i].cur_instr_index].Mle;
				fmk_opl_write(opl_ch, m_instruments[m_tracks[i].cur_instr_index].Cle, 0x43);
				m_tracks[i].base_Cle = m_instruments[m_tracks[i].cur_instr_index].Cle;
				m_tracks[i].cur_instr_Cle = m_instruments[m_tracks[i].cur_instr_index].Cle;
				m_tracks[i].cur_vol = cur_cell.vol;
		}
	}
	return;
}

void CfmkPlayer::handle_effects(track& track) {
	track.effect_active = 1;
	int opl_ch = track.opl_ch;
	switch (track.cur_cmd) {
	case 1: /*Speed Change (Axx)*/
		if (!m_row_start) return;
		m_tick = 0;
		m_current_speed = track.cur_cmd_info;
		return;
	case 2: /* Break pattern (Bxx)*/
		if (!m_row_start) return;
		m_tick = m_current_speed - 1;
		m_current_order = track.cur_cmd_info;
		m_break = true;
		if (m_current_order > 0xFE) m_current_order = 0;
		if (track.zero_effect_val) m_current_order = 0;
		return;
	case 4: /*Volume slides (Dxx)*/
	{
		bool Dxx_need_apply = true;
		bool fine = false;
		if (track.cur_instr_index >= m_instruments.size()) return;
		if (((track.cur_cmd_info & 0xF0) == 0xF0) || ((track.cur_cmd_info & 0xF) == 0xF)) fine = true;
		Dxx_need_apply = m_row_start;
		if (fine && !Dxx_need_apply) return;
		int Dxx_new_vol = 0;
		if (track.cur_vol == 0xFF)  track.cur_vol = 0;
		if (track.cur_vol > 0x3F) track.cur_vol = 0x3F;
		if (((track.cur_cmd_info & 0xF) != 0xF) && (track.cur_cmd_info & 0xF)) {
			Dxx_new_vol = track.cur_vol + (track.cur_cmd_info & 0xF);
		}
		if (((track.cur_cmd_info & 0xF0) != 0xF0) && (track.cur_cmd_info & 0xF0)) {
			Dxx_new_vol |= track.cur_vol - ((track.cur_cmd_info & 0xF0) >> 4);
		}
    if (Dxx_new_vol < 0) Dxx_new_vol = 0;
    if (Dxx_new_vol > 0x3F) Dxx_new_vol = 0x3F;
		if (!m_fifth_tick && !fine) return;
		track.cur_vol = Dxx_new_vol;
		uint8_t Dxx_new_le = 0;
		Dxx_new_le = ((m_instruments[track.cur_instr_index].Mle & 0x3F) + Dxx_new_vol) & 0xFF;
		if (Dxx_new_le < 0 || Dxx_new_le > 0x3F) Dxx_new_le = 0x3F;
		track.cur_instr_Mle = (track.cur_instr_Mle & 0xC0) | (Dxx_new_le & 0x3F);
		track.base_Mle = Dxx_new_le;
		fmk_opl_write(opl_ch, track.cur_instr_Mle, 0x40);
		Dxx_new_le = 0;
		Dxx_new_le = ((m_instruments[track.cur_instr_index].Cle & 0x3F) + Dxx_new_vol) & 0xFF;
		if (Dxx_new_le < 0 || Dxx_new_le > 0x3F) Dxx_new_le = 0x3F;
		track.cur_instr_Cle = (track.cur_instr_Cle & 0xC0) | (Dxx_new_le & 0x3F);
		track.base_Cle = Dxx_new_le;
		fmk_opl_write(opl_ch, track.cur_instr_Cle, 0x43);
		return;
	}
	case 5: /*Note slide down (Exx)*/
	{
		bool Exx_need_apply = 1;
		if ((track.cur_cmd_info & 0xF0) == 0xF0) {
			if (!m_row_start) Exx_need_apply = 0; else Exx_need_apply = 1;
		}
		if (!Exx_need_apply) return;
		if ((track.cur_cmd_info & 0xF0) == 0xF0) {
			track.fnum -= track.cur_cmd_info & 0xF;
		}
		else {
			track.fnum -= track.cur_cmd_info;
		}
		if (track.fnum < 0x156) {
			if (((track.note & 0xF0) >> 4) > 0) {
				track.fnum = 0x2AC - (0x156 - track.fnum);
				uint8_t Exx_new_block = ((track.note & 0xF0) >> 4) - 1;
				track.note = (Exx_new_block << 4) | (track.note & 0xF);
			}
			else {
				track.fnum = 0x156;
			}
		}
		fmk_opl_write(opl_ch, track.fnum & 0xFF, 0xA0);
		uint8_t Exx_new_B0 = ((track.fnum & 0x300) >> 8) | ((track.note & 0x70) >> 2);
		if (track.key_on) Exx_new_B0 |= 0x20;
		fmk_opl_write(opl_ch, Exx_new_B0, 0xB0);
		return;
	}
	case 6: /*Note slide up (Fxx)*/
	{
		bool Fxx_need_apply = 1;
		if ((track.cur_cmd_info & 0xF0) == 0xF0) {
			if (!m_row_start) Fxx_need_apply = 0; else Fxx_need_apply = 1;
		}
		if (!Fxx_need_apply) return;
		if ((track.cur_cmd_info & 0xF0) == 0xF0) {
			track.fnum += track.cur_cmd_info & 0xF;
		}
		else {
			track.fnum += track.cur_cmd_info;
		}
		if (track.fnum > 0x2AC) {
			if (((track.note & 0xF0) >> 4) < 7) {
				track.fnum = track.fnum - 0x2AC + 0x156;
				uint8_t Fxx_new_block = ((track.note & 0xF0) >> 4) + 1;
				track.note = (Fxx_new_block << 4) | (track.note & 0xF);
			}
			else {
				track.fnum = 0x2AC;
			}
		}
		fmk_opl_write(opl_ch, track.fnum & 0xFF, 0xA0);
		uint8_t Fxx_new_B0 = ((track.fnum & 0x300) >> 8) | ((track.note & 0x70) >> 2);
		if (track.key_on) Fxx_new_B0 |= 0x20;
		fmk_opl_write(opl_ch, Fxx_new_B0, 0xB0);
		return;
	}
	case 7: /*Tone portamento (Gxx)*/
	{
		if (track.new_target_note < 0xF0) {
			track.target_fnum = g_fmk_fnum[(track.new_target_note & 0xF) - 1];
			track.target_note = track.new_target_note;
			if (((track.target_note & 0xF0) >> 4) < ((track.note & 0xF0) >> 4)) {
				track.slide_direction = 0;
			}
			else if (((track.target_note & 0xF0) >> 4) > ((track.note & 0xF0) >> 4)) {
				track.slide_direction = 1;
			}
			else if ((track.target_note & 0xF) > (track.note & 0xF)) {
				track.slide_direction = 1;
			}
			else {
				track.slide_direction = 0;
			}
			track.new_target_note = 0xFF;
		}
		if (track.slide_direction == 1) {
			track.fnum += track.cur_cmd_info;
			if (track.fnum >= track.target_fnum) {
				if ((track.note & 0xF0) == (track.target_note & 0xF0)) {
					track.fnum = track.target_fnum;
				}
				if (track.fnum > 0x2AC) {
					if (((track.note & 0xF0) >> 4) < 7) {
						track.fnum = track.fnum - 0x2AC + 0x156;
						uint8_t Gxx_new_block = ((track.note & 0xF0) >> 4) + 1;
						track.note = (Gxx_new_block << 4) | (track.note & 0xF);
					}
					else {
						track.fnum = 0x2AC;
					}
				}
			}
		}
		else {
			if ((track.cur_cmd_info & 0xF0) != 0xF0) {
				track.fnum -= track.cur_cmd_info;
			}
			if (track.fnum <= track.target_fnum) {
				if ((track.note & 0xF0) == (track.target_note & 0xF0)) {
					track.fnum = track.target_fnum;
				}
				if (track.fnum < 0x156) {
					if (((track.note & 0xF0) >> 4) > 0) {
						track.fnum = 0x2AC - (0x156 - track.fnum);
						uint8_t Gxx_new_block = ((track.note & 0xF0) >> 4) - 1;
						track.note = (Gxx_new_block << 4) | (track.note & 0xF);
					}
					else {
						track.fnum = 0x156;
					}
				}
			}
		}
		fmk_opl_write(opl_ch, track.fnum & 0xFF, 0xA0);
		uint8_t Gxx_new_B0 = ((track.fnum & 0x300) >> 8) | ((track.note & 0x70) >> 2);
		Gxx_new_B0 |= 0x20;
		fmk_opl_write(opl_ch, Gxx_new_B0, 0xB0);
		return;
	}
	case 8: /*Vibrato (Hxx)*/
	{
		uint16_t Hxx_mod_fnum = track.fnum + track.LFO_TABLE_PTR[track.phase] / (15 - (track.cur_cmd_info & 0xF) + 1);
		uint8_t Hxx_speed = g_speed_table[(track.cur_cmd_info & 0xF0) >> 4];
		track.phase = (track.phase + Hxx_speed) & 0xFF;
		fmk_opl_write(opl_ch, Hxx_mod_fnum & 0xFF, 0xA0);
		uint8_t Hxx_mod_B0 = ((Hxx_mod_fnum & 0x300) >> 8) | ((track.note & 0x70) >> 2);
		if (track.key_on) Hxx_mod_B0 |= 0x20;
		fmk_opl_write(opl_ch, Hxx_mod_B0, 0xB0);
		return;
	}
	case 9: /*Retrig (Ixx)*/
	{
		uint8_t Ixx_new_B0 = 0;
		Ixx_new_B0 = ((track.fnum & 0x300) >> 8) | ((track.note & 0x70) >> 2);
		if (!(track.track_tick & 0x80)) {
			track.track_tick++;
			if ((track.track_tick & 0x7F) > ((track.cur_cmd_info & 0x7F) - 1)) {
				track.track_tick = 0x80;
				Ixx_new_B0 &= 0xDF;
				fmk_opl_write(opl_ch, Ixx_new_B0, 0xB0);
			}

		}
		else {
			track.track_tick++;
			if ((track.track_tick & 0x7F) > ((track.cur_cmd_info & 0x7F) - 1)) {
				track.track_tick = 0;
				Ixx_new_B0 |= 0x20;
				fmk_opl_write(opl_ch, Ixx_new_B0, 0xB0);
			}
		}
		return;
	}
	case 10: /*Arpeggio (Jxx)*/
	{
		track.track_tick++;
		if (track.track_tick > 2) track.track_tick = 0;
		uint8_t Jxx_new_note = 0;
		if (!(track.track_tick)) {
			Jxx_new_note = track.note & 0xF;
		}
		else {
			if (track.track_tick == 1) {
				Jxx_new_note = (track.note & 0xF) + ((track.cur_cmd_info & 0xF0) >> 4);
			}
			else {
				Jxx_new_note = (track.note & 0xF) + ((track.cur_cmd_info & 0xF));
			}
		}
		uint8_t delta_pitch = 0;
		if (Jxx_new_note > 0xC) delta_pitch = 4;
		if (Jxx_new_note > 0x18) delta_pitch = 8;
		fmk_opl_write(opl_ch, g_fmk_fnum[(Jxx_new_note - 1) % 12] & 0xFF, 0xA0);
		uint8_t Jxx_new_B0 = ((g_fmk_fnum[(Jxx_new_note - 1) % 12] & 0x300) >> 8) | (((track.note & 0x70) >> 2) + delta_pitch);
		fmk_opl_write(opl_ch, Jxx_new_B0 | 0x20, 0xB0);
		return;
	}
	case 14: /*Set waveform (N0x)*/
	{
		bool N0x_need_apply;
		if (!m_row_start) N0x_need_apply = 0; else N0x_need_apply = 1;
		if (!N0x_need_apply) return;
		switch (track.cur_cmd_info) {
		case 1:
			track.LFO_TABLE_PTR = g_sine_lfo;
			return;
		case 2:
			track.LFO_TABLE_PTR = g_ramp_down_lfo;
			return;
		case 3:
			track.LFO_TABLE_PTR = g_square_lfo;
			return;
		case 4:
			track.LFO_TABLE_PTR = g_abs_sine_lfo;
			return;
		case 5:
			track.LFO_TABLE_PTR = g_pulse_sine_lfo;
			return;
		}
		return;
	}
	case 16: /*Break to row (Pxx)*/
		if (!m_row_start) return;
		if (m_current_order >= 0xFE) return;
		m_break = true;
		m_tick = m_current_speed - 1;
		m_current_order++;
		if (track.cur_cmd_info == 0xFF) track.cur_cmd_info = 0;
		if (track.zero_effect_val) track.cur_cmd_info = 0;
		if (track.cur_cmd_info >= 0x3F) return;
		m_target_row = track.cur_cmd_info;
		return;
	case 20: /*Modulator volume (Txx)*/
		if (!m_row_start) return;
		track.cur_instr_Mle = (~track.cur_cmd_info & 0x3F) | (track.cur_instr_Mle & 0xC0);
		fmk_opl_write(opl_ch, track.cur_instr_Mle, 0x40);
		return;
	case 21: /*Carrier volume (Uxx)*/
		if (!m_row_start) return;
		track.cur_instr_Cle = (~track.cur_cmd_info & 0x3F) | (track.cur_instr_Cle & 0xC0);
		fmk_opl_write(opl_ch, track.cur_instr_Cle, 0x43);
		return;
	case 13: /*Modulator param (Mxx)*/
	{
		if (!m_row_start) return;
		switch ((track.cur_cmd_info & 0xF0) >> 4) {
		case 1:
			track.cur_instr_Mam = (track.cur_instr_Mam & 0xF0) | (track.cur_cmd_info & 0xF);
			fmk_opl_write(opl_ch, track.cur_instr_Mam, 0x20);
			return;
		case 2:
			track.cur_instr_Mle = (track.cur_instr_Mle & 0x3F) | ((track.cur_cmd_info & 0x3) << 6);
			fmk_opl_write(opl_ch, track.cur_instr_Mle, 0x40);
			return;
		case 3:
			track.cur_instr_Mat = (track.cur_instr_Mat & 0xF) | ((track.cur_cmd_info & 0xF) << 4);
			fmk_opl_write(opl_ch, track.cur_instr_Mat, 0x60);
			return;
		case 4:
			track.cur_instr_Mat = (track.cur_instr_Mat & 0xF0) | (track.cur_cmd_info & 0xF);
			fmk_opl_write(opl_ch, track.cur_instr_Mat, 0x60);
			return;
		case 5:
			track.cur_instr_Msu = (track.cur_instr_Msu & 0xF) | ((track.cur_cmd_info & 0xF) << 4);
			fmk_opl_write(opl_ch, track.cur_instr_Msu, 0x80);
			return;
		case 6:
			track.cur_instr_Msu = (track.cur_instr_Msu & 0xF0) | (track.cur_cmd_info & 0xF);
			fmk_opl_write(opl_ch, track.cur_instr_Msu, 0x80);
			return;
		case 7:
			track.cur_instr_Mwa = (track.cur_instr_Mwa & 0xF8) | (track.cur_cmd_info & 0x7);
			fmk_opl_write(opl_ch, track.cur_instr_Mwa, 0xE0);
			return;
		case 8:
			track.cur_instr_Fee = (track.cur_instr_Fee & 0x1) | (((track.cur_cmd_info & 0x7) << 1));
			uint8_t Mxx_new_Fee = 0;
			Mxx_new_Fee = (track.cur_instr_Fee & 0xF) | track.pan_position;
			fmk_opl_write(opl_ch, Mxx_new_Fee, 0xC0);
			return;
		}
		return;
	}
	case 3: /*Carrier param (Cxx)*/
	{
		if (!m_row_start) return;
		switch ((track.cur_cmd_info & 0xF0) >> 4) {
		case 1:
			track.cur_instr_Cam = (track.cur_instr_Cam & 0xF0) | (track.cur_cmd_info & 0xF);
			fmk_opl_write(opl_ch, track.cur_instr_Cam, 0x23);
			return;
		case 2:
			track.cur_instr_Cle = (track.cur_instr_Cle & 0x3F) | ((track.cur_cmd_info & 0x3) << 6);
			fmk_opl_write(opl_ch, track.cur_instr_Cle, 0x43);
			return;
		case 3:
			track.cur_instr_Cat = (track.cur_instr_Cat & 0xF) | ((track.cur_cmd_info & 0xF) << 4);
			fmk_opl_write(opl_ch, track.cur_instr_Cat, 0x63);
			return;
		case 4:
			track.cur_instr_Cat = (track.cur_instr_Cat & 0xF0) | (track.cur_cmd_info & 0xF);
			fmk_opl_write(opl_ch, track.cur_instr_Cat, 0x63);
			return;
		case 5:
			track.cur_instr_Csu = (track.cur_instr_Csu & 0xF) | ((track.cur_cmd_info & 0xF) << 4);
			fmk_opl_write(opl_ch, track.cur_instr_Csu, 0x83);
			return;
		case 6:
			track.cur_instr_Csu = (track.cur_instr_Csu & 0xF0) | (track.cur_cmd_info & 0xF);
			fmk_opl_write(opl_ch, track.cur_instr_Csu, 0x83);
			return;
		case 7:
			track.cur_instr_Cwa = (track.cur_instr_Cwa & 0xF8) | (track.cur_cmd_info & 0x7);
			fmk_opl_write(opl_ch, track.cur_instr_Cwa, 0xE3);
			return;
		case 8:
			track.cur_instr_Fee = (track.cur_instr_Fee & 0x1) | (((track.cur_cmd_info & 0x7) << 1));
			uint8_t Cxx_new_Fee = 0;
			Cxx_new_Fee = (track.cur_instr_Fee & 0xF) | track.pan_position;
			fmk_opl_write(opl_ch, Cxx_new_Fee, 0xC0);
			return;
		}
		return;
	}
	case 18: /*Tremolo (Rxx)*/
	{
		int Rxx_mod_vol = 0;
		int Rxx_mod_outcome = track.LFO_TABLE_PTR[track.phase] / (16 - (track.cur_cmd_info & 0xF) + 1);
		Rxx_mod_vol = track.cur_vol + Rxx_mod_outcome;
		int Rxx_speed = g_speed_table[(track.cur_cmd_info & 0xF0) >> 4];
		track.phase = (track.phase + Rxx_speed) & 0xFF;
		track.cur_vol = track.cur_vol > 0x3F ? 0 : track.cur_vol;
		if (track.cur_instr_index >= m_instruments.size()) return;
		if ((track.cur_cmd_info & 0xF) != 0xF) {
			Rxx_mod_outcome = track.LFO_TABLE_PTR[track.phase] / (0x32 - ((track.cur_cmd_info & 0xF) * 3 + 1));
			Rxx_mod_vol = track.cur_vol + Rxx_mod_outcome;
		}
		Rxx_speed = g_speed_table[(track.cur_cmd_info & 0xF0) >> 4];
		track.phase = (track.phase + Rxx_speed) & 0xFF;
    if (Rxx_mod_vol < 0) Rxx_mod_vol = 0;
    if (Rxx_mod_vol > 0x3F) Rxx_mod_vol = 0x3F;
		uint8_t Rxx_new_le = 0;
		Rxx_new_le = (track.cur_instr_Cle & 0xC0 | (m_instruments[track.cur_instr_index].Cle & 0x3F)) + Rxx_mod_vol;
		Rxx_new_le = Rxx_new_le >= 0 ? Rxx_new_le : 0x3F;
		track.base_Cle = Rxx_new_le;
		fmk_opl_write(opl_ch, Rxx_new_le, 0x43);
		Rxx_new_le = 0;
		Rxx_new_le = (track.cur_instr_Mle & 0xC0 | (m_instruments[track.cur_instr_index].Mle & 0x3F)) + Rxx_mod_vol;
		Rxx_new_le = Rxx_new_le >= 0 ? Rxx_new_le : 0x3F;
		track.base_Mle = Rxx_new_le;
		fmk_opl_write(opl_ch, Rxx_new_le, 0x40);
		return;
	}
	case 19: /*Stereo control (S0x)*/
	{
		if (!m_row_start) return;
		uint8_t row_instr_index = track.cur_instr_index;
		if (track.cur_cmd_info == 1) {
			uint8_t S0x_cur_Fee = track.cur_instr_Fee & 0xF;
			fmk_opl_write(opl_ch, S0x_cur_Fee | 0x20, 0xC0);
			track.pan_position = 0x20;
		}
		if (track.cur_cmd_info == 2) {
			uint8_t S0x_cur_Fee = track.cur_instr_Fee & 0xF;
			fmk_opl_write(opl_ch, S0x_cur_Fee | 0x30, 0xC0);
			track.pan_position = 0x30;
		}
		if (track.cur_cmd_info == 3) {
			uint8_t S0x_cur_Fee = track.cur_instr_Fee & 0xF;
			fmk_opl_write(opl_ch, S0x_cur_Fee | 0x10, 0xC0);
			track.pan_position = 0x10;
		}
		return;
	}
	}
}




float CfmkPlayer::getrefresh() { return BASE_SPEED; }
std::string CfmkPlayer::gettype() { return "FM-Kingtracker"; }
std::string CfmkPlayer::gettitle() { return m_song_name; }
std::string CfmkPlayer::getauthor() { return m_composer_name; }
std::string CfmkPlayer::getdesc() {
	if (!m_data || !m_song_message_ptr) return {};
	m_data->seek(m_song_message_ptr);
	const auto rows = m_data->readInt(1);
	if (rows > 24) return {};
	std::string text;
	for (int i = 0; i < rows; ++i) {
		char row[20];
		if (m_data->readString(row, sizeof row) != sizeof row)
			return {};
		for (char& ch : row)
			if (ch == '\0') ch = 0x20;
		size_t n = sizeof row;
		while (n && row[n - 1] == 0x20) --n;
		if (i) text += '\n';
		text.append(row, n);
	}
	return text;
}

unsigned int CfmkPlayer::getpatterns() { return m_pattern_count; }
unsigned int CfmkPlayer::getpattern() { return m_order_list[m_current_order]; }
unsigned int CfmkPlayer::getorders() { return m_order_count; }
unsigned int CfmkPlayer::getorder() { return m_current_order; }
unsigned int CfmkPlayer::getrow() { return m_cur_row_index; }
unsigned int CfmkPlayer::getspeed() { return m_current_speed; }
unsigned int CfmkPlayer::getinstruments() { return m_instrument_count; }
std::string CfmkPlayer::getinstrument(unsigned int n) { return m_instruments[n].instr_name; }


