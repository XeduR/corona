//////////////////////////////////////////////////////////////////////////////
//
// This file is part of the Corona game engine.
// For overview and more information on licensing please refer to README.md
// Home page: https://github.com/coronalabs/corona
// Contact: support@coronalabs.com
//
//////////////////////////////////////////////////////////////////////////////

#include "Core/Rtt_Build.h"
#include "Rtt_GPUStream.h"
#include "Rtt_LinuxBitmap.h"
#include "Rtt_LinuxFont.h"
#include "Rtt_PlatformFont.h"
#include "Rtt_LinuxContainer.h"
#include "Rtt_Freetype.h"
#include "Display/Rtt_Display.h"
#include "Core/Rtt_FileSystem.h"
#include "Core/Rtt_String.h"
#include "Core/Rtt_Types.h"
#include "Rtt_BitmapUtils.h"
#include <SDL.h>

namespace Rtt
{
	// LinuxBaseBitmap
	LinuxBaseBitmap::LinuxBaseBitmap()
		: Super(), fData(NULL), fWidth(0), fHeight(0), fFormat(kUndefined), fProperties(0)
	{
	}

	LinuxBaseBitmap::LinuxBaseBitmap(Rtt_Allocator *context, int w, int h, uint8_t *rgba)
		: Super(), fData(NULL), fWidth(w), fHeight(h), fFormat(kRGBA), fProperties(0)
	{
		int size = fHeight * fWidth * 4;
		fData = (U8 *)Rtt_MALLOC(&context, size);
		memset(fData, 0, size);

		U8 *dst = fData;

		if (rgba)
		for (int y = 0; y < h; y++)
		{
			for (int x = 0; x < w; x++)
			{
				// premultiple alpha
				dst[0] = (rgba[0] * rgba[3]) >> 8;
				dst[1] = (rgba[1] * rgba[3]) >> 8;
				dst[2] = (rgba[2] * rgba[3]) >> 8;
				dst[3] = rgba[3];

				dst += 4;
				rgba += 4;
			}
		}

		fFormat = kRGBA;
	}

	LinuxBaseBitmap::~LinuxBaseBitmap()
	{
		free(fData);
	}

	const void *LinuxBaseBitmap::GetBits(Rtt_Allocator *context) const
	{
		return fData;
	}

	U32 LinuxBaseBitmap::Width() const
	{
		//return ( ! IsPropertyInternal( kIsBitsAutoRotated ) ? SourceWidth() : UprightWidth() );
		return fWidth;
	}

	U32 LinuxBaseBitmap::Height() const
	{
		//return ( ! IsPropertyInternal( kIsBitsAutoRotated ) ? SourceHeight() : UprightHeight() );
		return fHeight;
	}

	PlatformBitmap::Format LinuxBaseBitmap::GetFormat() const
	{
		return fFormat;
	}

	bool LinuxBaseBitmap::IsProperty(PropertyMask mask) const
	{
		return IsPropertyInternal(mask);
	}

	void LinuxBaseBitmap::SetProperty(PropertyMask mask, bool newValue)
	{
		if (!Super::IsPropertyReadOnly(mask))
		{
			const U8 p = fProperties;
			const U8 propertyMask = (U8)mask;
			fProperties = (newValue ? p | propertyMask : p & ~propertyMask);
		}

		switch (mask)
		{
			case kIsBitsFullResolution:
				break;
			case kIsBitsAutoRotated:
				break;
			default:
				break;
		}
	}

	enum ImageFileType
	{
		kUnknownFile,
		kBMPFile,
		kJPGFile,
		kPNGFile
	};

	// GDI+ on Windows goes by the content of a file and ignores its name.
	static ImageFileType GetImageFileType(const char *path)
	{
		unsigned char start[4] = { 0 };
		FILE* f = fopen(path, "rb");
		if (f)
		{
			size_t length = fread(start, 1, sizeof(start), f);
			fclose(f);

			if (length == sizeof(start))
			{
				if (memcmp(start, "BM", 2) == 0)
				{
					return kBMPFile;
				}
				if (memcmp(start, "\xFF\xD8\xFF", 3) == 0)
				{
					return kJPGFile;
				}
				if (memcmp(start, "\x89PNG", 4) == 0)
				{
					return kPNGFile;
				}
			}
		}

		return kUnknownFile;
	}

	bool LinuxBaseBitmap::LoadFileBitmap(Rtt_Allocator &context, const char *path)
	{
		Rtt_ASSERT(fData == NULL);

		const ImageFileType type = GetImageFileType(path);
		if (type == kBMPFile)
		{
			fData = bitmapUtil::loadBMP(path, fWidth, fHeight, fFormat);
			if (fData)
			{
				fFormat = kRGBA;
			}
		}
		else if (type == kPNGFile)
		{
			FILE* f = fopen(path, "rb");
			if (f)
			{
				fData = bitmapUtil::loadPNG(f, fWidth, fHeight);
				if (fData)
				{
					fFormat = kRGBA;
				}
				fclose(f);
			}
		}
		else if (type == kJPGFile)
		{
			FILE* f = fopen(path, "rb");
			if (f)
			{
				fData = bitmapUtil::loadJPG(f, fWidth, fHeight);
				if (fData)
				{
					fFormat = kRGB;
				}
				else
				{
					Rtt_LogException("Failed to load %s\n", path);
				}
				fclose(f);
			}
		}
		else if (Rtt_FileExists(path))
		{
			Rtt_LogException("WARNING: %s is not a PNG, JPEG or BMP image\n", path);
		}

		if (fData && fFormat == kRGBA)
		{
			U8* dst = fData;
			for (int y = 0; y < fHeight; y++)
			{
				for (int x = 0; x < fWidth; x++)
				{
					// premultiple alpha
					if (dst[3] < 255)
					{
						dst[0] = (dst[0] * dst[3]) >> 8;
						dst[1] = (dst[1] * dst[3]) >> 8;
						dst[2] = (dst[2] * dst[3]) >> 8;
					}
					dst += 4;
				}
			}
		}

		return fData != NULL;
	}

	static bool SaveBMP(const char *path, U8 *bits, S32 width, S32 height, PlatformBitmap::Format format)
	{
		const int bytesPerPixel = (int)PlatformBitmap::BytesPerPixel(format);

		if (bytesPerPixel != 3 && bytesPerPixel != 4)
		{
			return false;
		}

		int alphaIndex = -1;
		int redIndex = 0;
		int greenIndex = 0;
		int blueIndex = 0;
		PlatformBitmap::GetColorByteIndexesFor(format, &alphaIndex, &redIndex, &greenIndex, &blueIndex);

		// The pixels are already blended onto the background, so the file gets no alpha channel.
		SDL_Surface *surface = SDL_CreateRGBSurfaceFrom(bits, width, height, 8 * bytesPerPixel, width * bytesPerPixel,
			0xFFu << (8 * redIndex), 0xFFu << (8 * greenIndex), 0xFFu << (8 * blueIndex), 0);

		const bool isSaved = surface && SDL_SaveBMP(surface, path) == 0;
		SDL_FreeSurface(surface);
		return isSaved;
	}

	bool LinuxBaseBitmap::SaveBitmap(Rtt_Allocator *context, PlatformBitmap *bitmap, const char *filePath)
	{
		// Validate.
		if ((NULL == bitmap) || (NULL == filePath))
			return false;

		S32 w = bitmap->Width();
		S32 h = bitmap->Height();
		if (w <= 0 || h <= 0)
			return false;

		// Fetch the given bitmap's bits.
		U8* bits = (U8*)(bitmap->GetBits(context));
		if (bits == NULL)
			return false;

		Format fmt = bitmap->GetFormat();
		bool rc = false;

		// GDI+ on Windows chooses the format by these endings and uses JPEG for all others.
		if (Rtt_StringEndsWithNoCase(filePath, ".png"))
		{
			rc = bitmapUtil::savePNG(filePath, bits, w, h, fmt);
		}
		else if (Rtt_StringEndsWithNoCase(filePath, ".bmp"))
		{
			rc = SaveBMP(filePath, bits, w, h, fmt);
		}
		else
		{
			if (Rtt_StringEndsWithNoCase(filePath, ".gif") || Rtt_StringEndsWithNoCase(filePath, ".tif") || Rtt_StringEndsWithNoCase(filePath, ".tiff"))
			{
				Rtt_LogException("WARNING: %s is saved as a JPEG image, because GIF and TIFF images cannot be written on Linux\n", filePath);
			}

			rc = bitmapUtil::saveJPG(filePath, bits, w, h, fmt, 75); // jpegQuality);
		}

		if (!rc)
		{
			Rtt_LogException("ERROR: Failed to save an image to %s\n", filePath);
		}

		return rc;
	}

	// FileBitmap
	LinuxFileBitmap::LinuxFileBitmap(Rtt_Allocator &context, const char *path)
		: Super(), fPath(&context, path)
	{
		LoadFileBitmap(context, path);
	}

	LinuxFileBitmap::~LinuxFileBitmap()
	{
	}

	// MaskFileBitmap
	LinuxMaskFileBitmap::LinuxMaskFileBitmap(Rtt_Allocator &context, const char *filePath)
		: Super(), fPath(&context, filePath)
	{
		if (LoadFileBitmap(context, filePath))
		{
			Rtt_ASSERT(fFormat == kRGBA || fFormat == kRGB);

			// convert to grayscale
			int size = fHeight * fWidth;
			U8 *newData = (U8 *)Rtt_MALLOC(&context, size);
			U8 *src = fData;
			U8 *dst = newData;

			for (int y = 0; y < fHeight; y++)
			{
				for (int x = 0; x < fWidth; x++)
				{
					*dst++ = (U8)(0.30f * src[0] + 0.59f * src[1] + 0.11f * src[2]);
					src += (fFormat == kRGBA) ? 4 : 3;
				}
			}

			free(fData);
			fData = newData;
			fFormat = kMask;
		}
	}

	LinuxMaskFileBitmap::~LinuxMaskFileBitmap()
	{
	}

	// TextBitmap
	LinuxTextBitmap::LinuxTextBitmap(Rtt_Allocator &context, const char str[], const Rtt::PlatformFont &inFont, int width, int height, const char alignment[], Real &baselineOffset)
		: Super(), fWrapWidth(width), fAlignment(&context, alignment)
	{
		glyph_freetype_provider *gp = getGlyphProvider();

		if (gp == NULL)
		{
			return;
		}

		bool is_bold = ((const LinuxFont&)inFont).IsBold();
		const char *fontFile = inFont.Name();
		int fontSize = inFont.Size();
		
		if (width > 0 && width < 4)
		{
			width = 4;
		}
		
		smart_ptr<alpha> im = gp->render_string(str, alignment, fontFile, is_bold, fontSize, width, height, &baselineOffset);

		if (im == NULL)
		{
			return;
		}

		fWidth = im->m_width;
		fHeight = im->m_height;
		const U8 *image = im->m_data;

		if (fWidth & 0x3)
		{
			fWidth = (fWidth + 3) & -4;
		}

		fData = (U8 *)Rtt_MALLOC(&context, fHeight * fWidth * 4);
		memset(fData, 0, fHeight * fWidth * 4);

		int pitch = fWidth * 4; // rgba
		int bpp = 4;

		for (int y = 0; y < fHeight; y++)
		{
			for (int x = 0; x < fWidth; x++)
			{
				const U8 *src = image + y * im->m_pitch + x * im->m_bpp;
				U8 *dst = fData + y * pitch + x * bpp;
				dst[0] = src[0];
				dst[1] = src[0];
				dst[2] = src[0];
				dst[3] = src[0];
			}
		}

		fFormat = kRGBA;
	}

	LinuxTextBitmap::~LinuxTextBitmap()
	{
	}

	PlatformBitmap::Format LinuxTextBitmap::GetFormat() const
	{
		return PlatformBitmap::kRGBA;
	}

	U8 LinuxTextBitmap::GetByteAlignment() const
	{
		return 1;
	}
}; // namespace Rtt
