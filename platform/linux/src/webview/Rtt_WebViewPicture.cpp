//////////////////////////////////////////////////////////////////////////////
//
// This file is part of the Corona game engine.
// For overview and more information on licensing please refer to README.md
// Home page: https://github.com/coronalabs/corona
// Contact: support@coronalabs.com
//
//////////////////////////////////////////////////////////////////////////////

#include "Rtt_WebViewPicture.h"
#include <algorithm>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

using namespace std;

namespace Rtt
{
	void WebViewPicture::Area::Unite(const Area& area)
	{
		if (IsEmpty())
		{
			*this = area;
		}
		else if (!area.IsEmpty())
		{
			left = min(left, area.left);
			top = min(top, area.top);
			right = max(right, area.right);
			bottom = max(bottom, area.bottom);
		}
	}

	static void CopyPart(uint32_t* target, const uint32_t* source, int width, const WebViewPicture::Area& part)
	{
		for (int y = part.top; y < part.bottom; y++)
		{
			const size_t offset = (size_t)y * width + part.left;
			memcpy(target + offset, source + offset, (part.right - part.left) * sizeof(uint32_t));
		}
	}

	WebViewPicture::WebViewPicture()
		: fWidth(0)
		, fHeight(0)
		, fChangedPart()
		, fIsBeingRead(false)
		, fFile(-1)
		, fSharedPixels(NULL)
		, fSharedWidth(0)
		, fSharedHeight(0)
	{
	}

	WebViewPicture::~WebViewPicture()
	{
		CloseFile();
	}

	void WebViewPicture::Update(const void* pixels, int width, int height, const Area& changedPart)
	{
		const Area whole = { 0, 0, width, height };
		Area part = { max(changedPart.left, 0), max(changedPart.top, 0), min(changedPart.right, width), min(changedPart.bottom, height) };

		if (width != fWidth || height != fHeight)
		{
			fWidth = width;
			fHeight = height;
			fPixels.resize((size_t)width * height);
			fChangedPart = whole;
			part = whole;
		}

		if (!part.IsEmpty())
		{
			CopyPart(fPixels.data(), (const uint32_t*)pixels, width, part);
			fChangedPart.Unite(part);
		}
	}

	bool WebViewPicture::Publish(Area& outChangedPart, int& outFile)
	{
		outFile = -1;

		if (fIsBeingRead || fChangedPart.IsEmpty())
		{
			return false;
		}

		if (fWidth != fSharedWidth || fHeight != fSharedHeight)
		{
			if (!MakeFile())
			{
				return false;
			}

			outFile = fFile;
			fChangedPart = { 0, 0, fWidth, fHeight };
		}

		CopyPart(fSharedPixels, fPixels.data(), fWidth, fChangedPart);
		outChangedPart = fChangedPart;
		fChangedPart = {};
		fIsBeingRead = true;
		return true;
	}

	bool WebViewPicture::MakeFile()
	{
		CloseFile();

		const size_t size = fPixels.size() * sizeof(uint32_t);
		fFile = memfd_create("Solar2DWebView", MFD_CLOEXEC | MFD_ALLOW_SEALING);

		// The app would crash if the file became smaller while it reads, so it only accepts one that cannot.
		if (fFile < 0 || ftruncate(fFile, size) != 0 || fcntl(fFile, F_ADD_SEALS, F_SEAL_SHRINK | F_SEAL_GROW | F_SEAL_SEAL) != 0)
		{
			fprintf(stderr, "ERROR: A web view has no memory for its picture. %s\n", strerror(errno));
			CloseFile();
			return false;
		}

		void* pixels = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_SHARED, fFile, 0);

		if (pixels == MAP_FAILED)
		{
			fprintf(stderr, "ERROR: A web view has no memory for its picture. %s\n", strerror(errno));
			CloseFile();
			return false;
		}

		fSharedPixels = (uint32_t*)pixels;
		fSharedWidth = fWidth;
		fSharedHeight = fHeight;
		return true;
	}

	void WebViewPicture::CloseFile()
	{
		if (fSharedPixels)
		{
			munmap(fSharedPixels, (size_t)fSharedWidth * fSharedHeight * sizeof(uint32_t));
			fSharedPixels = NULL;
		}

		if (fFile >= 0)
		{
			close(fFile);
			fFile = -1;
		}

		fSharedWidth = 0;
		fSharedHeight = 0;
	}
}; // namespace Rtt
