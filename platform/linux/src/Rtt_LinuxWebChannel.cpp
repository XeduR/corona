//////////////////////////////////////////////////////////////////////////////
//
// This file is part of the Corona game engine.
// For overview and more information on licensing please refer to README.md
// Home page: https://github.com/coronalabs/corona
// Contact: support@coronalabs.com
//
//////////////////////////////////////////////////////////////////////////////

#include "Rtt_LinuxWebChannel.h"
#include <algorithm>
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

using namespace std;

namespace Rtt
{
	struct MessageHeader
	{
		uint32_t type;
		uint32_t size;
	};

	static const size_t kMaxMessageSize = 256 * 1024 * 1024;
	static const size_t kReadSize = 64 * 1024;
	static const int kMaxFilesPerRead = 16;

	// Room for the largest message, so only an end that no longer reads gets this far behind
	static const size_t kMaxBacklog = kMaxMessageSize;

	//
	// WebMessage
	//

	WebMessage& WebMessage::Add(int32_t value)
	{
		fData.append((const char*)&value, sizeof(value));
		return *this;
	}

	WebMessage& WebMessage::Add(const string& value)
	{
		Add((int32_t)value.size());
		fData.append(value);
		return *this;
	}

	int32_t WebMessage::ReadInt()
	{
		int32_t value = 0;

		if (fData.size() - fPosition < sizeof(value))
		{
			fIsValid = false;
			return 0;
		}

		memcpy(&value, fData.data() + fPosition, sizeof(value));
		fPosition += sizeof(value);
		return value;
	}

	string WebMessage::ReadString()
	{
		const int32_t size = ReadInt();

		if (size < 0 || (size_t)size > fData.size() - fPosition)
		{
			fIsValid = false;
			return "";
		}

		const string value = fData.substr(fPosition, size);
		fPosition += size;
		return value;
	}

	//
	// WebChannel
	//

	WebChannel::WebChannel(int socket, bool isBlocking)
		: fSocket(socket)
		, fIsBlocking(isBlocking)
		, fIsClosed(false)
		, fIncomingPosition(0)
	{
	}

	WebChannel::~WebChannel()
	{
		close(fSocket);

		for (const OutgoingFile& outgoing : fOutgoingFiles)
		{
			close(outgoing.file);
		}

		for (int file : fIncomingFiles)
		{
			close(file);
		}
	}

	void WebChannel::Send(const WebMessage& message, int file)
	{
		if (fOutgoing.size() > kMaxBacklog)
		{
			fIsClosed = true;
			return;
		}

		if (file >= 0)
		{
			const int copy = dup(file);

			// The receiver counts on a file for this message, so it cannot go without one.
			if (copy < 0)
			{
				fprintf(stderr, "ERROR: A picture of a web view was lost. %s\n", strerror(errno));
				return;
			}

			fOutgoingFiles.push_back({ fOutgoing.size(), copy });
		}

		const MessageHeader header = { message.fType, (uint32_t)message.fData.size() };
		fOutgoing.append((const char*)&header, sizeof(header));
		fOutgoing.append(message.fData);
		Flush();
	}

	void WebChannel::Flush()
	{
		size_t numSent = 0;

		while (numSent < fOutgoing.size())
		{
			const bool hasFile = !fOutgoingFiles.empty() && fOutgoingFiles.front().position == numSent;
			const size_t nextFileIndex = hasFile ? 1 : 0;
			const size_t end = fOutgoingFiles.size() > nextFileIndex ? fOutgoingFiles[nextFileIndex].position : fOutgoing.size();

			iovec part = { &fOutgoing[numSent], end - numSent };
			msghdr request = {};
			request.msg_iov = &part;
			request.msg_iovlen = 1;

			alignas(cmsghdr) char control[CMSG_SPACE(sizeof(int))] = {};

			if (hasFile)
			{
				request.msg_control = control;
				request.msg_controllen = sizeof(control);

				cmsghdr* controlHeader = CMSG_FIRSTHDR(&request);
				controlHeader->cmsg_level = SOL_SOCKET;
				controlHeader->cmsg_type = SCM_RIGHTS;
				controlHeader->cmsg_len = CMSG_LEN(sizeof(int));
				memcpy(CMSG_DATA(controlHeader), &fOutgoingFiles.front().file, sizeof(int));
			}

			const ssize_t result = sendmsg(fSocket, &request, MSG_NOSIGNAL | (fIsBlocking ? 0 : MSG_DONTWAIT));

			if (result < 0)
			{
				if (errno == EINTR)
				{
					continue;
				}

				if (errno != EAGAIN && errno != EWOULDBLOCK)
				{
					// The other end is gone, which Receive() reports.
					numSent = fOutgoing.size();
				}
				break;
			}

			if (hasFile)
			{
				close(fOutgoingFiles.front().file);
				fOutgoingFiles.pop_front();
			}

			numSent += result;
		}

		fOutgoing.erase(0, numSent);

		while (!fOutgoingFiles.empty() && fOutgoingFiles.front().position < numSent)
		{
			close(fOutgoingFiles.front().file);
			fOutgoingFiles.pop_front();
		}

		for (OutgoingFile& outgoing : fOutgoingFiles)
		{
			outgoing.position -= numSent;
		}
	}

	bool WebChannel::Parse(WebMessage& outMessage)
	{
		MessageHeader header;
		const size_t available = fIncoming.size() - fIncomingPosition;

		if (available < sizeof(header))
		{
			return false;
		}

		memcpy(&header, fIncoming.data() + fIncomingPosition, sizeof(header));

		if (header.size > kMaxMessageSize)
		{
			fIsClosed = true;
			return false;
		}

		if (available - sizeof(header) < header.size)
		{
			return false;
		}

		outMessage = WebMessage();
		outMessage.fType = header.type;
		outMessage.fData = fIncoming.substr(fIncomingPosition + sizeof(header), header.size);
		fIncomingPosition += sizeof(header) + header.size;

		if (fIncomingPosition == fIncoming.size())
		{
			fIncoming.clear();
			fIncomingPosition = 0;
		}

		return true;
	}

	bool WebChannel::Receive(WebMessage& outMessage)
	{
		while (!fIsClosed)
		{
			if (Parse(outMessage))
			{
				return true;
			}

			fIncoming.erase(0, fIncomingPosition);
			fIncomingPosition = 0;

			const size_t size = fIncoming.size();
			fIncoming.resize(size + kReadSize);

			iovec part = { &fIncoming[size], kReadSize };
			alignas(cmsghdr) char control[CMSG_SPACE(kMaxFilesPerRead * sizeof(int))];
			msghdr request = {};
			request.msg_iov = &part;
			request.msg_iovlen = 1;
			request.msg_control = control;
			request.msg_controllen = sizeof(control);

			const ssize_t result = recvmsg(fSocket, &request, MSG_CMSG_CLOEXEC | (fIsBlocking ? 0 : MSG_DONTWAIT));
			const int error = errno;
			fIncoming.resize(size + max<ssize_t>(result, 0));

			if (result < 0 && error == EINTR)
			{
				continue;
			}

			if (result < 0 && (error == EAGAIN || error == EWOULDBLOCK))
			{
				return false;
			}

			if (result <= 0)
			{
				fIsClosed = true;
				return false;
			}

			for (cmsghdr* header = CMSG_FIRSTHDR(&request); header; header = CMSG_NXTHDR(&request, header))
			{
				if (header->cmsg_level != SOL_SOCKET || header->cmsg_type != SCM_RIGHTS)
				{
					continue;
				}

				const size_t numFiles = (header->cmsg_len - CMSG_LEN(0)) / sizeof(int);

				for (size_t i = 0; i < numFiles; i++)
				{
					int file;
					memcpy(&file, CMSG_DATA(header) + i * sizeof(int), sizeof(int));
					fIncomingFiles.push_back(file);
				}
			}
		}

		return false;
	}

	int WebChannel::TakeFile()
	{
		if (fIncomingFiles.empty())
		{
			return -1;
		}

		const int file = fIncomingFiles.front();
		fIncomingFiles.pop_front();
		return file;
	}
}; // namespace Rtt
