//////////////////////////////////////////////////////////////////////////////
//
// This file is part of the Corona game engine.
// For overview and more information on licensing please refer to README.md
// Home page: https://github.com/coronalabs/corona
// Contact: support@coronalabs.com
//
//////////////////////////////////////////////////////////////////////////////

#include "Core/Rtt_Build.h"
#include "Rtt_LinuxSingleInstance.h"
#include "Rtt_LinuxUtils.h"
#include <SDL.h>
#include <errno.h>
#include <stddef.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <sys/un.h>
#include <unistd.h>

namespace Rtt
{
	static const char kAcknowledgement = '\n';

	// Milliseconds a launch waits for the running instance, which answers between two frames and may still be loading
	static const Uint32 kAnswerTimeout = 10000;

	// Milliseconds the running instance has to receive the request to end, and then to end
	static const Uint32 kReplaceTimeout = 5000;

	// Milliseconds between two attempts to become the instance that answers
	static const Uint32 kListenInterval = 1000;

	enum class SendResult
	{
		kReceived,
		kInstanceGone,
		kNoAnswer
	};

	// A name in the abstract namespace disappears with its process, so a crashed app leaves nothing behind.
	static socklen_t GetAddress(const std::string& name, sockaddr_un& address)
	{
		std::string path = "solar2d-app-" + std::to_string(getuid()) + "-" + CalculateMD5(name);

		memset(&address, 0, sizeof(address));
		address.sun_family = AF_UNIX;
		memcpy(address.sun_path + 1, path.data(), path.size());

		return offsetof(sockaddr_un, sun_path) + 1 + path.size();
	}

	static void SetTimeouts(int socket, Uint32 milliseconds)
	{
		timeval timeout = {};
		timeout.tv_sec = milliseconds / 1000;
		timeout.tv_usec = milliseconds % 1000 * 1000;
		setsockopt(socket, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));
		setsockopt(socket, SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof(timeout));
	}

	static bool IsSameUser(int socket)
	{
		ucred credentials = {};
		socklen_t size = sizeof(credentials);

		return getsockopt(socket, SOL_SOCKET, SO_PEERCRED, &credentials, &size) == 0 && credentials.uid == getuid();
	}

	static SendResult SendLaunch(const std::string& name, const LinuxSingleInstance::Launch& launch, Uint32 timeout)
	{
		sockaddr_un address;
		socklen_t addressSize = GetAddress(name, address);
		int connection = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);

		if (connection < 0)
		{
			return SendResult::kNoAnswer;
		}

		SetTimeouts(connection, timeout);

		if (connect(connection, (sockaddr*)&address, addressSize) != 0)
		{
			SendResult result = errno == ECONNREFUSED ? SendResult::kInstanceGone : SendResult::kNoAnswer;
			close(connection);
			return result;
		}

		if (!IsSameUser(connection))
		{
			close(connection);
			return SendResult::kNoAnswer;
		}

		std::string message = launch.workingDirectory + '\0';

		for (const std::string& argument : launch.arguments)
		{
			message += argument + '\0';
		}

		size_t sentCount = 0;
		ssize_t count = 0;

		while (sentCount < message.size() && (count = send(connection, message.data() + sentCount, message.size() - sentCount, MSG_NOSIGNAL)) > 0)
		{
			sentCount += count;
		}

		bool isTimedOut = count < 0 && (errno == EAGAIN || errno == EWOULDBLOCK);
		char answer = 0;

		if (sentCount == message.size())
		{
			shutdown(connection, SHUT_WR);
			count = recv(connection, &answer, 1, 0);

			if (count < 0 && (errno == EAGAIN || errno == EWOULDBLOCK))
			{
				// The other instance can no longer answer from here on. An answer that came just before still counts.
				isTimedOut = true;
				shutdown(connection, SHUT_RD);
				recv(connection, &answer, 1, MSG_DONTWAIT);
			}
		}

		close(connection);

		if (answer == kAcknowledgement)
		{
			return SendResult::kReceived;
		}

		return isTimedOut ? SendResult::kNoAnswer : SendResult::kInstanceGone;
	}

	LinuxSingleInstance::~LinuxSingleInstance()
	{
		if (fSocket >= 0)
		{
			close(fSocket);
		}
	}

	bool LinuxSingleInstance::Listen()
	{
		sockaddr_un address;
		socklen_t addressSize = GetAddress(fName, address);
		fLastListenTime = SDL_GetTicks();
		fSocket = socket(AF_UNIX, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);

		if (fSocket >= 0 && bind(fSocket, (sockaddr*)&address, addressSize) == 0 && listen(fSocket, 8) == 0)
		{
			return true;
		}

		int errorCode = errno;

		if (fSocket >= 0)
		{
			close(fSocket);
			fSocket = -1;
		}

		errno = errorCode;
		return false;
	}

	bool LinuxSingleInstance::Start(const std::string& name, const Launch& launch)
	{
		fName = name;
		Uint32 startTime = SDL_GetTicks();
		Uint32 elapsedTime = 0;

		while (!Listen())
		{
			if (errno != EADDRINUSE)
			{
				Rtt_LogException("WARNING: Failed to set up the single instance of this app: %s\n", strerror(errno));
				fName.clear();
				return true;
			}

			SendResult result = SendLaunch(name, launch, kAnswerTimeout - elapsedTime);

			if (result == SendResult::kReceived)
			{
				return false;
			}

			elapsedTime = SDL_GetTicks() - startTime;

			if (result == SendResult::kNoAnswer || elapsedTime >= kAnswerTimeout)
			{
				Rtt_LogException("WARNING: This app is already running but does not answer. Starting another instance.\n");
				return true;
			}

			// The other instance has just quit, or it has its name but does not listen yet.
			SDL_Delay(10);
		}

		return true;
	}

	bool LinuxSingleInstance::Replace(const std::string& name)
	{
		fName = name;

		if (Listen())
		{
			return true;
		}

		if (errno != EADDRINUSE)
		{
			Rtt_LogException("WARNING: Failed to set up the single instance of this app: %s\n", strerror(errno));
			fName.clear();
			return true;
		}

		SendLaunch(name, Launch(), kReplaceTimeout);

		for (Uint32 startTime = SDL_GetTicks(); SDL_GetTicks() - startTime < kReplaceTimeout;)
		{
			SDL_Delay(100);

			if (Listen())
			{
				return true;
			}
		}

		return false;
	}

	bool LinuxSingleInstance::Receive(Launch& launch)
	{
		if (fSocket < 0)
		{
			// An instance that did not answer at the start keeps the name until it ends.
			if (fName.empty() || SDL_GetTicks() - fLastListenTime < kListenInterval || !Listen())
			{
				return false;
			}
		}

		int connection = accept4(fSocket, NULL, NULL, SOCK_CLOEXEC);

		if (connection < 0)
		{
			return false;
		}

		SetTimeouts(connection, 1000);
		std::string message;
		ssize_t count = -1;

		if (IsSameUser(connection))
		{
			char buffer[4096];

			while ((count = recv(connection, buffer, sizeof(buffer), 0)) > 0)
			{
				message.append(buffer, count);
			}
		}

		bool isComplete = count == 0 && !message.empty() && message.back() == '\0';

		// Without the answer the other process starts an instance of its own, which handles the launch.
		bool isAccepted = isComplete && send(connection, &kAcknowledgement, 1, MSG_NOSIGNAL) == 1;

		if (isAccepted)
		{
			launch.arguments.clear();

			for (size_t start = 0; start < message.size(); start += strlen(message.c_str() + start) + 1)
			{
				launch.arguments.push_back(message.c_str() + start);
			}

			launch.workingDirectory = launch.arguments.front();
			launch.arguments.erase(launch.arguments.begin());
		}

		close(connection);
		return isAccepted;
	}
}; // namespace Rtt
