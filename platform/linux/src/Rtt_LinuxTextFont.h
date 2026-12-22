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
#include "imgui/imgui.h"
#include <ft2build.h>
#include <freetype/freetype.h>
#include <string>
#include <unordered_map>
#include <vector>

namespace Rtt
{
	/// A font of one size for the native text fields and boxes, with the glyphs drawn so far in an OpenGL texture.
	/// Characters the font lacks come from the installed fonts.
	class LinuxTextFont
	{
	public:
		LinuxTextFont(const std::string& name, bool isBold, float pixelSize);
		~LinuxTextFont();

		LinuxTextFont(const LinuxTextFont&) = delete;
		LinuxTextFont& operator=(const LinuxTextFont&) = delete;

		const std::string& GetName() const { return fName; }
		bool IsBold() const { return fIsBold; }
		float GetPixelSize() const { return fPixelSize; }

		/// The distance from the top of a line to its baseline
		int GetAscent() const { return fAscent; }
		int GetLineHeight() const { return fLineHeight; }
		int GetAverageCharacterWidth() const { return fAverageCharacterWidth; }

		/// The largest font size in pixels whose lines are not higher than the given height
		float GetPixelSizeForLineHeight(int height) const;

		int GetAdvance(char32_t code);

		/// Makes room for new glyphs when the texture was full in the last frame.
		void BeginFrame();

		/// Has to be called for every character of a frame before the first DrawGlyph() call of that frame.
		void PrepareGlyph(char32_t code);

		/// Sends the glyphs added since the last call to the texture.
		void UpdateTexture();

		void DrawGlyph(ImDrawList& drawList, char32_t code, float x, float baseline, ImU32 color);

	private:
		struct Face
		{
			FT_Face face;

			// Fonts that consist of pictures come in fixed sizes, and their glyphs are drawn smaller.
			float scale;
		};

		struct Glyph
		{
			size_t faceIndex;
			FT_UInt index;
			int advance;

			bool isPrepared;
			bool isColored;
			int x;
			int y;
			int width;
			int height;
			int left;
			int top;
		};

		void AddFace(FT_Face face);
		Glyph& GetGlyph(char32_t code);
		bool LoadGlyph(const Glyph& glyph);
		bool Reserve(int width, int height, int& outX, int& outY);

		std::string fName;
		bool fIsBold;
		float fPixelSize;
		int fAscent;
		int fLineHeight;
		int fAverageCharacterWidth;
		std::vector<Face> fFaces;
		std::unordered_map<char32_t, Glyph> fGlyphs;

		// The texture's pixels, filled in rows from top to bottom
		std::vector<U32> fPixels;
		int fTextureWidth;
		int fTextureHeight;
		int fNextX;
		int fNextY;
		int fRowHeight;
		U32 fTexture;
		int fUploadedHeight;
		bool fIsTextureChanged;
		bool fIsTextureFull;
	};
}; // namespace Rtt
