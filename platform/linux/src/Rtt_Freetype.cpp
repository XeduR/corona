//////////////////////////////////////////////////////////////////////////////
//
// This file is part of the Corona game engine.
// For overview and more information on licensing please refer to README.md
// Home page: https://github.com/coronalabs/corona
// Contact: support@coronalabs.com
//
//////////////////////////////////////////////////////////////////////////////

#include "Rtt_Freetype.h"
#include "Rtt_LinuxTextLayout.h"
#include "Rtt_LinuxUtils.h"
#include "default.ttf.h"
#include <freetype/ftmm.h>
#include <freetype/ftsynth.h>
#include <freetype/tttables.h>
#include <harfbuzz/hb-ft.h>
#include <limits.h>
#include <algorithm>
#include <cmath>
#include <set>

// Fonts and glyphs that no text has used for the longest time are closed above these limits.
static const size_t kMaxOpenFaces = 32;
static const size_t kMaxOpenFaceBytes = 128 * 1024 * 1024;
static const size_t kMaxGlyphBytes = 32 * 1024 * 1024;

static void LogSubstitute(const std::string& fontname, const std::string& substitute)
{
	static std::set<std::string> loggedNames;

	if (!fontname.empty() && loggedNames.insert(fontname).second)
	{
		Rtt_Log("WARNING: %s not found, using %s \n", fontname.c_str(), substitute.c_str());
	}
}

static void LogTooLarge(int fontsize)
{
	static std::set<int> loggedSizes;

	if (loggedSizes.insert(fontsize).second)
	{
		Rtt_LogException("WARNING: A text with the font size %d is too large to draw.\n", fontsize);
	}
}

// for debugging
#ifdef _DEBUG
void printBitmap(const char* path, const U8* img, int w, int h, int bpp, int channel)
{
	FILE* f = fopen(path, "w");
	if (f)
	{
		for (int y = 0; y < h; y++)
		{
			for (int x = 0; x < w; x++)
			{
				int i = (y * w + x) * bpp;
				if (channel == 0)	// all
				{
					for (int k = 0; k < bpp; k++)
					{
						fprintf(f, "%02X", img[i + k]);
					}
				}
				else
				{
					if (img[i + channel] == 0) fprintf(f, "  ");
					else fprintf(f, "%02X", img[i + channel]);
				}
				fprintf(f, " ");
			}
			fprintf(f, "\n");
		}
		fclose(f);
	}
}
#else
#define printBitmap(...)
#endif

namespace Rtt
{

	//
	//	glyph provider implementation
	//

	static smart_ptr<glyph_freetype_provider> sGlyphProvider;

	glyph_freetype_provider* getGlyphProvider()
	{
		return sGlyphProvider.get();
	}
	void setGlyphProvider(glyph_freetype_provider* gp)
	{
		sGlyphProvider = gp;
	}

	glyph_freetype_provider::glyph_freetype_provider(const char* pathToApp)
		: m_use_count(0)
		, m_glyph_bytes(0)
		, m_buffer(hb_buffer_create())
	{
		m_base_dir = pathToApp;
		int	error = FT_Init_FreeType(&m_lib);
		if (error != 0)
		{
			Rtt_LogException("Failed to init FreeType, error = %d\n", error);
		}

		if (m_base_dir.size() == 0)
		{
			m_base_dir = '/';
		}
		if (m_base_dir[m_base_dir.size() - 1] != '/')
		{
			m_base_dir += '/';
		}
	}

	glyph_freetype_provider::~glyph_freetype_provider()
	{
		m_fonts.clear();
		m_faces.clear();
		hb_buffer_destroy(m_buffer);

		int error = FT_Done_FreeType(m_lib);
		if (error)
		{
			Rtt_LogException("failed to close FreeType, error = %d\n", error);
		}
		m_lib = NULL;
	}

	//
	//	fonts
	//

	static std::string get_string(FcPattern* pattern, const char* property)
	{
		FcChar8* value;
		return FcPatternGetString(pattern, property, 0, &value) == FcResultMatch ? (const char*)value : "";
	}

	static font_source get_pattern_source(FcPattern* pattern)
	{
		font_source source;
		source.m_path = get_string(pattern, FC_FILE);
		source.m_variations = get_string(pattern, FC_FONT_VARIATIONS);
		FcPatternGetInteger(pattern, FC_INDEX, 0, &source.m_index);
		FcPatternGetInteger(pattern, FC_WEIGHT, 0, &source.m_weight);
		return source;
	}

	static bool has_family(FcPattern* pattern, const std::string& family)
	{
		FcChar8* name;

		for (int i = 0; FcPatternGetString(pattern, FC_FAMILY, i, &name) == FcResultMatch; i++)
		{
			if (FcStrCmpIgnoreCase(name, (const FcChar8*)family.c_str()) == 0)
			{
				return true;
			}
		}

		return false;
	}

	// The families that fontconfig's rules put beside a family and the generic family "monospace"
	static std::vector<std::string> get_related_families(const std::string& family)
	{
		FcPattern* pattern = FcPatternCreate();
		FcPatternAddString(pattern, FC_FAMILY, (const FcChar8*)family.c_str());
		FcPatternAddString(pattern, FC_FAMILY, (const FcChar8*)"monospace");
		FcConfigSubstitute(NULL, pattern, FcMatchPattern);

		std::vector<std::string> families;
		FcChar8* name;

		for (int i = 0; FcPatternGetString(pattern, FC_FAMILY, i, &name) == FcResultMatch; i++)
		{
			if (family != (const char*)name)
			{
				families.push_back((const char*)name);
			}
		}

		FcPatternDestroy(pattern);
		return families;
	}

	// Fontconfig finds a substitute for every name, so a name with rules of its own shows by the families that they add.
	static bool has_substitution_rule(const std::string& family)
	{
		static const std::string kUnknownFamily = "\x01";
		return get_related_families(family) != get_related_families(kUnknownFamily);
	}

	static bool is_generic_family(const std::string& family)
	{
		static const std::set<std::string> kGenericFamilies = {
			"cursive", "emoji", "fantasy", "math", "mono", "monospace", "sans", "sans serif", "sans-serif", "serif", "system-ui"
		};

		std::string name = family;
		std::transform(name.begin(), name.end(), name.begin(), ::tolower);
		return kGenericFamilies.count(name) > 0;
	}

	// Rules for families with the same metrics bind as strongly as the name itself.
	static bool has_same_metrics(FcPattern* pattern, FcPattern* match)
	{
		FcValue value;
		FcValueBinding binding;

		for (int i = 0; FcPatternGetWithBinding(pattern, FC_FAMILY, i, &value, &binding) == FcResultMatch; i++)
		{
			if (binding != FcValueBindingWeak && value.type == FcTypeString && has_family(match, (const char*)value.u.s))
			{
				return true;
			}
		}

		return false;
	}

	fallback_fonts::fallback_fonts(FcPattern* pattern)
		: m_pattern(pattern)
	{
		FcResult result;
		m_fonts = FcFontSort(NULL, pattern, FcFalse, NULL, &result);
	}

	fallback_fonts::~fallback_fonts()
	{
		if (m_fonts)
		{
			FcFontSetDestroy(m_fonts);
		}

		FcPatternDestroy(m_pattern);
	}

	bool fallback_fonts::has_character(int i, Uint32 code) const
	{
		FcCharSet* characters;
		return FcPatternGetCharSet(m_fonts->fonts[i], FC_CHARSET, 0, &characters) == FcResultMatch && FcCharSetHasChar(characters, code);
	}

	font_source fallback_fonts::get_source(int i) const
	{
		font_source source;

		if (FcPattern* font = FcFontRenderPrepare(NULL, m_pattern, m_fonts->fonts[i]))
		{
			source = get_pattern_source(font);
			FcPatternDestroy(font);
		}

		return source;
	}

	FT_Face glyph_freetype_provider::open_source(const font_source& source)
	{
		FT_Face face = NULL;

		if (source.m_path.empty())
		{
			FT_New_Memory_Face(m_lib, default_ttf, sizeof(default_ttf), 0, &face);
			return face;
		}

		if (FT_New_Face(m_lib, source.m_path.c_str(), source.m_index, &face) != 0)
		{
			return NULL;
		}

		if (!FT_IS_SCALABLE(face) && !FT_HAS_COLOR(face))
		{
			FT_Done_Face(face);
			return NULL;
		}

		// FreeType does not set the flag for the bold instance of a variable font, and a font without it is emboldened.
		if (source.m_weight >= FC_WEIGHT_DEMIBOLD)
		{
			face->style_flags |= FT_STYLE_FLAG_BOLD;
		}

		FT_MM_Var* axes = NULL;

		if (source.m_variations.empty() || FT_Get_MM_Var(face, &axes) != 0)
		{
			return face;
		}

		std::vector<FT_Fixed> coordinates(axes->num_axis);

		for (FT_UInt i = 0; i < axes->num_axis; i++)
		{
			FT_ULong tag = axes->axis[i].tag;
			const char name[] = { (char)(tag >> 24), (char)(tag >> 16), (char)(tag >> 8), (char)tag, '=', 0 };
			size_t position = source.m_variations.find(name);
			coordinates[i] = axes->axis[i].def;

			if (position != std::string::npos)
			{
				coordinates[i] = (FT_Fixed)(strtod(source.m_variations.c_str() + position + 5, NULL) * 0x10000);
			}
		}

		FT_Set_Var_Design_Coordinates(face, axes->num_axis, coordinates.data());
		FT_Done_MM_Var(m_lib, axes);
		return face;
	}

	font_source glyph_freetype_provider::find_font(const std::string& fontname)
	{
		FcPattern* pattern = NULL;
		FcPattern* match = NULL;

		if (!fontname.empty())
		{
			FcResult result;
			pattern = FcPatternCreate();
			FcPatternAddString(pattern, FC_FAMILY, (const FcChar8*)fontname.c_str());
			FcPatternAddBool(pattern, FC_SCALABLE, FcTrue);
			FcConfigSubstitute(NULL, pattern, FcMatchPattern);
			FcDefaultSubstitute(pattern);
			match = FcFontMatch(NULL, pattern, &result);
		}

		std::vector<font_source> candidates;
		size_t substitute = std::string::npos;

		if (match && has_family(match, fontname))
		{
			candidates.push_back(get_pattern_source(match));
		}

		for (const char* extension : { "", ".ttf", ".otf" })
		{
			font_source source;
			source.m_path = m_base_dir + fontname + extension;
			candidates.push_back(source);
		}

		if (match && has_substitution_rule(fontname))
		{
			substitute = candidates.size();
			candidates.push_back(get_pattern_source(match));
		}

		font_source project_default;
		project_default.m_path = m_base_dir + "default.ttf";
		candidates.push_back(project_default);

		font_source source;
		size_t index = 0;

		for (; index < candidates.size(); index++)
		{
			if (FT_Face face = open_source(candidates[index]))
			{
				FT_Done_Face(face);
				source = candidates[index];
				break;
			}
		}

		if (index == candidates.size())
		{
			LogSubstitute(fontname, "embedded font");
		}
		else if (index == substitute && !is_generic_family(fontname) && !has_same_metrics(pattern, match))
		{
			LogSubstitute(fontname, get_string(match, FC_FAMILY));
		}

		if (match)
		{
			FcPatternDestroy(match);
		}

		if (pattern)
		{
			FcPatternDestroy(pattern);
		}

		return source;
	}

	font_entity* glyph_freetype_provider::get_font(const std::string& fontname, bool is_bold)
	{
		std::string key = is_bold ? fontname + "\nbold" : fontname;
		auto it = m_fonts.find(key);

		if (it != m_fonts.end())
		{
			return it->second;
		}

		font_entity* font = new font_entity(is_bold);
		font->m_sources.push_back(find_font(fontname));
		m_fonts[key] = font;
		return font;
	}

	face_entity* glyph_freetype_provider::get_source_face(font_entity* font, int index)
	{
		font_source& source = font->m_sources[index];

		// An installed font without a file name is not the embedded font.
		if (index > 0 && source.m_path.empty())
		{
			return NULL;
		}

		if (!source.m_face)
		{
			std::string key = source.m_path + "\n" + std::to_string(source.m_index) + "\n" + source.m_variations;
			smart_ptr<face_entity>& fe = m_faces[key];

			if (fe == NULL)
			{
				if (FT_Face face = open_source(source))
				{
					fe = new face_entity(face);
				}
				else
				{
					m_faces.erase(key);
					return NULL;
				}
			}

			source.m_face = fe;
		}

		source.m_face->m_last_use = m_use_count;
		return source.m_face;
	}

	void glyph_freetype_provider::close_unused_faces()
	{
		m_use_count++;

		if (m_glyph_bytes > kMaxGlyphBytes)
		{
			for (auto& it : m_faces)
			{
				it.second->clear_glyphs();
			}

			m_glyph_bytes = 0;
		}

		size_t bytes = 0;

		for (auto& it : m_faces)
		{
			bytes += it.second->m_face->stream->size;
		}

		while (m_faces.size() > 1 && (m_faces.size() > kMaxOpenFaces || bytes > kMaxOpenFaceBytes))
		{
			auto oldest = std::min_element(m_faces.begin(), m_faces.end(), [](const auto& a, const auto& b)
			{
				return a.second->m_last_use < b.second->m_last_use;
			});

			face_entity* fe = oldest->second;

			for (auto& it : m_fonts)
			{
				for (font_source& source : it.second->m_sources)
				{
					if (source.m_face == fe)
					{
						source.m_face = NULL;
					}
				}
			}

			for (auto& it : fe->m_ge)
			{
				m_glyph_bytes -= it.second->m_width * it.second->m_height;
			}

			bytes -= fe->m_face->stream->size;
			m_faces.erase(oldest);
		}
	}

	font_entity::fallback_list& glyph_freetype_provider::get_fallbacks(font_entity* font, bool is_emoji)
	{
		font_entity::fallback_list& list = is_emoji ? font->m_emoji_fallbacks : font->m_text_fallbacks;

		if (list.m_fonts != NULL)
		{
			return list;
		}

		face_entity* fe = get_source_face(font, 0);
		FcPattern* pattern = FcPatternCreate();
		std::string family;
		int weight = FC_WEIGHT_REGULAR;
		int slant = FC_SLANT_ROMAN;
		bool is_monospaced = false;

		if (fe)
		{
			const TT_OS2* table = (const TT_OS2*)FT_Get_Sfnt_Table(fe->m_face, FT_SFNT_OS2);
			family = fe->m_face->family_name ? fe->m_face->family_name : "";
			weight = table && table->version != 0xFFFF && table->usWeightClass > 0 ? FcWeightFromOpenType(table->usWeightClass) : weight;
			weight = fe->is_bold() ? std::max(weight, FC_WEIGHT_DEMIBOLD) : weight;
			slant = fe->m_face->style_flags & FT_STYLE_FLAG_ITALIC ? FC_SLANT_ITALIC : slant;
			is_monospaced = FT_IS_FIXED_WIDTH(fe->m_face);
		}

		if (font->m_is_bold)
		{
			weight = std::max(weight, FC_WEIGHT_BOLD);
		}

		font->m_is_fallback_bold = weight >= FC_WEIGHT_DEMIBOLD;

		std::string key = family + "\n" + std::to_string(weight) + "\n" + std::to_string(slant) + (is_monospaced ? "\nmono" : "") + (is_emoji ? "\nemoji" : "");
		smart_ptr<fallback_fonts>& fallbacks = m_fallbacks[key];

		if (fallbacks == NULL)
		{
			if (is_emoji)
			{
				FcPatternAddString(pattern, FC_FAMILY, (const FcChar8*)"emoji");
			}

			if (!family.empty())
			{
				FcPatternAddString(pattern, FC_FAMILY, (const FcChar8*)family.c_str());
			}

			if (is_monospaced)
			{
				FcPatternAddInteger(pattern, FC_SPACING, FC_MONO);
			}

			FcPatternAddInteger(pattern, FC_WEIGHT, weight);
			FcPatternAddInteger(pattern, FC_SLANT, slant);
			FcPatternAddBool(pattern, FC_SCALABLE, FcTrue);
			FcConfigSubstitute(NULL, pattern, FcMatchPattern);
			FcDefaultSubstitute(pattern);
			fallbacks = new fallback_fonts(pattern);
		}
		else
		{
			FcPatternDestroy(pattern);
		}

		list.m_fonts = fallbacks;
		list.m_sources.resize(fallbacks->size());
		return list;
	}

	int glyph_freetype_provider::get_fallback_source(font_entity* font, font_entity::fallback_list& fallbacks, int i)
	{
		if (fallbacks.m_sources[i] == 0)
		{
			fallbacks.m_sources[i] = (int)font->m_sources.size();
			font->m_sources.push_back(fallbacks.m_fonts->get_source(i));
		}

		return fallbacks.m_sources[i];
	}

	// Colour fonts list characters that they show only in combination with others, and pictures in formats that FreeType cannot draw.
	bool glyph_freetype_provider::has_picture(face_entity* fe, FT_UInt index)
	{
		static const int kTestSize = 32;
		return !FT_HAS_COLOR(fe->m_face) || get_glyph(fe, index, kTestSize, false)->m_image != NULL;
	}

	const font_entity::character& glyph_freetype_provider::get_character(font_entity* font, Uint32 code)
	{
		auto it = font->m_characters.find(code);

		if (it != font->m_characters.end())
		{
			return it->second;
		}

		face_entity* fe = get_source_face(font, 0);
		FT_UInt glyph = fe ? FT_Get_Char_Index(fe->m_face, code) : 0;

		if ((glyph && (code <= 32 || has_picture(fe, glyph))) || is_invisible(code) || code < 32)
		{
			return font->m_characters[code] = { 0, glyph };
		}

		font_entity::fallback_list& fallbacks = get_fallbacks(font, is_emoji(code));

		for (int i = 0; i < fallbacks.m_fonts->size(); i++)
		{
			if (!fallbacks.m_fonts->has_character(i, code))
			{
				continue;
			}

			int source = get_fallback_source(font, fallbacks, i);
			fe = get_source_face(font, source);
			glyph = fe ? FT_Get_Char_Index(fe->m_face, code) : 0;

			if (glyph && has_picture(fe, glyph))
			{
				return font->m_characters[code] = { source, glyph };
			}
		}

		return font->m_characters[code] = { 0, 0 };
	}

	FT_Face glyph_freetype_provider::open_face(const std::string& fontname)
	{
		FT_Face face = open_source(get_font(fontname, false)->m_sources[0]);

		// The file may be gone since the font was found.
		return face ? face : open_source(font_source());
	}

	FT_Face glyph_freetype_provider::open_fallback_face(const std::string& fontname, bool is_bold, Uint32 code)
	{
		close_unused_faces();

		font_entity* font = get_font(fontname, is_bold);
		int source = get_character(font, code).m_source;
		return source > 0 ? open_source(font->m_sources[source]) : NULL;
	}

	std::vector<std::string> glyph_freetype_provider::getInstalledFamilies()
	{
		std::set<std::string> families;
		FcPattern* pattern = FcPatternCreate();
		FcPatternAddBool(pattern, FC_SCALABLE, FcTrue);
		FcObjectSet* properties = FcObjectSetBuild(FC_FAMILY, (char*)NULL);
		FcFontSet* fonts = FcFontList(NULL, pattern, properties);

		for (int i = 0; fonts && i < fonts->nfont; i++)
		{
			FcChar8* name;

			if (FcPatternGetString(fonts->fonts[i], FC_FAMILY, 0, &name) == FcResultMatch)
			{
				families.insert((const char*)name);
			}
		}

		if (fonts)
		{
			FcFontSetDestroy(fonts);
		}

		FcObjectSetDestroy(properties);
		FcPatternDestroy(pattern);
		return std::vector<std::string>(families.begin(), families.end());
	}

	//
	//	glyphs
	//

	float glyph_freetype_provider::set_size(FT_Face face, float pixel_size)
	{
		if (FT_IS_SCALABLE(face) || face->num_fixed_sizes == 0)
		{
			// Whole sizes go this way too: FreeType sets them the same as FT_Set_Pixel_Sizes() does.
			FT_Set_Char_Size(face, 0, (FT_F26Dot6)lroundf(pixel_size * 64), 72, 72);
			return 1;
		}

		int best = 0;

		for (int i = 1; i < face->num_fixed_sizes; i++)
		{
			float size = face->available_sizes[i].y_ppem / 64.0f;
			float best_size = face->available_sizes[best].y_ppem / 64.0f;

			if (best_size < pixel_size ? size > best_size : (size >= pixel_size && size < best_size))
			{
				best = i;
			}
		}

		FT_Select_Size(face, best);
		return pixel_size * 64 / face->available_sizes[best].y_ppem;
	}

	void glyph_freetype_provider::prepare_face(face_entity* fe, int fontsize)
	{
		if (fe->m_size == fontsize)
		{
			return;
		}

		fe->m_scale = set_size(fe->m_face, fontsize);
		fe->m_size = fontsize;

		if (fe->m_shaper)
		{
			hb_ft_font_changed(fe->m_shaper);
		}
	}

	// Turns a coloured picture into a drawing in one colour: its contour and its dark parts, as strong as they stand out from its bright ones.
	static U8* create_picture_mask(const FT_Bitmap& bitmap, int width, int height)
	{
		static const float kMinContrast = 0.25f;

		std::vector<float> alphas(width * height);
		std::vector<float> brightness(width * height);
		std::vector<float> sorted;

		for (int y = 0; y < height; y++)
		{
			int top = (S64)y * bitmap.rows / height;
			int bottom = std::max((int)((S64)(y + 1) * bitmap.rows / height), top + 1);

			for (int x = 0; x < width; x++)
			{
				int left = (S64)x * bitmap.width / width;
				int right = std::max((int)((S64)(x + 1) * bitmap.width / width), left + 1);
				float light = 0;
				float alpha = 0;

				for (int row = top; row < bottom; row++)
				{
					const U8* pixel = bitmap.buffer + row * bitmap.pitch + left * 4;

					for (int column = left; column < right; column++, pixel += 4)
					{
						light += 0.114f * pixel[0] + 0.587f * pixel[1] + 0.299f * pixel[2];
						alpha += pixel[3];
					}
				}

				int i = y * width + x;
				alphas[i] = alpha / (255 * (bottom - top) * (right - left));
				brightness[i] = alpha > 0 ? std::min(light / alpha, 1.0f) : 1;

				if (alphas[i] > 0.5f)
				{
					sorted.push_back(brightness[i]);
				}
			}
		}

		std::sort(sorted.begin(), sorted.end());
		float darkest = sorted.empty() ? 0 : sorted[sorted.size() / 50];
		float brightest = sorted.empty() ? 1 : sorted[sorted.size() - 1 - sorted.size() / 50];
		float contrast = std::max(brightest - darkest, kMinContrast);

		auto get_alpha = [&](int x, int y)
		{
			return x >= 0 && x < width && y >= 0 && y < height ? alphas[y * width + x] : 0;
		};

		U8* mask = (U8*)malloc(width * height);

		for (int y = 0; y < height; y++)
		{
			for (int x = 0; x < width; x++)
			{
				float inner = std::min({ get_alpha(x - 1, y), get_alpha(x + 1, y), get_alpha(x, y - 1), get_alpha(x, y + 1), get_alpha(x, y) });
				float darkness = (brightest - brightness[y * width + x]) / contrast;
				float strength = std::max(1 - inner, std::min(darkness, 1.0f));
				mask[y * width + x] = (U8)lroundf(get_alpha(x, y) * strength * 255);
			}
		}

		return mask;
	}

	glyph_entity* glyph_freetype_provider::get_glyph(face_entity* fe, FT_UInt index, int fontsize, bool is_bold)
	{
		bool is_emboldened = is_bold && !fe->is_bold();
		U64 key = ((U64)index << 32) | ((U64)fontsize << 1) | (is_emboldened ? 1 : 0);
		auto it = fe->m_ge.find(key);

		if (it != fe->m_ge.end())
		{
			return it->second;
		}

		prepare_face(fe, fontsize);

		glyph_entity* ge = new glyph_entity();
		fe->m_ge[key] = ge;

		FT_GlyphSlot slot = fe->m_face->glyph;
		bool has_outlines = FT_IS_SCALABLE(fe->m_face);

		// Some outline fonts carry black and white bitmaps for small sizes.
		if (FT_Load_Glyph(fe->m_face, index, has_outlines ? FT_LOAD_NO_BITMAP : FT_LOAD_COLOR) != 0)
		{
			return ge;
		}

		if (has_outlines && FT_HAS_COLOR(fe->m_face) && slot->format == FT_GLYPH_FORMAT_OUTLINE && slot->outline.n_points == 0)
		{
			if (FT_Load_Glyph(fe->m_face, index, FT_LOAD_COLOR) != 0)
			{
				return ge;
			}
		}

		if (is_emboldened && slot->format == FT_GLYPH_FORMAT_OUTLINE)
		{
			FT_GlyphSlot_Embolden(slot);
		}

		// FreeType has a limit for the size of a bitmap.
		if (FT_Render_Glyph(slot, FT_RENDER_MODE_NORMAL) != 0)
		{
			LogTooLarge(fontsize);
			return ge;
		}

		const FT_Bitmap& bitmap = slot->bitmap;
		ge->m_advance = slot->advance.x >> 6;

		if (bitmap.width == 0 || bitmap.rows == 0)
		{
			return ge;
		}

		if (bitmap.pixel_mode == FT_PIXEL_MODE_GRAY && fe->m_scale == 1)
		{
			ge->m_width = bitmap.width;
			ge->m_height = bitmap.rows;
			ge->m_left = slot->bitmap_left;
			ge->m_top = slot->bitmap_top;
			ge->m_image = (U8*)malloc(ge->m_width * ge->m_height);

			for (int y = 0; y < ge->m_height; y++)
			{
				memcpy(ge->m_image + y * ge->m_width, bitmap.buffer + y * bitmap.pitch, ge->m_width);
			}
		}
		else if (bitmap.pixel_mode == FT_PIXEL_MODE_BGRA)
		{
			S64 width = std::max(lroundf(bitmap.width * fe->m_scale), 1L);
			S64 height = std::max(lroundf(bitmap.rows * fe->m_scale), 1L);

			if (width * height > INT_MAX / 4)
			{
				LogTooLarge(fontsize);
				ge->m_advance = 0;
				return ge;
			}

			ge->m_width = (int)width;
			ge->m_height = (int)height;
			ge->m_left = lroundf(slot->bitmap_left * fe->m_scale);
			ge->m_top = lroundf(slot->bitmap_top * fe->m_scale);
			ge->m_advance = lroundf(slot->advance.x * fe->m_scale / 64);
			ge->m_image = create_picture_mask(bitmap, ge->m_width, ge->m_height);
		}

		m_glyph_bytes += ge->m_width * ge->m_height;
		return ge;
	}

	glyph_entity* glyph_freetype_provider::get_character_glyph(font_entity* font, const font_entity::character& character, Uint32 code, int fontsize)
	{
		static glyph_entity s_nothing;

		face_entity* fe = get_source_face(font, character.m_source);

		if (!fe || (character.m_glyph == 0 && is_invisible(code)))
		{
			return &s_nothing;
		}

		return get_glyph(fe, character.m_glyph, fontsize, character.m_source == 0 ? font->m_is_bold : font->m_is_fallback_bold);
	}

	//
	//	layout
	//

	bool glyph_freetype_provider::has_characters(face_entity* fe, const std::vector<Uint32>& codes, int begin, int end)
	{
		Uint32 previous = 0;

		for (int i = begin; i < end; i++)
		{
			Uint32 code = codes[i];

			if (is_invisible(code))
			{
				continue;
			}

			if (FT_Get_Char_Index(fe->m_face, code) == 0)
			{
				// HarfBuzz takes the letter that has the mark in it when a font lacks the mark.
				if (!previous || !hb_unicode_compose(hb_unicode_funcs_get_default(), previous, code, &code) || FT_Get_Char_Index(fe->m_face, code) == 0)
				{
					return false;
				}
			}

			previous = code;
		}

		return true;
	}

	// Finds one font for characters that are drawn together. Returns -1 when no font has them all.
	int glyph_freetype_provider::get_cluster_source(font_entity* font, const std::vector<Uint32>& codes, int begin, int end)
	{
		static const size_t kMaxClusters = 4096;

		std::u32string key(codes.begin() + begin, codes.begin() + end);
		auto it = font->m_clusters.find(key);

		if (it != font->m_clusters.end())
		{
			return it->second;
		}

		if (font->m_clusters.size() >= kMaxClusters)
		{
			font->m_clusters.clear();
		}

		int& result = font->m_clusters[key];
		int source = get_character(font, codes[begin]).m_source;

		for (int candidate : { 0, source })
		{
			face_entity* fe = get_source_face(font, candidate);

			if (fe && has_characters(fe, codes, begin, end))
			{
				return result = candidate;
			}
		}

		static const Uint32 kKeycap = 0x20E3;
		font_entity::fallback_list& fallbacks = get_fallbacks(font, is_emoji(codes[begin]) || codes[end - 1] == kKeycap);

		for (int i = 0; i < fallbacks.m_fonts->size(); i++)
		{
			bool has_all = true;

			for (int character = begin; has_all && character < end; character++)
			{
				has_all = is_invisible(codes[character]) || fallbacks.m_fonts->has_character(i, codes[character]);
			}

			if (has_all && get_source_face(font, get_fallback_source(font, fallbacks, i)))
			{
				return result = fallbacks.m_sources[i];
			}
		}

		return result = -1;
	}

	void glyph_freetype_provider::shape_run(font_entity* font, text_layout& layout, text_run& run, int source, int fontsize)
	{
		face_entity* fe = get_source_face(font, source);

		if (!fe)
		{
			return;
		}

		bool is_bold = source == 0 ? font->m_is_bold : font->m_is_fallback_bold;
		bool is_emboldened = is_bold && !fe->is_bold();
		prepare_face(fe, fontsize);

		if (!fe->m_shaper)
		{
			fe->m_shaper = hb_ft_font_create_referenced(fe->m_face);
			hb_ft_font_set_load_flags(fe->m_shaper, FT_IS_SCALABLE(fe->m_face) ? FT_LOAD_NO_BITMAP : FT_LOAD_COLOR);
		}

		hb_buffer_t* buffer = m_buffer;
		hb_buffer_clear_contents(buffer);
		hb_buffer_add_utf32(buffer, layout.m_codes.data(), layout.size(), run.m_begin, run.m_end - run.m_begin);
		hb_buffer_set_direction(buffer, run.m_level & 1 ? HB_DIRECTION_RTL : HB_DIRECTION_LTR);
		hb_buffer_guess_segment_properties(buffer);

		// Letters with marks stand as far apart as the letters without marks, which are not shaped.
		static const hb_feature_t kLetterFeatures[] = {
			{ HB_TAG('k', 'e', 'r', 'n'), 0, HB_FEATURE_GLOBAL_START, HB_FEATURE_GLOBAL_END },
			{ HB_TAG('l', 'i', 'g', 'a'), 0, HB_FEATURE_GLOBAL_START, HB_FEATURE_GLOBAL_END },
			{ HB_TAG('c', 'l', 'i', 'g'), 0, HB_FEATURE_GLOBAL_START, HB_FEATURE_GLOBAL_END },
		};

		hb_script_t script = hb_buffer_get_script(buffer);
		bool is_alphabet = script == HB_SCRIPT_LATIN || script == HB_SCRIPT_GREEK || script == HB_SCRIPT_CYRILLIC;
		hb_shape(fe->m_shaper, buffer, kLetterFeatures, is_alphabet ? 3 : 0);

		unsigned int count = 0;
		const hb_glyph_info_t* infos = hb_buffer_get_glyph_infos(buffer, &count);
		const hb_glyph_position_t* positions = hb_buffer_get_glyph_positions(buffer, &count);
		std::fill(layout.m_advances.begin() + run.m_begin, layout.m_advances.begin() + run.m_end, 0);

		for (int i = run.m_begin + 1; i < run.m_end; i++)
		{
			m_has_glyph[i] = false;
		}

		run.m_glyphs.reserve(count);

		// FreeType widens the advance of an emboldened glyph by the same strength.
		float extra_advance = is_emboldened ? FT_MulFix(fe->m_face->units_per_EM, fe->m_face->size->metrics.y_scale) / 24 : 0;

		for (unsigned int i = 0; i < count; i++)
		{
			shaped_glyph glyph;
			float advance = positions[i].x_advance ? positions[i].x_advance * fe->m_scale + extra_advance : 0;
			glyph.m_image = get_glyph(fe, infos[i].codepoint, fontsize, is_bold);
			glyph.m_character = infos[i].cluster;
			glyph.m_advance = (int)advance >> 6;
			glyph.m_x = lroundf(positions[i].x_offset * fe->m_scale / 64);
			glyph.m_y = lroundf(positions[i].y_offset * fe->m_scale / 64);
			run.m_glyphs.push_back(glyph);
			layout.m_advances[glyph.m_character] += glyph.m_advance;
			m_has_glyph[glyph.m_character] = true;
		}

		// No line ends inside a glyph that stands for several characters.
		for (int i = run.m_begin + 1; i < run.m_end; i++)
		{
			layout.m_is_cluster_start[i] = layout.m_is_cluster_start[i] && m_has_glyph[i];
		}
	}

	void glyph_freetype_provider::set_glyphs(text_layout& layout, font_entity* font, int fontsize)
	{
		int run_source = -1;
		hb_script_t run_script = HB_SCRIPT_COMMON;
		m_has_glyph.assign(layout.size(), true);

		auto finish_run = [&]()
		{
			if (!layout.m_runs.empty() && layout.m_runs.back().m_is_shaped && layout.m_runs.back().m_glyphs.empty())
			{
				shape_run(font, layout, layout.m_runs.back(), run_source, fontsize);
			}
		};

		for (int begin = 0, end; begin < layout.size(); begin = end)
		{
			end = begin + 1;

			while (end < layout.size() && !layout.m_is_cluster_start[end])
			{
				end++;
			}

			if (layout.is_line_break(begin))
			{
				continue;
			}

			bool is_shaped = layout.needs_shaping(begin, end);
			int cluster_source = is_shaped && end - begin > 1 ? get_cluster_source(font, layout.m_codes, begin, end) : -1;

			for (int i = begin; i < end; i++)
			{
				Uint32 code = layout.m_codes[i];
				U8 level = layout.m_levels[i];
				int source = 0;
				hb_script_t script = HB_SCRIPT_COMMON;

				if (is_shaped)
				{
					source = cluster_source >= 0 ? cluster_source : get_character(font, code).m_source;
					script = hb_unicode_script(hb_unicode_funcs_get_default(), code);
				}
				else
				{
					const font_entity::character& character = get_character(font, code);
					source = character.m_source;
					layout.m_images[i] = get_character_glyph(font, character, code, fontsize);
					layout.m_advances[i] = layout.m_images[i]->m_advance;
				}

				layout.m_has_fallback |= source > 0;

				bool has_script = script != HB_SCRIPT_COMMON && script != HB_SCRIPT_INHERITED && script != HB_SCRIPT_UNKNOWN;
				bool is_same_script = !has_script || run_script == HB_SCRIPT_COMMON || script == run_script;
				text_run* run = layout.m_runs.empty() ? NULL : &layout.m_runs.back();

				if (run && run->m_end == i && run->m_level == level && run->m_is_shaped == is_shaped && (!is_shaped || (source == run_source && is_same_script)))
				{
					run->m_end++;
				}
				else
				{
					finish_run();
					layout.m_runs.push_back({ i, i + 1, level, is_shaped, {} });
					run_source = source;
					run_script = HB_SCRIPT_COMMON;
				}

				if (has_script)
				{
					run_script = script;
				}
			}
		}

		finish_run();
	}

	static void draw_glyph(alpha* im, const glyph_entity* ge, int x, int y, bool is_shaped)
	{
		int left = x + ge->m_left;
		int top = y - ge->m_top;
		int first_column = std::max(0, -left);
		int last_column = std::min(ge->m_width, im->m_pitch - left);
		int last_row = std::min(ge->m_height, im->m_height - top);

		if (first_column >= last_column)
		{
			return;
		}

		for (int row = std::max(0, -top); row < last_row; row++)
		{
			const U8* source = ge->m_image + row * ge->m_width;
			U8* target = im->m_data + (top + row) * im->m_pitch + left;

			// A mark is drawn over its letter. Letters that are not shaped replace the pixels in their box, which existing projects are made for.
			if (!is_shaped)
			{
				memcpy(target + first_column, source + first_column, last_column - first_column);
				continue;
			}

			for (int column = first_column; column < last_column; column++)
			{
				target[column] = std::max(target[column], source[column]);
			}
		}
	}

	// Calls the function with each glyph of a line and the position of its pen.
	template <typename Function>
	static void for_each_glyph(const text_layout& layout, const text_line& line, int pen_x, Function function)
	{
		for (const text_piece& piece : layout.get_pieces(line))
		{
			if (!piece.m_run->m_is_shaped)
			{
				for (int i = piece.m_begin; i < piece.m_end; i++)
				{
					function(layout.m_images[i], pen_x, 0, false);
					pen_x += layout.m_advances[i];
				}

				continue;
			}

			for (const shaped_glyph& glyph : piece.m_run->m_glyphs)
			{
				if (glyph.m_character >= piece.m_begin && glyph.m_character < piece.m_end)
				{
					function(glyph.m_image, pen_x + glyph.m_x, glyph.m_y, true);
					pen_x += glyph.m_advance;
				}
			}
		}
	}

	static int get_line_x(const text_layout& layout, const text_line& line, int width, const char* alignment)
	{
		int x = 0;

		if (strcmp(alignment, "right") == 0)
		{
			x = width - layout.get_width(line) - 4;		// hack, чуть справа отступ
		}
		else if (strcmp(alignment, "center") == 0)
		{
			x = (width - layout.get_width(line)) / 2;
		}

		if (x >= 0)
		{
			return x;
		}

		// The space at the end of a full line and the margin on the right push its first letters out of the picture.
		bool is_cut = false;

		for_each_glyph(layout, line, x, [&](const glyph_entity* ge, int pen_x, int, bool)
		{
			int cut_columns = std::min(-(pen_x + ge->m_left), ge->m_width);

			for (int row = 0; cut_columns > 0 && !is_cut && row < ge->m_height; row++)
			{
				const U8* pixels = ge->m_image + row * ge->m_width;
				is_cut = std::any_of(pixels, pixels + cut_columns, [](U8 value) { return value > 0; });
			}
		});

		return is_cut ? 0 : x;
	}

	static bool has_ink(const glyph_entity* ge, int row)
	{
		// The smoothing of an outline leaves traces beside it that nobody sees.
		static const U8 kMinInk = 32;

		const U8* pixels = ge->m_image + row * ge->m_width;
		return std::any_of(pixels, pixels + ge->m_width, [](U8 value) { return value >= kMinInk; });
	}

	struct text_margins
	{
		int m_top;
		int m_bottom;
	};

	// Finds how many rows a text needs above and below its lines to show all of its glyphs.
	static text_margins get_missing_rows(const text_layout& layout, const std::vector<text_line>& lines, int height, int pen_y, int line_height)
	{
		text_margins margins = { 0, 0 };

		for (const text_line& line : lines)
		{
			for_each_glyph(layout, line, 0, [&](const glyph_entity* ge, int, int y, bool)
			{
				int top = pen_y - y - ge->m_top;

				for (int row = 0; row < ge->m_height && top + row < -margins.m_top; row++)
				{
					if (has_ink(ge, row))
					{
						margins.m_top = -(top + row);
					}
				}

				for (int row = ge->m_height - 1; row >= 0 && top + row >= height + margins.m_bottom; row--)
				{
					if (has_ink(ge, row))
					{
						margins.m_bottom = top + row + 1 - height;
					}
				}
			});

			pen_y += line_height;
		}

		return margins;
	}

	smart_ptr<alpha> glyph_freetype_provider::render_string(const std::string& str, const char* alignment, const std::string& fontname,
		bool is_bold, int fontsize, int boxw, int boxh, float* baseline)
	{
		close_unused_faces();

		font_entity* font = get_font(fontname, is_bold);
		face_entity* fe = get_source_face(font, 0);
		if (fe == NULL)
		{
			return NULL;
		}

		prepare_face(fe, fontsize);

		// The metrics are copied, because the face gets other sizes when it also replaces another font.
		FT_Size_Metrics metrics = fe->m_face->size->metrics;
		metrics.height = metrics.height * fe->m_scale;
		metrics.ascender = metrics.ascender * fe->m_scale;
		metrics.descender = metrics.descender * fe->m_scale;

		*baseline = int(metrics.height * 0.5f - metrics.ascender) >> 6;

		int vertAdvance = metrics.height >> 6;

		text_layout layout(str);
		set_glyphs(layout, font, fontsize);
		std::vector<text_line> lines = layout.get_lines(boxw);

		if (boxw == 0)
		{
			for (const text_line& line : lines)
			{
				boxw = std::max(boxw, layout.get_width(line));
			}
		}

		bool has_given_height = boxh != 0;

		if (!has_given_height)
		{
			boxh = (int)lines.size() * vertAdvance;
		}

		// it's needs for corona ?
		if ((boxw & 0x3) != 0)
		{
			boxw = (boxw + 3) & -4;

			// Windows too measures the height with the given width and draws the lines with the rounded one.
			lines = layout.get_lines(boxw);
		}

		int pen_y = (metrics.height + metrics.descender) >> 6;

		// The marks of a fallback font may stand higher or lower than the font of the text has room for.
		if (layout.m_has_fallback && !has_given_height)
		{
			text_margins margins = get_missing_rows(layout, lines, boxh, pen_y, vertAdvance);
			boxh += margins.m_top + margins.m_bottom;
			pen_y += margins.m_top;

			// The offset counts from the middle of the text.
			*baseline += (margins.m_bottom - margins.m_top) * 0.5f;
		}

		// The bitmap made from this one has four bytes per pixel, and its size has to fit an int.
		if ((S64)boxw * boxh > INT_MAX / 4)
		{
			LogTooLarge(fontsize);
			return new alpha(0, boxh);
		}

		alpha* im = new alpha(boxw, boxh);
		memset(im->m_data, 0, im->m_pitch * im->m_height);

		for (const text_line& line : lines)
		{
			int pen_x = get_line_x(layout, line, im->m_width, alignment);

			for_each_glyph(layout, line, pen_x, [&](const glyph_entity* ge, int x, int y, bool is_shaped)
			{
				draw_glyph(im, ge, x, pen_y - y, is_shaped);
			});

			pen_y += vertAdvance;
		}

		return im;
	}

	const char* glyph_freetype_provider::getFace(const char* path)
	{
		static std::string res;
		FT_Face face = NULL;
		std::string url = m_base_dir + path;
		FT_New_Face(m_lib, url.c_str(), 0, &face);
		if (face)
		{
			res = face->family_name;
			res += ' ';
			res += face->style_name;
			FT_Done_Face(face);
			return res.c_str();
		}
		return NULL;
	}

	bool glyph_freetype_provider::getMetrics(const char* fontname, float size, float* ascent, float* descent, float* height, float* leading)
	{
		close_unused_faces();

		face_entity* fe = get_source_face(get_font(fontname, false), 0);

		if (fe == NULL || !FT_IS_SCALABLE(fe->m_face))
		{
			return false;
		}

		FT_Face face = fe->m_face;
		float scale = size / face->units_per_EM;

		*ascent = face->ascender * scale;
		*descent = face->descender * scale;
		*height = *ascent - *descent;
		*leading = face->height * scale - *height;
		return true;
	}


}
