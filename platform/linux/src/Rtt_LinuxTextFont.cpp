//////////////////////////////////////////////////////////////////////////////
//
// This file is part of the Corona game engine.
// For overview and more information on licensing please refer to README.md
// Home page: https://github.com/coronalabs/corona
// Contact: support@coronalabs.com
//
//////////////////////////////////////////////////////////////////////////////

#include "Core/Rtt_Build.h"
#include "Rtt_LinuxTextFont.h"
#include "Rtt_Freetype.h"
#include "Rtt_LinuxTextLayout.h"
#include <SDL_opengl.h>
#include <freetype/ftsynth.h>
#include <freetype/tttables.h>
#include <algorithm>
#include <cmath>

using namespace std;

namespace Rtt
{
	static const int kSmallTextureWidth = 512;
	static const int kLargeTextureWidth = 2048;
	static const int kMinTextureHeight = 128;
	static const int kMaxTextureHeight = 4096;

	// Line height, ascent and average width in font units, as Windows reads them from a font
	struct FontMetrics
	{
		int ascent;
		int descent;
		int averageWidth;
	};

	static FontMetrics GetFontMetrics(FT_Face face)
	{
		const TT_OS2* table = (const TT_OS2*)FT_Get_Sfnt_Table(face, FT_SFNT_OS2);

		if (table && table->version != 0xFFFF && table->usWinAscent + table->usWinDescent > 0)
		{
			return { table->usWinAscent, table->usWinDescent, table->xAvgCharWidth };
		}

		return { face->ascender, -face->descender, face->units_per_EM / 2 };
	}

	static bool IsInvisible(char32_t code)
	{
		return code < 0x20 || (code >= 0x7F && code < 0xA0) || is_invisible(code);
	}

	LinuxTextFont::LinuxTextFont(const string& name, bool isBold, float pixelSize)
		: fName(name)
		, fIsBold(isBold)
		, fPixelSize(max(pixelSize, 1.0f))
		, fAscent(0)
		, fLineHeight(0)
		, fAverageCharacterWidth(0)
		, fTextureWidth(fPixelSize > 64 ? kLargeTextureWidth : kSmallTextureWidth)
		, fTextureHeight(0)
		, fNextX(0)
		, fNextY(0)
		, fRowHeight(0)
		, fTexture(0)
		, fUploadedHeight(0)
		, fIsTextureChanged(false)
		, fIsTextureFull(false)
	{
		AddFace(getGlyphProvider()->open_face(name));

		FT_Face face = fFaces[0].face;
		FontMetrics metrics = GetFontMetrics(face);
		float scale = fPixelSize / face->units_per_EM;

		fAscent = (int)lroundf(metrics.ascent * scale);
		fLineHeight = max(fAscent + (int)lroundf(metrics.descent * scale), 1);
		fAverageCharacterWidth = max((int)lroundf(metrics.averageWidth * scale), 1);
	}

	LinuxTextFont::~LinuxTextFont()
	{
		for (const Face& face : fFaces)
		{
			FT_Done_Face(face.face);
		}

		if (fTexture)
		{
			glDeleteTextures(1, &fTexture);
		}
	}

	float LinuxTextFont::GetPixelSizeForLineHeight(int height) const
	{
		FT_Face face = fFaces[0].face;
		FontMetrics metrics = GetFontMetrics(face);
		return max(floorf((float)height * face->units_per_EM / (metrics.ascent + metrics.descent)), 1.0f);
	}

	void LinuxTextFont::AddFace(FT_Face face)
	{
		// Pictures that are too small are not enlarged.
		float scale = min(glyph_freetype_provider::set_size(face, fPixelSize), 1.0f);
		fFaces.push_back({ face, scale });
	}

	LinuxTextFont::Glyph& LinuxTextFont::GetGlyph(char32_t code)
	{
		auto it = fGlyphs.find(code);

		if (it != fGlyphs.end())
		{
			return it->second;
		}

		Glyph glyph = {};

		if (IsInvisible(code))
		{
			glyph.isPrepared = true;
			return fGlyphs[code] = glyph;
		}

		for (size_t i = 0; i < fFaces.size() && glyph.index == 0; i++)
		{
			glyph.faceIndex = i;
			glyph.index = FT_Get_Char_Index(fFaces[i].face, code);
		}

		if (glyph.index == 0)
		{
			glyph.faceIndex = 0;

			if (FT_Face face = getGlyphProvider()->open_fallback_face(fName, fIsBold, code))
			{
				AddFace(face);
				glyph.faceIndex = fFaces.size() - 1;
				glyph.index = FT_Get_Char_Index(face, code);
			}
		}

		if (LoadGlyph(glyph))
		{
			const Face& face = fFaces[glyph.faceIndex];
			glyph.advance = (int)lroundf(face.face->glyph->advance.x / 64.0f * face.scale);
		}

		return fGlyphs[code] = glyph;
	}

	bool LinuxTextFont::LoadGlyph(const Glyph& glyph)
	{
		FT_Face face = fFaces[glyph.faceIndex].face;

		// Some outline fonts carry black and white bitmaps for small sizes.
		int flags = FT_HAS_COLOR(face) || !FT_IS_SCALABLE(face) ? FT_LOAD_COLOR : FT_LOAD_NO_BITMAP;

		if (FT_Load_Glyph(face, glyph.index, flags) != 0)
		{
			return false;
		}

		if (fIsBold && !(face->style_flags & FT_STYLE_FLAG_BOLD))
		{
			FT_GlyphSlot_Embolden(face->glyph);
		}

		return true;
	}

	int LinuxTextFont::GetAdvance(char32_t code)
	{
		return GetGlyph(code).advance;
	}

	void LinuxTextFont::BeginFrame()
	{
		if (!fIsTextureFull)
		{
			return;
		}

		fIsTextureFull = false;
		fNextX = 0;
		fNextY = 0;
		fRowHeight = 0;

		for (auto& it : fGlyphs)
		{
			it.second.isPrepared = IsInvisible(it.first);
		}
	}

	bool LinuxTextFont::Reserve(int width, int height, int& outX, int& outY)
	{
		// A gap keeps the filtering of one glyph away from the next one.
		width += 1;
		height += 1;

		if (width > fTextureWidth)
		{
			return false;
		}

		if (fNextX + width > fTextureWidth)
		{
			fNextX = 0;
			fNextY += fRowHeight;
			fRowHeight = 0;
		}

		int textureHeight = max(fTextureHeight, kMinTextureHeight);

		while (fNextY + height > textureHeight)
		{
			textureHeight *= 2;
		}

		if (textureHeight > kMaxTextureHeight)
		{
			fIsTextureFull = true;
			return false;
		}

		if (textureHeight != fTextureHeight)
		{
			fTextureHeight = textureHeight;
			fPixels.resize(fTextureWidth * fTextureHeight);
		}

		outX = fNextX;
		outY = fNextY;
		fNextX += width;
		fRowHeight = max(fRowHeight, height);
		return true;
	}

	void LinuxTextFont::PrepareGlyph(char32_t code)
	{
		Glyph& glyph = GetGlyph(code);

		if (glyph.isPrepared)
		{
			return;
		}

		glyph.isPrepared = true;
		glyph.width = 0;
		glyph.height = 0;

		if (!LoadGlyph(glyph))
		{
			return;
		}

		FT_GlyphSlot slot = fFaces[glyph.faceIndex].face->glyph;

		if (FT_Render_Glyph(slot, FT_RENDER_MODE_NORMAL) != 0)
		{
			return;
		}

		const FT_Bitmap& bitmap = slot->bitmap;
		bool isColored = bitmap.pixel_mode == FT_PIXEL_MODE_BGRA;

		if ((bitmap.pixel_mode != FT_PIXEL_MODE_GRAY && !isColored) || bitmap.width == 0 || bitmap.rows == 0)
		{
			return;
		}

		float scale = fFaces[glyph.faceIndex].scale;
		int width = max((int)lroundf(bitmap.width * scale), 1);
		int height = max((int)lroundf(bitmap.rows * scale), 1);

		if (!Reserve(width, height, glyph.x, glyph.y))
		{
			return;
		}

		for (int y = 0; y < height; y++)
		{
			int top = y * bitmap.rows / height;
			int bottom = max((int)((y + 1) * bitmap.rows / height), top + 1);

			for (int x = 0; x < width; x++)
			{
				int left = x * bitmap.width / width;
				int right = max((int)((x + 1) * bitmap.width / width), left + 1);

				U32 sums[4] = {};

				for (int row = top; row < bottom; row++)
				{
					const U8* source = bitmap.buffer + row * bitmap.pitch;

					for (int column = left; column < right; column++)
					{
						if (isColored)
						{
							for (int channel = 0; channel < 4; channel++)
							{
								sums[channel] += source[column * 4 + channel];
							}
						}
						else
						{
							sums[3] += source[column];
						}
					}
				}

				U32 count = (bottom - top) * (right - left);
				U32 alpha = sums[3] / count;
				U32 red = 255;
				U32 green = 255;
				U32 blue = 255;

				// FreeType multiplies the colours of a picture by its alpha, and ImGui blends without that.
				if (isColored && sums[3] > 0)
				{
					blue = min(sums[0] * 255 / sums[3], (U32)255);
					green = min(sums[1] * 255 / sums[3], (U32)255);
					red = min(sums[2] * 255 / sums[3], (U32)255);
				}

				fPixels[(glyph.y + y) * fTextureWidth + glyph.x + x] = IM_COL32(red, green, blue, alpha);
			}
		}

		glyph.isColored = isColored;
		glyph.width = width;
		glyph.height = height;
		glyph.left = (int)lroundf(slot->bitmap_left * scale);
		glyph.top = (int)lroundf(slot->bitmap_top * scale);
		fIsTextureChanged = true;
	}

	void LinuxTextFont::UpdateTexture()
	{
		if (!fIsTextureChanged)
		{
			return;
		}

		GLint previousTexture;
		glGetIntegerv(GL_TEXTURE_BINDING_2D, &previousTexture);

		if (!fTexture)
		{
			glGenTextures(1, &fTexture);
			glBindTexture(GL_TEXTURE_2D, fTexture);
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
		}

		glBindTexture(GL_TEXTURE_2D, fTexture);

		if (fUploadedHeight != fTextureHeight)
		{
			glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, fTextureWidth, fTextureHeight, 0, GL_RGBA, GL_UNSIGNED_BYTE, fPixels.data());
			fUploadedHeight = fTextureHeight;
		}
		else
		{
			glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, fTextureWidth, fNextY + fRowHeight, GL_RGBA, GL_UNSIGNED_BYTE, fPixels.data());
		}

		glBindTexture(GL_TEXTURE_2D, previousTexture);
		fIsTextureChanged = false;
	}

	void LinuxTextFont::DrawGlyph(ImDrawList& drawList, char32_t code, float x, float baseline, ImU32 color)
	{
		const Glyph& glyph = GetGlyph(code);

		if (!glyph.isPrepared || glyph.width == 0)
		{
			return;
		}

		// Pictures keep their own colours, but are as transparent as the text around them.
		ImU32 drawnColor = glyph.isColored ? color | (IM_COL32_WHITE & ~IM_COL32_A_MASK) : color;

		ImVec2 topLeft(x + glyph.left, baseline - glyph.top);
		ImVec2 bottomRight(topLeft.x + glyph.width, topLeft.y + glyph.height);
		ImVec2 textureTopLeft((float)glyph.x / fTextureWidth, (float)glyph.y / fTextureHeight);
		ImVec2 textureBottomRight((float)(glyph.x + glyph.width) / fTextureWidth, (float)(glyph.y + glyph.height) / fTextureHeight);

		drawList.AddImage((ImTextureID)(intptr_t)fTexture, topLeft, bottomRight, textureTopLeft, textureBottomRight, drawnColor);
	}
}; // namespace Rtt
