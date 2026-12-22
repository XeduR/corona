//////////////////////////////////////////////////////////////////////////////
//
// This file is part of the Corona game engine.
// For overview and more information on licensing please refer to README.md
// Home page: https://github.com/coronalabs/corona
// Contact: support@coronalabs.com
//
//////////////////////////////////////////////////////////////////////////////

#pragma once

#include <stdint.h>
#include <vector>

namespace Rtt
{
	/// A picture of a page in memory that the app shares. The app gets a new state only after it has read the last one.
	class WebViewPicture
	{
	public:
		struct Area
		{
			int left;
			int top;
			int right;
			int bottom;

			bool IsEmpty() const { return left >= right || top >= bottom; }
			void Unite(const Area& area);
		};

		WebViewPicture();
		~WebViewPicture();

		WebViewPicture(const WebViewPicture&) = delete;
		WebViewPicture& operator=(const WebViewPicture&) = delete;

		/// Takes over a changed part of a picture with four bytes per pixel.
		void Update(const void* pixels, int width, int height, const Area& changedPart);

		/// Copies the changes into the shared memory. Returns false when there are none or the app still reads the last ones.
		/// After a change of the size, outFile is the shared memory file that the app has to use from now on, and -1 otherwise.
		bool Publish(Area& outChangedPart, int& outFile);
		void OnRead() { fIsBeingRead = false; }

		int GetWidth() const { return fWidth; }
		int GetHeight() const { return fHeight; }

	private:
		bool MakeFile();
		void CloseFile();

		int fWidth;
		int fHeight;
		std::vector<uint32_t> fPixels;
		Area fChangedPart;
		bool fIsBeingRead;

		int fFile;
		uint32_t* fSharedPixels;
		int fSharedWidth;
		int fSharedHeight;
	};
}; // namespace Rtt
