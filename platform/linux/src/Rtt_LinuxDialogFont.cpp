//////////////////////////////////////////////////////////////////////////////
//
// This file is part of the Corona game engine.
// For overview and more information on licensing please refer to README.md
// Home page: https://github.com/coronalabs/corona
// Contact: support@coronalabs.com
//
//////////////////////////////////////////////////////////////////////////////

#include "Core/Rtt_Build.h"
#include "Rtt_LinuxDialogFont.h"
#include "imgui/imgui_internal.h"
#include "imgui/imgui_impl_opengl3.h"
#include "default.ttf.h"

#include <fontconfig/fontconfig.h>
#include <ft2build.h>
#include FT_FREETYPE_H

#include <float.h>
#include <functional>
#include <math.h>

using namespace std;

namespace
{
	// Pixel size of the loaded letters, which matches the height of ImGui's own font
	const int kLetterSize = 14;

	void ForEachLetter(const string& text, const function<void(ImWchar)>& handler)
	{
		const char* position = text.c_str();
		const char* end = position + text.size();

		while (position < end)
		{
			unsigned int letter = 0;
			position += max(ImTextCharFromUtf8(&letter, position, end), 1);

			if (letter >= ' ')
			{
				handler((ImWchar)letter);
			}
		}
	}

	// Chinese, Japanese and Korean fonts draw many of the same letters in their own way.
	const char* GetLanguage(const set<ImWchar>& letters)
	{
		const char* language = NULL;

		for (ImWchar letter : letters)
		{
			if (letter >= 0x3041 && letter <= 0x30FF)
			{
				return "ja";
			}

			if ((letter >= 0x1100 && letter <= 0x11FF) || (letter >= 0x3130 && letter <= 0x318F) || (letter >= 0xAC00 && letter <= 0xD7A3))
			{
				language = "ko";
			}
		}

		return language;
	}
}

namespace Rtt
{
	void LinuxDialogFont::Init()
	{
		fAtlas = ImGui::GetIO().Fonts;
		Build();
	}

	void LinuxDialogFont::AddText(const string& text)
	{
		set<ImWchar> letters;

		ForEachLetter(text, [this, &letters](ImWchar letter)
		{
			if (!fAtlas->Fonts[0]->FindGlyphNoFallback(letter) && fUnavailableLetters.count(letter) == 0)
			{
				letters.insert(letter);
			}
		});

		if (Load(letters))
		{
			Build();
		}
	}

	bool LinuxDialogFont::AddMissingLetters()
	{
		set<ImWchar> letters;

		for (ImWchar letter : fMissingLetters)
		{
			if (fUnavailableLetters.count(letter) == 0)
			{
				letters.insert(letter);
			}
		}

		fMissingLetters.resize(0);

		if (!Load(letters))
		{
			return false;
		}

		Build();
		ImGui_ImplOpenGL3_DestroyFontsTexture();
		ImGui_ImplOpenGL3_CreateFontsTexture();
		return true;
	}

	ImVec2 LinuxDialogFont::GetTextSize(const string& text, float wrapWidth) const
	{
		const ImFont* font = fAtlas->Fonts[0];
		ImVec2 size = font->CalcTextSizeA(font->FontSize, FLT_MAX, wrapWidth, text.c_str(), text.c_str() + text.size());
		return ImVec2(ceilf(size.x), ceilf(size.y));
	}

	bool LinuxDialogFont::Load(const set<ImWchar>& letters)
	{
		if (letters.empty())
		{
			return false;
		}

		size_t oldCount = fLetters.size();
		set<ImWchar> remainingLetters = letters;
		LoadFromSystem(remainingLetters);

		if (!remainingLetters.empty())
		{
			string text;

			for (ImWchar letter : remainingLetters)
			{
				char buffer[5];
				text += ImTextCharToUtf8(buffer, letter);
			}

			Rtt_LogException("WARNING: No installed font has these letters: %s\n", text.c_str());
			fUnavailableLetters.insert(remainingLetters.begin(), remainingLetters.end());

			// ImGui draws this letter, a question mark in a diamond, for each one that is missing.
			set<ImWchar> replacementLetter = { IM_UNICODE_CODEPOINT_INVALID };
			LoadFromSystem(replacementLetter);
		}

		return fLetters.size() > oldCount;
	}

	void LinuxDialogFont::LoadFromSystem(set<ImWchar>& letters)
	{
		FT_Library library;

		if (FT_Init_FreeType(&library) != 0)
		{
			Rtt_LogException("WARNING: Failed to load letters, because FreeType does not start.\n");
			return;
		}

		// Takes every letter that the font has out of the set.
		auto loadFrom = [this, &letters](FT_Face face)
		{
			FT_Set_Pixel_Sizes(face, 0, kLetterSize);

			for (auto it = letters.begin(); it != letters.end();)
			{
				FT_GlyphSlot slot = face->glyph;

				if (FT_Get_Char_Index(face, *it) == 0
					|| FT_Load_Char(face, *it, FT_LOAD_RENDER | FT_LOAD_NO_BITMAP | FT_LOAD_TARGET_LIGHT) != 0
					|| slot->bitmap.pixel_mode != FT_PIXEL_MODE_GRAY)
				{
					++it;
					continue;
				}

				Letter& letter = fLetters[*it];
				letter.width = slot->bitmap.width;
				letter.height = slot->bitmap.rows;
				letter.offset = ImVec2(slot->bitmap_left, -slot->bitmap_top);
				letter.advance = (slot->advance.x + 32) >> 6;
				letter.pixels.resize(letter.width * letter.height);

				for (int row = 0; row < letter.height; row++)
				{
					memcpy(letter.pixels.data() + row * letter.width, slot->bitmap.buffer + row * slot->bitmap.pitch, letter.width);
				}

				it = letters.erase(it);
			}

			FT_Done_Face(face);
		};

		FT_Face face;

		if (FT_New_Memory_Face(library, default_ttf, sizeof(default_ttf), 0, &face) == 0)
		{
			loadFrom(face);
		}

		FcFontSet* fonts = NULL;

		if (!letters.empty())
		{
			FcCharSet* charset = FcCharSetCreate();

			for (ImWchar letter : letters)
			{
				FcCharSetAddChar(charset, letter);
			}

			FcPattern* pattern = FcPatternCreate();
			FcPatternAddString(pattern, FC_FAMILY, (const FcChar8*)"sans-serif");
			FcPatternAddBool(pattern, FC_SCALABLE, FcTrue);
			FcPatternAddCharSet(pattern, FC_CHARSET, charset);

			if (const char* language = GetLanguage(letters))
			{
				FcPatternAddString(pattern, FC_LANG, (const FcChar8*)language);
			}

			FcConfigSubstitute(NULL, pattern, FcMatchPattern);
			FcDefaultSubstitute(pattern);

			FcResult result;
			fonts = FcFontSort(NULL, pattern, FcFalse, NULL, &result);
			FcPatternDestroy(pattern);
			FcCharSetDestroy(charset);
		}

		for (int i = 0; fonts && i < fonts->nfont && !letters.empty(); i++)
		{
			FcCharSet* charset;
			FcChar8* path;
			int index = 0;

			if (FcPatternGetCharSet(fonts->fonts[i], FC_CHARSET, 0, &charset) != FcResultMatch || FcPatternGetString(fonts->fonts[i], FC_FILE, 0, &path) != FcResultMatch)
			{
				continue;
			}

			bool hasLetter = false;

			for (auto it = letters.begin(); it != letters.end() && !hasLetter; ++it)
			{
				hasLetter = FcCharSetHasChar(charset, *it);
			}

			FcPatternGetInteger(fonts->fonts[i], FC_INDEX, 0, &index);

			if (hasLetter && FT_New_Face(library, (const char*)path, index, &face) == 0)
			{
				loadFrom(face);
			}
		}

		if (fonts)
		{
			FcFontSetDestroy(fonts);
		}

		FT_Done_FreeType(library);
	}

	void LinuxDialogFont::Build()
	{
		fAtlas->Clear();
		ImFont* font = fAtlas->AddFontDefault();

		if (fLetters.empty())
		{
			fAtlas->Build();
			fOutlineTop = floorf(font->Ascent + 0.5f) + fAtlas->ConfigData[0].GlyphOffset.y;
		}

		map<ImWchar, int> rectangles;

		for (const auto& it : fLetters)
		{
			// ImGui has no empty rectangles, which spaces would need.
			ImVec2 offset(it.second.offset.x, it.second.offset.y + fOutlineTop);
			rectangles[it.first] = fAtlas->AddCustomRectFontGlyph(font, it.first, max(it.second.width, 1), max(it.second.height, 1), it.second.advance, offset);
		}

		U8* pixels;
		int width;
		fAtlas->GetTexDataAsAlpha8(&pixels, &width, NULL);

		for (const auto& it : fLetters)
		{
			const ImFontAtlasCustomRect* rectangle = fAtlas->GetCustomRectByIndex(rectangles[it.first]);

			for (int row = 0; row < it.second.height && rectangle->IsPacked(); row++)
			{
				memcpy(pixels + (rectangle->Y + row) * width + rectangle->X, it.second.pixels.data() + row * it.second.width, it.second.width);
			}
		}

		font->MissingChars = &fMissingLetters;
	}
}; // namespace Rtt
