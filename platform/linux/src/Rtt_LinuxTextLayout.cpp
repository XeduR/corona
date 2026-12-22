//////////////////////////////////////////////////////////////////////////////
//
// This file is part of the Corona game engine.
// For overview and more information on licensing please refer to README.md
// Home page: https://github.com/coronalabs/corona
// Contact: support@coronalabs.com
//
//////////////////////////////////////////////////////////////////////////////

#include "Rtt_LinuxTextLayout.h"
#include <fribidi/fribidi.h>
#include <harfbuzz/hb.h>
#include <algorithm>

namespace Rtt
{
	bool is_invisible(U32 code)
	{
		return code == 0x034F
			|| code == 0x061C
			|| code == 0x115F
			|| code == 0x1160
			|| (code >= 0x180B && code <= 0x180F)
			|| (code >= 0x200B && code <= 0x200F)
			|| (code >= 0x2028 && code <= 0x202E)
			|| (code >= 0x2060 && code <= 0x206F)
			|| (code >= 0xFE00 && code <= 0xFE0F)
			|| code == 0xFEFF
			|| (code >= 0xE0000 && code <= 0xE0FFF);
	}

	bool is_emoji(U32 code)
	{
		return (code >= 0x1F1E6 && code <= 0x1F1FF) || (code >= 0x1F300 && code <= 0x1FAFF);
	}

	// Decodes UTF-8 as Windows does: each broken sequence becomes one replacement character.
	static std::vector<U32> decode_text(const std::string& text)
	{
		static const U32 kReplacementCharacter = 0xFFFD;

		std::vector<U32> codes;
		codes.reserve(text.size());
		const U8* p = (const U8*)text.data();
		const U8* end = p + text.size();

		while (p < end)
		{
			U32 code = *p++;

			if (code < 0x80)
			{
				codes.push_back(code);
				continue;
			}

			int count = code >= 0xC2 && code < 0xE0 ? 1 : code >= 0xE0 && code < 0xF0 ? 2 : code >= 0xF0 && code < 0xF5 ? 3 : 0;

			// The second byte's range rules out overlong forms, surrogates and codes above 0x10FFFF.
			U8 lowest = code == 0xE0 ? 0xA0 : code == 0xF0 ? 0x90 : 0x80;
			U8 highest = code == 0xED ? 0x9F : code == 0xF4 ? 0x8F : 0xBF;
			bool is_valid = count > 0;
			code &= 0x3F >> count;

			for (int i = 0; is_valid && i < count; i++)
			{
				is_valid = p < end && *p >= lowest && *p <= highest;
				lowest = 0x80;
				highest = 0xBF;

				if (is_valid)
				{
					code = (code << 6) | (*p++ & 0x3F);
				}
			}

			codes.push_back(is_valid ? code : kReplacementCharacter);
		}

		return codes;
	}

	//
	//	characters
	//

	static hb_script_t get_script(U32 code)
	{
		return hb_unicode_script(hb_unicode_funcs_get_default(), code);
	}

	static bool is_mark(U32 code)
	{
		if (code < 0x300)
		{
			return false;
		}

		hb_unicode_general_category_t category = hb_unicode_general_category(hb_unicode_funcs_get_default(), code);
		return category == HB_UNICODE_GENERAL_CATEGORY_NON_SPACING_MARK
			|| category == HB_UNICODE_GENERAL_CATEGORY_SPACING_MARK
			|| category == HB_UNICODE_GENERAL_CATEGORY_ENCLOSING_MARK;
	}

	static bool is_flag_letter(U32 code)
	{
		return code >= 0x1F1E6 && code <= 0x1F1FF;
	}

	static bool is_hangul_letter(U32 code)
	{
		return (code >= 0x1100 && code <= 0x11FF) || (code >= 0xA960 && code <= 0xA97F) || (code >= 0xD7B0 && code <= 0xD7FF);
	}

	// Thai and Lao vowels that are written before their consonant
	static bool is_leading_vowel(U32 code)
	{
		return (code >= 0x0E40 && code <= 0x0E44) || (code >= 0x0EC0 && code <= 0x0EC4);
	}

	// Thai and Lao vowels and signs that never begin a line
	static bool is_trailing_vowel(U32 code)
	{
		return code == 0x0E2F || code == 0x0E30 || code == 0x0E32 || code == 0x0E33 || code == 0x0E45 || code == 0x0E46
			|| code == 0x0EB0 || code == 0x0EB2 || code == 0x0EB3 || code == 0x0EC6;
	}

	static bool belongs_to_previous(U32 previous, U32 code)
	{
		static const U32 kJoiner = 0x200D;
		static const unsigned int kVirama = 9;	// the combining class of the signs that join two consonants

		if (code < 0x300 || is_mark(code) || is_invisible(code) || is_trailing_vowel(code))
		{
			return code >= 0x300 && code != 0x200B;
		}

		if (previous < 0x300)
		{
			return false;
		}

		return is_leading_vowel(previous)
			|| (code >= 0x1F3FB && code <= 0x1F3FF)
			|| (is_hangul_letter(code) && is_hangul_letter(previous))
			|| (previous == kJoiner && (is_emoji(code) || get_script(code) == HB_SCRIPT_COMMON))
			|| (hb_unicode_combining_class(hb_unicode_funcs_get_default(), previous) == kVirama && get_script(code) == get_script(previous));
	}

	static bool is_east_asian(U32 code)
	{
		if (code < 0x2E80)
		{
			return false;
		}

		hb_script_t script = get_script(code);
		return script == HB_SCRIPT_HAN || script == HB_SCRIPT_HIRAGANA || script == HB_SCRIPT_KATAKANA || script == HB_SCRIPT_BOPOMOFO
			|| (code >= 0x3000 && code <= 0x30FF)
			|| (code >= 0xFF00 && code <= 0xFFEF);
	}

	// The characters that Chinese and Japanese do not allow at the begin of a line, and those not allowed at its end
	static bool is_one_of(U32 code, const char32_t* characters)
	{
		return std::char_traits<char32_t>::find(characters, std::char_traits<char32_t>::length(characters), (char32_t)code) != NULL;
	}

	static const char32_t kNotAtBegin[] =
		U"!%),.:;?]}\u00A0\u00A2\u00B0\u00B7\u2019\u201D\u2026\u2030\u2032\u2033\u2060\u2103"
		U"\u3001\u3002\u3005\u3009\u300B\u300D\u300F\u3011\u3015\u3017\u3019\u301B\u301C\u301F"
		U"\u3041\u3043\u3045\u3047\u3049\u3063\u3083\u3085\u3087\u308E\u3095\u3096\u309B\u309C\u309D\u309E"
		U"\u30A1\u30A3\u30A5\u30A7\u30A9\u30C3\u30E3\u30E5\u30E7\u30EE\u30F5\u30F6\u30FB\u30FC\u30FD\u30FE"
		U"\uFF01\uFF05\uFF09\uFF0C\uFF0E\uFF1A\uFF1B\uFF1F\uFF3D\uFF5D\uFF60\uFF61\uFF63\uFF64\uFF65";

	static const char32_t kNotAtEnd[] =
		U"$([\\{\u00A0\u00A3\u00A5\u2018\u201C\u2060\u3008\u300A\u300C\u300E\u3010\u3014\u3016\u3018\u301A\u301D"
		U"\uFF04\uFF08\uFF3B\uFF5B\uFF5F\uFF62\uFFE1\uFFE5";

	//
	//	text_layout implementation
	//

	text_layout::text_layout(const std::string& text)
		: m_has_fallback(false)
	{
		static const int kSpacesPerTab = 4;

		m_codes.reserve(text.size());

		for (U32 code : decode_text(text))
		{
			// A carriage return and the line feed after it are one line break.
			if (code == 10 && !m_codes.empty() && m_codes.back() == 13)
			{
				m_codes.back() = code;
			}
			else if (code == 9)
			{
				m_codes.insert(m_codes.end(), kSpacesPerTab, 32);
			}
			else
			{
				m_codes.push_back(code);
			}
		}

		m_levels.resize(m_codes.size());
		m_advances.resize(m_codes.size());
		m_images.resize(m_codes.size());
		find_clusters();
		find_levels();
	}

	bool text_layout::is_line_break(int i) const
	{
		U32 code = m_codes[i];
		return code == 10 || code == 13 || code == 0x2028 || code == 0x2029;
	}

	void text_layout::find_clusters()
	{
		m_is_cluster_start.assign(m_codes.size(), true);
		bool is_flag_open = false;

		for (int i = 0; i < size(); i++)
		{
			bool is_flag = is_flag_letter(m_codes[i]);

			if (i > 0 && !is_line_break(i) && !is_line_break(i - 1))
			{
				m_is_cluster_start[i] = !(is_flag && is_flag_open) && !belongs_to_previous(m_codes[i - 1], m_codes[i]);
			}

			is_flag_open = is_flag && !is_flag_open;
		}
	}

	void text_layout::find_levels()
	{
		static const U32 kFirstRightToLeft = 0x0590;

		for (int begin = 0; begin < size(); begin++)
		{
			int end = begin;
			bool has_order = false;

			for (; end < size() && !is_line_break(end); end++)
			{
				has_order |= m_codes[end] >= kFirstRightToLeft;
			}

			if (has_order)
			{
				int count = end - begin;
				std::vector<FriBidiCharType> types(count);
				std::vector<FriBidiBracketType> brackets(count);
				std::vector<FriBidiLevel> levels(count);

				// GDI+ takes every paragraph as one from left to right, unless its flag for the other direction is set.
				FriBidiParType direction = FRIBIDI_PAR_LTR;

				fribidi_get_bidi_types(&m_codes[begin], count, types.data());
				fribidi_get_bracket_types(&m_codes[begin], count, types.data(), brackets.data());

				if (fribidi_get_par_embedding_levels_ex(types.data(), brackets.data(), count, &direction, levels.data()) > 0)
				{
					std::copy(levels.begin(), levels.end(), m_levels.begin() + begin);
				}
			}

			begin = end;
		}
	}

	bool text_layout::needs_shaping(int begin, int end) const
	{
		if (end - begin > 1 || (m_levels[begin] & 1))
		{
			return true;
		}

		U32 code = m_codes[begin];

		if (code < 0x0590 || is_invisible(code))
		{
			return false;
		}

		switch (get_script(code))
		{
			case HB_SCRIPT_COMMON:
			case HB_SCRIPT_LATIN:
			case HB_SCRIPT_GREEK:
			case HB_SCRIPT_CYRILLIC:
			case HB_SCRIPT_ARMENIAN:
			case HB_SCRIPT_GEORGIAN:
			case HB_SCRIPT_CHEROKEE:
			case HB_SCRIPT_HAN:
			case HB_SCRIPT_HIRAGANA:
			case HB_SCRIPT_KATAKANA:
			case HB_SCRIPT_BOPOMOFO:
			case HB_SCRIPT_YI:
			case HB_SCRIPT_UNKNOWN:
				return false;

			case HB_SCRIPT_HANGUL:
				return is_hangul_letter(code);

			default:
				return true;
		}
	}

	bool text_layout::can_break_before(int i) const
	{
		static const U32 kZeroWidthSpace = 0x200B;

		U32 previous = m_codes[i - 1];
		U32 code = m_codes[i];

		if (previous == 32 || previous == kZeroWidthSpace)
		{
			return true;
		}

		return code != 32
			&& m_is_cluster_start[i]
			&& (is_east_asian(previous) || is_east_asian(code))
			&& !is_one_of(previous, kNotAtEnd)
			&& !is_one_of(code, kNotAtBegin);
	}

	// Finds where a line ends whose character at the given index does not fit anymore.
	int text_layout::find_line_end(int begin, int overflow, int end) const
	{
		// A space at the end of a line may stand out.
		if (m_codes[overflow] == 32)
		{
			return overflow + 1;
		}

		for (int i = overflow; i > begin; i--)
		{
			if (can_break_before(i))
			{
				return i;
			}
		}

		for (int i = overflow; i > begin; i--)
		{
			if (m_is_cluster_start[i])
			{
				return i;
			}
		}

		// Every line shows something, however narrow it is.
		int i = begin + 1;

		while (i < end && !m_is_cluster_start[i])
		{
			i++;
		}

		return i;
	}

	std::vector<text_line> text_layout::get_lines(int width) const
	{
		std::vector<text_line> lines;
		int begin = 0;

		while (true)
		{
			int end = begin;

			while (end < size() && !is_line_break(end))
			{
				end++;
			}

			int line_width = 0;

			for (int i = begin; width > 0 && i < end; i++)
			{
				line_width += m_advances[i];

				if (line_width > width)
				{
					int line_end = find_line_end(begin, i, end);
					lines.push_back({ begin, line_end });
					begin = line_end;
					i = line_end - 1;
					line_width = 0;
				}
			}

			// Only a space that does not fit at the end of a paragraph leaves an empty line.
			if (begin < end || lines.empty() || lines.back().m_end < end || m_codes[end - 1] == 32)
			{
				lines.push_back({ begin, end });
			}

			if (end == size())
			{
				return lines;
			}

			begin = end + 1;
		}
	}

	int text_layout::get_width(const text_line& line) const
	{
		int width = 0;

		for (int i = line.m_begin; i < line.m_end; i++)
		{
			width += m_advances[i];
		}

		return width;
	}

	std::vector<text_piece> text_layout::get_pieces(const text_line& line) const
	{
		std::vector<text_piece> pieces;
		int text_end = line.m_end;

		// The spaces at the end of a line belong to the line and not to the text before them.
		while (text_end > line.m_begin && (m_codes[text_end - 1] == 32 || is_invisible(m_codes[text_end - 1])))
		{
			text_end--;
		}

		auto run = std::upper_bound(m_runs.begin(), m_runs.end(), line.m_begin, [](int i, const text_run& other)
		{
			return i < other.m_end;
		});

		for (; run != m_runs.end() && run->m_begin < line.m_end; ++run)
		{
			int begin = std::max(run->m_begin, line.m_begin);
			int end = std::min(run->m_end, line.m_end);
			int middle = std::min(std::max(text_end, begin), end);

			if (begin < middle)
			{
				pieces.push_back({ &*run, begin, middle, run->m_level });
			}

			if (middle < end)
			{
				pieces.push_back({ &*run, middle, end, 0 });
			}
		}

		U8 highest = 0;

		for (const text_piece& piece : pieces)
		{
			highest = std::max(highest, piece.m_level);
		}

		for (int level = highest; level > 0; level--)
		{
			for (auto first = pieces.begin(); first != pieces.end(); )
			{
				if (first->m_level < level)
				{
					++first;
					continue;
				}

				auto last = first;

				while (last != pieces.end() && last->m_level >= level)
				{
					++last;
				}

				std::reverse(first, last);
				first = last;
			}
		}

		return pieces;
	}
}
