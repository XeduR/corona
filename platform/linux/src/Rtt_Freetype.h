//////////////////////////////////////////////////////////////////////////////
//
// This file is part of the Corona game engine.
// For overview and more information on licensing please refer to README.md
// Home page: https://github.com/coronalabs/corona
// Contact: support@coronalabs.com
//
//////////////////////////////////////////////////////////////////////////////

#ifndef RTT_FREETYPE_H
#define RTT_FREETYPE_H

#include "Core/Rtt_Types.h"
#include "Core/Rtt_Assert.h"
#include "Rtt_LinuxContainer.h"
#include <ft2build.h>
#include <freetype/freetype.h>
#include <fontconfig/fontconfig.h>
#include <harfbuzz/hb.h>
#include <string>
#include <map>
#include <unordered_map>
#include <vector>

namespace Rtt
{
	struct text_layout;
	struct text_run;

	// helper
	inline int p2(int n) { int k = 1; while (k < n) k <<= 1; return k; }

	// 8-bit alpha image.
	struct alpha : public ref_counted
	{
		alpha(int width, int height)
			: m_width(width)
			, m_height(height)
			, m_bpp(1)
		{
			m_data = (U8*) malloc(width * height);
			m_pitch = width;
		}

		~alpha()
		{
			free(m_data);
		};

		int m_width;
		int m_height;
		U8* m_data;
		int m_pitch;
		int m_bpp;
	};

	struct glyph_entity
	{
		glyph_entity() :
			m_image(NULL),
			m_width(0),
			m_height(0),
			m_top(0),
			m_left(0),
			m_advance(0)
		{
		}

		~glyph_entity()
		{
			free(m_image);
		}

		U8 *m_image;
		int m_width;
		int m_height;
		int m_top;
		int m_left;
		int m_advance;
	};

	/// An open font with the glyphs drawn from it
	struct face_entity : public ref_counted
	{
		FT_Face m_face;
		std::unordered_map<U64, glyph_entity*> m_ge;
		int m_size;
		float m_scale;	// of the pictures in a font that has no outlines
		U32 m_last_use;
		hb_font_t* m_shaper;	// NULL until a text needs it

		face_entity(FT_Face face) :
			m_face(face),
			m_size(0),
			m_scale(1),
			m_last_use(0),
			m_shaper(NULL)
		{
			assert(face);
		}

		~face_entity()
		{
			hb_font_destroy(m_shaper);
			FT_Done_Face(m_face);
			clear_glyphs();
		}

		void clear_glyphs()
		{
			for (auto& it : m_ge)
			{
				delete it.second;
			}

			m_ge.clear();
		}

		bool is_bold() const { return (m_face->style_flags & FT_STYLE_FLAG_BOLD) != 0; }
	};

	struct font_source
	{
		font_source() : m_index(0), m_weight(0), m_face(NULL) {}

		std::string m_path;	// empty for the embedded font
		int m_index;
		std::string m_variations;	// the axes of a variable font as fontconfig writes them, such as "wght=700"
		int m_weight;	// as fontconfig counts it, 0 when unknown
		face_entity* m_face;	// NULL while the font is closed
	};

	/// The installed fonts in the order in which they replace a font
	struct fallback_fonts : public ref_counted
	{
		fallback_fonts(FcPattern* pattern);
		~fallback_fonts();

		int size() const { return m_fonts ? m_fonts->nfont : 0; }
		bool has_character(int i, Uint32 code) const;
		font_source get_source(int i) const;

		FcPattern* m_pattern;
		FcFontSet* m_fonts;
	};

	/// A font as a project names it
	struct font_entity : public ref_counted
	{
		struct character
		{
			int m_source;
			FT_UInt m_glyph;
		};

		struct fallback_list
		{
			smart_ptr<fallback_fonts> m_fonts;
			std::vector<int> m_sources;	// for each font its index in the font's sources, 0 until it is needed
		};

		font_entity(bool is_bold) : m_is_bold(is_bold), m_is_fallback_bold(is_bold) {}

		bool m_is_bold;
		bool m_is_fallback_bold;
		std::vector<font_source> m_sources;	// the font itself, and its fallback fonts from index 1
		fallback_list m_text_fallbacks;
		fallback_list m_emoji_fallbacks;
		std::unordered_map<Uint32, character> m_characters;
		std::unordered_map<std::u32string, int> m_clusters;	// the source of characters that are drawn together, or -1
	};

	struct glyph_freetype_provider  : public ref_counted
	{
		glyph_freetype_provider(const char *pathToApp);
		~glyph_freetype_provider();

		smart_ptr<alpha> render_string(const std::string &str, const char *alignment, const std::string &fontname,
		                               bool is_bold, int fontsize, int w, int h, float *baseline);

		const char *getFace(const char *path);
		bool getMetrics(const char *fontname, float size, float *ascent, float *descent, float *height, float *leading);

		/// The families of the fonts installed in the system, sorted by name
		static std::vector<std::string> getInstalledFamilies();

		/// Opens an installed font or a font file of the project, or the embedded font when there is no such font.
		/// The caller closes the face before the provider is deleted.
		FT_Face open_face(const std::string& fontname);

		/// Opens the installed font that replaces the given font for a character. Returns NULL when none has the character.
		FT_Face open_fallback_face(const std::string& fontname, bool is_bold, Uint32 code);

		/// Sets the font size, or the nearest one of a font that consists of pictures. Returns the scale for its glyphs.
		static float set_size(FT_Face face, float pixel_size);

	private:
		glyph_entity* get_glyph(face_entity* fe, FT_UInt index, int fontsize, bool is_bold);
		glyph_entity* get_character_glyph(font_entity* font, const font_entity::character& character, Uint32 code, int fontsize);
		void prepare_face(face_entity* fe, int fontsize);

		bool has_characters(face_entity* fe, const std::vector<Uint32>& codes, int begin, int end);
		int get_cluster_source(font_entity* font, const std::vector<Uint32>& codes, int begin, int end);
		void shape_run(font_entity* font, text_layout& layout, text_run& run, int source, int fontsize);
		void set_glyphs(text_layout& layout, font_entity* font, int fontsize);

		font_entity* get_font(const std::string& fontname, bool is_bold);
		const font_entity::character& get_character(font_entity* font, Uint32 code);
		face_entity* get_source_face(font_entity* font, int index);
		font_entity::fallback_list& get_fallbacks(font_entity* font, bool is_emoji);
		int get_fallback_source(font_entity* font, font_entity::fallback_list& fallbacks, int i);
		bool has_picture(face_entity* fe, FT_UInt index);
		void close_unused_faces();

		font_source find_font(const std::string& fontname);
		FT_Face open_source(const font_source& source);

		std::unordered_map<std::string, smart_ptr<font_entity>> m_fonts;
		std::map<std::string, smart_ptr<face_entity>> m_faces;
		std::map<std::string, smart_ptr<fallback_fonts>> m_fallbacks;
		U32 m_use_count;
		size_t m_glyph_bytes;
		hb_buffer_t* m_buffer;
		std::vector<bool> m_has_glyph;	// of the characters of the text that is laid out
		FT_Library	m_lib;
		std::string m_base_dir;
	};

	glyph_freetype_provider *getGlyphProvider();
	void setGlyphProvider(glyph_freetype_provider *gp);
}

#endif
