//////////////////////////////////////////////////////////////////////////////
//
// This file is part of the Corona game engine.
// For overview and more information on licensing please refer to README.md
// Home page: https://github.com/coronalabs/corona
// Contact: support@coronalabs.com
//
//////////////////////////////////////////////////////////////////////////////

#pragma once

#include <deque>
#include <stdint.h>
#include <string>
#include <vector>

namespace Rtt
{
	// The app, and not only the browser program Solar2DWebView, is compiled with this file. It uses the standard library only.

	/// What the app tells the browser program. Every message but kStart, kSuspend and kPing starts with the number of a page.
	enum class WebCommand : uint32_t
	{
		/// Folder of the cookies and the cache, accepted languages such as "fi-FI,fi,en"
		kStart,

		/// Whether the app is suspended
		kSuspend,

		/// The URL, the bounds and whether the page is visible
		kOpen,
		kClose,
		kNavigate,
		kStop,
		kReload,
		kGoBack,
		kGoForward,
		kDeleteCookies,

		/// Bounds in the window: x, y, width, height, width of the window, height of the window
		kSetBounds,
		kSetVisible,
		kSetFocus,

		/// x, y, WebModifiers, whether the pointer left the page
		kMouseMove,

		/// x, y, WebModifiers, WebMouseButton, whether it is released, number of clicks
		kMouseButton,

		/// x, y, WebModifiers, horizontal and vertical distance in pixels
		kMouseWheel,

		/// WebKeyEvent, Windows key code, X11 key code, WebModifiers, UTF-16 character
		kKey,
		kEnterText,

		/// The text that an input method shows before it is entered
		kSetComposition,
		kCloseDropDown,

		/// The WebPicture that the app has read
		kPictureRead,

		/// Number of the dialog, whether it was confirmed, the entered text
		kDialogResult,

		/// Number of the dialog, the paths
		kFilesResult,

		/// Number of the menu, the chosen command or -1
		kMenuResult,

		/// Asks for a WebEvent::kPong
		kPing
	};

	/// What the browser program tells the app. Every message but kLog and kPong starts with the number of a page.
	enum class WebEvent : uint32_t
	{
		/// A line for the log of the app
		kLog,

		/// The URL
		kNavigating,
		kNavigated,

		/// The URL, the error code and the error message
		kNavigationFailed,

		/// Whether the page can go back and forward
		kHistory,

		/// WebPicture, width, height, then x, y, width and height of the changed part, and whether a new shared memory file comes with the message
		kPicture,

		/// Whether the drop-down list is open, and its x, y, width and height in the page
		kDropDown,

		/// The SDL_SystemCursor
		kCursor,

		/// The tab key went past the last element of the page, or past the first one
		kFocusLeft,

		/// Number of the dialog, WebDialog, the message, the text to begin with
		kDialog,

		/// Number of the dialog, whether several files can be chosen, whether a folder is chosen, the file name extensions
		kFileDialog,

		/// The page no longer waits for its dialogs
		kDialogsClosed,

		/// Number of the menu, number of entries, then for each its command, label and whether it is enabled. An empty label is a separator.
		kMenu,

		/// The answer to a WebCommand::kPing
		kPong,

		/// The page has closed its window. It opens again with the next WebCommand::kNavigate.
		kClosed
	};

	enum class WebPicture : uint32_t
	{
		kPage,
		kDropDown,
		kCount
	};

	enum class WebDialog : uint32_t
	{
		kAlert,
		kConfirm,
		kPrompt,
		kLeavePage
	};

	enum class WebMouseButton : uint32_t
	{
		kLeft,
		kMiddle,
		kRight
	};

	enum class WebKeyEvent : uint32_t
	{
		kDown,
		kUp,
		kCharacter
	};

	/// The same values as cef_event_flags_t
	namespace WebModifiers
	{
		enum : uint32_t
		{
			kCapsLock = 1 << 0,
			kShift = 1 << 1,
			kCtrl = 1 << 2,
			kAlt = 1 << 3,
			kLeftButton = 1 << 4,
			kMiddleButton = 1 << 5,
			kRightButton = 1 << 6,
			kNumLock = 1 << 8,
			kKeyPad = 1 << 9,
			kAltGr = 1 << 12,
			kRepeat = 1 << 13
		};
	}

	/// Codes of Windows Internet Explorer, which "urlRequest" events carry
	namespace WebError
	{
		enum : int32_t
		{
			kInvalidURL = (int32_t)0x800C0002,
			kNoSession = (int32_t)0x800C0003,
			kCannotConnect = (int32_t)0x800C0004,
			kResourceNotFound = (int32_t)0x800C0005,
			kObjectNotFound = (int32_t)0x800C0006,
			kDataNotAvailable = (int32_t)0x800C0007,
			kDownloadFailure = (int32_t)0x800C0008,
			kConnectionTimeout = (int32_t)0x800C000B,
			kUnknownProtocol = (int32_t)0x800C000D,
			kSecurityProblem = (int32_t)0x800C000E,
			kCannotInstantiateObject = (int32_t)0x800C0010,
			kRedirectFailed = (int32_t)0x800C0014,
			kInvalidCertificate = (int32_t)0x800C0019
		};
	}

	/// A message between the app and the browser program: a type and a list of values, which are read in the order they were written
	class WebMessage
	{
	public:
		WebMessage() : fType(0), fPosition(0), fIsValid(true) {}
		explicit WebMessage(WebCommand type) : fType((uint32_t)type), fPosition(0), fIsValid(true) {}
		explicit WebMessage(WebEvent type) : fType((uint32_t)type), fPosition(0), fIsValid(true) {}

		WebCommand GetCommand() const { return (WebCommand)fType; }
		WebEvent GetEvent() const { return (WebEvent)fType; }

		WebMessage& Add(int32_t value);
		WebMessage& Add(uint32_t value) { return Add((int32_t)value); }
		WebMessage& Add(bool value) { return Add((int32_t)value); }
		WebMessage& Add(const std::string& value);
		WebMessage& Add(const char* value) { return Add(std::string(value)); }

		/// Values past the end of a message are 0 or empty.
		int32_t ReadInt();
		bool ReadBool() { return ReadInt() != 0; }
		std::string ReadString();

		/// False if more was read than the message holds
		bool IsValid() const { return fIsValid; }

	private:
		friend class WebChannel;

		uint32_t fType;
		std::string fData;
		size_t fPosition;
		bool fIsValid;
	};

	/// One end of the socket pair between the app and the browser program
	class WebChannel
	{
	public:
		/// Takes over the socket. Without isBlocking, messages the socket has no room for wait until the next Flush().
		/// The channel closes when too many of them wait.
		WebChannel(int socket, bool isBlocking);
		~WebChannel();

		WebChannel(const WebChannel&) = delete;
		WebChannel& operator=(const WebChannel&) = delete;

		/// Sends a message, and with it a copy of a file descriptor unless it is -1.
		void Send(const WebMessage& message, int file = -1);
		void Flush();

		/// Returns false when there is no message, for a blocking channel only after the other end is gone.
		bool Receive(WebMessage& outMessage);

		/// Takes the oldest file descriptor that came with a message, or returns -1. The caller closes it.
		int TakeFile();

		/// Whether the other end is gone and every message it sent has been received, or it has stopped reading
		bool IsClosed() const { return fIsClosed; }

	private:
		struct OutgoingFile
		{
			size_t position;
			int file;
		};

		bool Parse(WebMessage& outMessage);

		int fSocket;
		bool fIsBlocking;
		bool fIsClosed;
		std::string fIncoming;
		size_t fIncomingPosition;
		std::string fOutgoing;
		std::deque<OutgoingFile> fOutgoingFiles;
		std::deque<int> fIncomingFiles;
	};
}; // namespace Rtt
