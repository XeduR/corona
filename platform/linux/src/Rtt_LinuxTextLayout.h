//////////////////////////////////////////////////////////////////////////////
//
// This file is part of the Corona game engine.
// For overview and more information on licensing please refer to README.md
// Home page: https://github.com/coronalabs/corona
// Contact: support@coronalabs.com
//
//////////////////////////////////////////////////////////////////////////////

#pragma once

#include "Core/Rtt_Types.h"
#include <string>
#include <vector>

namespace Rtt
{
	struct glyph_entity;

	/// Joiners, direction marks and variation selectors change their neighbours and show nothing themselves.
	bool is_invisible(U32 code);

	/// Pictographs that fonts for text rarely have, and never with the sequences that combine them
	bool is_emoji(U32 code);

	struct shaped_glyph
	{
		glyph_entity* m_image;
		int m_character;	// the first character of the cluster that the glyph belongs to
		int m_advance;
		int m_x;	// the offset from the pen, to the right and to the top
		int m_y;
	};

	/// Neighbouring characters that are drawn with one font in one direction
	struct text_run
	{
		int m_begin;
		int m_end;
		U8 m_level;	// odd from right to left
		bool m_is_shaped;	// otherwise each character has its image in the layout
		std::vector<shaped_glyph> m_glyphs;	// from left to right
	};

	struct text_line
	{
		int m_begin;
		int m_end;
	};

	/// The part of a run that is in a line
	struct text_piece
	{
		const text_run* m_run;
		int m_begin;
		int m_end;
		U8 m_level;
	};

	/// The characters of a text, their order, and where its lines may end. Whoever has the fonts fills in the runs and the advances.
	struct text_layout
	{
		text_layout(const std::string& text);

		int size() const { return (int)m_codes.size(); }
		bool is_line_break(int i) const;

		/// Whether the font's glyphs for the characters can stand side by side as they are
		bool needs_shaping(int begin, int end) const;

		/// The lines of a width, or only those that line breaks end when the width is 0
		std::vector<text_line> get_lines(int width) const;
		int get_width(const text_line& line) const;

		/// The pieces of a line from left to right
		std::vector<text_piece> get_pieces(const text_line& line) const;

		std::vector<U32> m_codes;
		std::vector<U8> m_levels;
		std::vector<bool> m_is_cluster_start;
		std::vector<int> m_advances;
		std::vector<glyph_entity*> m_images;
		std::vector<text_run> m_runs;
		bool m_has_fallback;	// some characters come from another font than the text's own

	private:
		void find_clusters();
		void find_levels();
		int find_line_end(int begin, int overflow, int end) const;
		bool can_break_before(int i) const;
	};
}
