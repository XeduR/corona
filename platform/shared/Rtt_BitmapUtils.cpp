//////////////////////////////////////////////////////////////////////////////
//
// This file is part of the Corona game engine.
// For overview and more information on licensing please refer to README.md 
// Home page: https://github.com/coronalabs/corona
// Contact: support@coronalabs.com
//
//////////////////////////////////////////////////////////////////////////////

#include "Core/Rtt_Types.h"
#include "Rtt_BitmapUtils.h"
#include "Rtt_Math.h"
#include <png.h>
#include <jpeglib.h>
#include <climits>
#include <cstring>		// for memcpy
#include <memory>
#include <SDL.h>

namespace bitmapUtil
{

	struct JpegErrorMgr
	{
		struct jpeg_error_mgr pub;	// "public" fields
		jmp_buf setjmp_buffer;	// for return to caller
	};
	typedef struct JpegErrorMgr* jpegErrorMgr;

	// Replace libpng's default error handler, which crashes on emscripten, with a clean longjmp.
	void pngErrorHandler(png_structp png_ptr, png_const_charp)
	{
		longjmp(png_jmpbuf(png_ptr), 1);
	}

	void jpgErrorHandler(j_common_ptr cinfo)
	{
		char jpegLastErrorMsg[JMSG_LENGTH_MAX];

		// Create the message 
		(*(cinfo->err->format_message)) (cinfo, jpegLastErrorMsg);

		Rtt_LogException("*** libjpeg: %s\n", jpegLastErrorMsg);

		// cinfo->err really points to a jpegErroMgr struct, so coerce pointer 
		jpegErrorMgr myerr = (jpegErrorMgr)cinfo->err;

		// Return control to the setjmp point 
		longjmp(myerr->setjmp_buffer, 1);
	}

	// The engine counts the bytes of a picture with 4 bytes per pixel in an int, which also fits the 32-bit size_t of HTML5.
	static bool isSupportedSize(int64_t w, int64_t h)
	{
		if (w > 0 && h > 0 && w <= INT_MAX / 4 / h)
		{
			return true;
		}

		Rtt_LogException("ERROR: Images of %lld x %lld pixels are not supported\n", (long long)w, (long long)h);
		return false;
	}

	// Returns NULL when the size is not supported or the memory is missing.
	static uint8_t* allocatePixels(int64_t w, int64_t h, int bytesPerPixel)
	{
		return isSupportedSize(w, h) ? (uint8_t*)malloc((size_t)w * (size_t)h * bytesPerPixel) : NULL;
	}

	static uint8_t multiplyColors(int a, int b)
	{
		return (uint8_t)((a * b + 127) / 255);
	}

	// libjpeg has no conversion from CMYK to RGB. Files with an Adobe marker hold inverted values, where 0 is full ink.
	static void convertCMYKToRGB(const uint8_t* cmyk, uint8_t* rgb, int pixelCount, bool isInverted)
	{
		const int mask = isInverted ? 0 : 255;
		for (int i = 0; i < pixelCount; i++)
		{
			const int key = cmyk[3] ^ mask;
			rgb[0] = multiplyColors(cmyk[0] ^ mask, key);
			rgb[1] = multiplyColors(cmyk[1] ^ mask, key);
			rgb[2] = multiplyColors(cmyk[2] ^ mask, key);

			cmyk += 4;
			rgb += 3;
		}
	}

	// Returns 3 bytes per pixel for every kind of file.
	uint8_t* loadJPG(FILE* infile, int& w, int& h)
	{
		struct jpeg_decompress_struct cinfo;
		struct JpegErrorMgr jerr;
		uint8_t* volatile im = NULL;	// longjmp leaves other changed locals undefined

		cinfo.err = jpeg_std_error(&jerr.pub);
		jerr.pub.error_exit = jpgErrorHandler;

		if (setjmp(jerr.setjmp_buffer))
		{
			jpeg_destroy_decompress(&cinfo);
			free(im);
			return NULL;
		}

		jpeg_create_decompress(&cinfo);
		jpeg_stdio_src(&cinfo, infile);

		jpeg_read_header(&cinfo, TRUE);

		const bool isCMYK = cinfo.jpeg_color_space == JCS_CMYK || cinfo.jpeg_color_space == JCS_YCCK;
		cinfo.out_color_space = isCMYK ? JCS_CMYK : JCS_RGB;

		im = allocatePixels(cinfo.image_width, cinfo.image_height, 3);
		if (im == NULL)
		{
			jpeg_destroy_decompress(&cinfo);
			return NULL;
		}

		jpeg_start_decompress(&cinfo);

		int row_stride = cinfo.output_width * cinfo.output_components;
		JSAMPARRAY buffer = (*cinfo.mem->alloc_sarray)	((j_common_ptr)&cinfo, JPOOL_IMAGE, row_stride, 1);
		const size_t rowSize = (size_t)cinfo.output_width * 3;
		uint8_t* p = im;
		w = cinfo.output_width;
		h = cinfo.output_height;
		while (cinfo.output_scanline < cinfo.output_height)
		{
			jpeg_read_scanlines(&cinfo, buffer, 1);
			if (isCMYK)
			{
				convertCMYKToRGB(buffer[0], p, cinfo.output_width, cinfo.saw_Adobe_marker);
			}
			else
			{
				memcpy(p, buffer[0], rowSize);
			}
			p += rowSize;
		}

		jpeg_finish_decompress(&cinfo);
		jpeg_destroy_decompress(&cinfo);
		return im;
	}

	// get pixel value from SDL surface
	Uint32 getSurfacePixel(SDL_Surface* surface, int x, int y)
	{
		int bpp = surface->format->BytesPerPixel;

		// Here p is the address to the pixel we want to retrieve
		Uint8* p = (Uint8*)surface->pixels + y * surface->pitch + x * bpp;
		switch (bpp)
		{
		case 1:
			return *p;
		case 2:
			return *(Uint16*)p;
		case 3:
			if (SDL_BYTEORDER == SDL_BIG_ENDIAN)
				return p[0] << 16 | p[1] << 8 | p[2];
			else
				return p[0] | p[1] << 8 | p[2] << 16;
		case 4:
			return (SDL_BYTEORDER == SDL_BIG_ENDIAN) ? p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3] : p[0] | p[1] << 8 | p[2] << 16 | p[3] << 24;
		default:
			return 0;       // shouldn't happen, but avoids warnings
		}
	}

	bool	saveJPG(const char* filename, uint8_t* data, int width, int height, Rtt::PlatformBitmap::Format format, float jpegQuality)
	{
		FILE* outfile = fopen(filename, "wb");
		if (!outfile)
			return false;

		struct jpeg_compress_struct cinfo;
		struct JpegErrorMgr jerr;
		JSAMPROW row_pointer[1];        // pointer to JSAMPLE row[s] 
		int     row_stride;          // physical row width in image buffer 

		cinfo.err = jpeg_std_error(&jerr.pub);
		jerr.pub.error_exit = jpgErrorHandler;

		if (setjmp(jerr.setjmp_buffer))
		{
			jpeg_destroy_compress(&cinfo);
			return false;
		}

		// Now we can initialize the JPEG compression object
		jpeg_create_compress(&cinfo);
		jpeg_stdio_dest(&cinfo, outfile);
		cinfo.image_width = width;
		cinfo.image_height = height;
		jpeg_set_quality(&cinfo, Rtt::Clamp((int)(jpegQuality * 100), 1, 100), TRUE);

		row_stride = width * 3; // JSAMPLEs per row in image_buffer 
		cinfo.input_components = 3;       // # of color components per pixel 
		cinfo.in_color_space = JCS_RGB;       // colorspace of input image 

		jpeg_set_defaults(&cinfo);
		jpeg_start_compress(&cinfo, TRUE);

		std::unique_ptr<uint8_t, void (*)(void*)> rgb(nullptr, free);
		switch (format)
		{
		case Rtt::PlatformBitmap::Format::kRGB:
			break;

		case Rtt::PlatformBitmap::Format::kRGBA:
		{
			// convert to RGB
			rgb.reset((uint8_t*)malloc(width * height * 3));
			uint8_t* src = data;
			uint8_t* dst = rgb.get();
			for (int i = 0; i < width * height; i++)
			{
				*dst++ = *src++;
				*dst++ = *src++;
				*dst++ = *src++;
				src++;
			}
			data = rgb.get();
			break;
		}
		case Rtt::PlatformBitmap::Format::kABGR:
		case Rtt::PlatformBitmap::Format::kARGB:
			Rtt_ASSERT(0); //todo
			break;

		case Rtt::PlatformBitmap::Format::kBGRA:
		{
			// convert to RGB
			rgb.reset((uint8_t*)malloc(width * height * 3));
			int alphaIndex, redIndex, greenIndex, blueIndex;
			Rtt::PlatformBitmap::GetColorByteIndexesFor(format, &alphaIndex, &redIndex, &greenIndex, &blueIndex);
			uint8_t* src = data;
			uint8_t* dst = rgb.get();
			for (int i = 0; i < width * height; i++)
			{
				*dst++ = src[redIndex];
				*dst++ = src[greenIndex];
				*dst++ = src[blueIndex];
				src += 4;
			}
			data = rgb.get();
			break;
		}
		}

		while (cinfo.next_scanline < cinfo.image_height)
		{
			row_pointer[0] = &data[cinfo.next_scanline * row_stride];
			jpeg_write_scanlines(&cinfo, row_pointer, 1);
		}

		jpeg_finish_compress(&cinfo);
		fclose(outfile);
		jpeg_destroy_compress(&cinfo);
		return true;
	}

	//
	// bmp
	//

	// SDL allocates and clears a surface of the size in the header before it finds that the file is too short for it.
	static bool hasSupportedBMPSize(const char* path)
	{
		uint8_t header[26] = { 0 };
		FILE* f = fopen(path, "rb");
		if (f == NULL)
		{
			return false;
		}

		const bool isComplete = fread(header, 1, sizeof(header), f) == sizeof(header);
		fclose(f);
		if (!isComplete)
		{
			return false;
		}

		if (header[14] == 12)
		{
			// The header of OS/2 has 16-bit sizes.
			return isSupportedSize(header[18] | header[19] << 8, header[20] | header[21] << 8);
		}

		int32_t size[2];
		memcpy(size, header + 18, sizeof(size));

		// A negative height stands for rows from top to bottom.
		return isSupportedSize(size[0], size[1] < 0 ? -(int64_t)size[1] : size[1]);
	}

	uint8_t* loadBMP(const char* path, int& w, int& h, Rtt::PlatformBitmap::Format& format)
	{
		SDL_Surface* img = hasSupportedBMPSize(path) ? SDL_LoadBMP(path) : NULL;
		if (img)
		{
			uint8_t* im = allocatePixels(img->w, img->h, 4);
			if (im == NULL)
			{
				SDL_FreeSurface(img);
				return NULL;
			}

			w = img->w;
			h = img->h;

			uint8_t* dst = im;
			SDL_LockSurface(img);
			for (int y = 0; y < img->h; y++)
			{
				for (int x = 0; x < img->w; x++)
				{
					Uint32 pixel = getSurfacePixel(img, x, y);
					SDL_GetRGBA(pixel, img->format, dst, dst + 1, dst + 2, dst + 3);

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
			SDL_UnlockSurface(img);
			SDL_FreeSurface(img);

			format = Rtt::PlatformBitmap::Format::kRGBA;
			return im;
		}

		return NULL;
	}

	//
	// png
	//

	uint8_t* loadPNG(FILE* fp, int& w, int& h)
	{
		png_structp png = png_create_read_struct(PNG_LIBPNG_VER_STRING, NULL, pngErrorHandler, NULL);
		if (png == NULL)
		{
			return NULL;
		}

		png_infop info = png_create_info_struct(png);
		if (info == NULL)
		{
			png_destroy_read_struct(&png, NULL, NULL);
			return NULL;
		}

		uint8_t* volatile im = NULL;	// longjmp leaves other changed locals undefined
		png_bytep* volatile row_pointers = NULL;

		if (setjmp(png_jmpbuf(png)))
		{
			png_destroy_read_struct(&png, &info, NULL);
			free(row_pointers);
			free(im);
			return NULL;
		}

		png_init_io(png, fp);
		png_read_info(png, info);

		w = png_get_image_width(png, info);
		h = png_get_image_height(png, info);
		int color_type = png_get_color_type(png, info);
		int bit_depth = png_get_bit_depth(png, info);

		if (bit_depth == 16)
			png_set_strip_16(png);

		if (color_type == PNG_COLOR_TYPE_PALETTE)
			png_set_palette_to_rgb(png);

		// PNG_COLOR_TYPE_GRAY_ALPHA is always 8 or 16bit depth.
		if (color_type == PNG_COLOR_TYPE_GRAY && bit_depth < 8)
			png_set_expand_gray_1_2_4_to_8(png);

		if (png_get_valid(png, info, PNG_INFO_tRNS))
			png_set_tRNS_to_alpha(png);

		// These color_type don't have an alpha channel then fill it with 0xff.
		if (color_type == PNG_COLOR_TYPE_RGB || color_type == PNG_COLOR_TYPE_GRAY || color_type == PNG_COLOR_TYPE_PALETTE)
			png_set_filler(png, 0xFF, PNG_FILLER_AFTER);

		if (color_type == PNG_COLOR_TYPE_GRAY || color_type == PNG_COLOR_TYPE_GRAY_ALPHA)
			png_set_gray_to_rgb(png);

		png_read_update_info(png, info);

		const size_t pitch = png_get_rowbytes(png, info);
		im = allocatePixels(w, h, 4);
		row_pointers = im ? (png_bytep*)malloc(sizeof(png_bytep) * h) : NULL;
		if (row_pointers == NULL || pitch != (size_t)w * 4)
		{
			png_error(png, "no memory for the pixels");
		}

		for (int y = 0; y < h; y++)
		{
			row_pointers[y] = im + pitch * y;
		}
		png_read_image(png, row_pointers);

		free(row_pointers);
		png_destroy_read_struct(&png, &info, NULL);

		return im;
	}

	struct png_buffer_t
	{
		char* buffer;
		size_t size;
	};

	void pngWriteFunc(png_structp png_ptr, png_bytep data, png_size_t length)
	{
		// with libpng15 next line causes pointer deference error; use libpng12 
		struct png_buffer_t* p = (struct png_buffer_t*)png_get_io_ptr(png_ptr); // was png_ptr->io_ptr

		size_t nsize = p->size + length;
		p->buffer = (char*)(p->buffer ? realloc(p->buffer, nsize) : malloc(nsize));
		if (p->buffer)
		{
			memcpy(p->buffer + p->size, data, length);
			p->size += length;
			return;
		}
		Rtt_LogException("png writer: no memory\n");
	}

	bool	savePNG(const char* filename, uint8_t* data, int width, int height, Rtt::PlatformBitmap::Format format)
		// Writes a 24 or 32-bit color image in .png format, to the
		// given output stream.  Data should be in [RGB or RGBA...] byte order.
	{
		int bpp = Rtt::PlatformBitmap::BytesPerPixel(format);
		if (bpp != 3 && bpp != 4)
		{
			Rtt_LogException("png writer: bpp must be 3 or 4\n");
			return false;
		}

		png_structp	png_ptr;
		png_infop	info_ptr;

		png_ptr = png_create_write_struct(PNG_LIBPNG_VER_STRING, NULL, NULL, NULL);
		if (png_ptr == NULL)
		{
			Rtt_LogException("png writer: png_create_write_struct failed\n");
			return false;
		}

		info_ptr = png_create_info_struct(png_ptr);
		if (info_ptr == NULL)
		{
			png_destroy_write_struct(&png_ptr, NULL);
			Rtt_LogException("png writer: png_create_info_struct failed\n");
			return false;
		}

		png_buffer_t png_buffer = {};
		png_set_write_fn(png_ptr, &png_buffer, pngWriteFunc, NULL);

		png_set_IHDR(png_ptr, info_ptr, width, height, 8, bpp == 3 ? PNG_COLOR_TYPE_RGB : PNG_COLOR_TYPE_RGB_ALPHA, PNG_INTERLACE_NONE, PNG_COMPRESSION_TYPE_DEFAULT, PNG_FILTER_TYPE_DEFAULT);
		png_write_info(png_ptr, info_ptr);

		bool free_data = false;
		if (format == Rtt::PlatformBitmap::Format::kBGRA)
		{
			// BGRA ==> RGBA
			int alphaIndex, redIndex, greenIndex, blueIndex;
			Rtt::PlatformBitmap::GetColorByteIndexesFor(format, &alphaIndex, &redIndex, &greenIndex, &blueIndex);
			U8* rgba = (U8*)malloc(width * height * 4);
			U8* src = data;
			U8* dst = rgba;
			for (int i = 0; i < width * height; i++)
			{
				dst[0] = src[redIndex];
				dst[1] = src[greenIndex];
				dst[2] = src[blueIndex];
				dst[3] = src[alphaIndex];
				dst += 4;
				src += 4;
			}
			data = rgba;
			free_data = true;
		}

		for (int y = 0; y < height; y++)
		{
			png_write_row(png_ptr, data + (width * bpp) * y);
		}

		png_write_end(png_ptr, info_ptr);
		png_destroy_write_struct(&png_ptr, &info_ptr);

		if (free_data)
		{
			free(data);
		}

		size_t bytes = 0;
		FILE* out = fopen(filename, "wb");
		if (out)
		{
			bytes = fwrite(png_buffer.buffer, 1, png_buffer.size, out);
			fclose(out);
		}
		else
		{
			Rtt_LogException("png writer: failed to create %s\n", filename);
		}

		free(png_buffer.buffer);
		return bytes == png_buffer.size;
	}
}

