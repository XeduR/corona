//////////////////////////////////////////////////////////////////////////////
//
// This file is part of the Corona game engine.
// For overview and more information on licensing please refer to README.md
// Home page: https://github.com/coronalabs/corona
// Contact: support@coronalabs.com
//
//////////////////////////////////////////////////////////////////////////////

#include "NetworkRequestOperation.h"
#include "Corona/CoronaLog.h"
#include "Rtt_LinuxCertificates.h"
#include "Rtt_LinuxCharsetTranscoder.h"
#include <algorithm>
#include <cerrno>
#include <chrono>
#include <climits>
#include <cstdlib>
#include <cstring>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

namespace
{
	const char kRequestIdMetatableName[] = "luaL_RequestCanceller";

	const int kStatusOK = 200;

	// The redirect limit of WinHTTP.
	const long kMaxRedirects = 10;

	// The longest time between two frames that counts as waiting for the server.
	const uint64_t kMaxFrameTime = 1000;

	// CURLOPT_QUICK_EXIT, which the libcurl of the build system can be too old to name.
	const CURLoption kQuickExitOption = (CURLoption)(CURLOPTTYPE_LONG + 322);

	uint64_t GetMilliseconds()
	{
		return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
	}

	bool HasPrefix(const std::string& text, const char* prefix)
	{
		return strncasecmp(text.c_str(), prefix, strlen(prefix)) == 0;
	}

	// Escapes the characters that libcurl refuses and WinHTTP escapes itself. The host name stays as it is.
	std::string EscapeUrl(const std::string& url)
	{
		const size_t hostStart = url.find("://") + 3;
		const size_t hostEnd = std::min(url.find_first_of("/?#", hostStart), url.size());

		std::string result = url.substr(0, hostEnd);
		for (size_t i = hostEnd; i < url.size(); i++)
		{
			const unsigned char character = (unsigned char)url[i];
			if (character <= 0x20 || character >= 0x7F || strchr("\"<>\\^`{|}", character))
			{
				char escaped[4];
				snprintf(escaped, sizeof(escaped), "%%%02X", character);
				result += escaped;
			}
			else
			{
				result += (char)character;
			}
		}

		return result;
	}

	const char* GetErrorMessage(CURLcode code)
	{
		switch (code)
		{
			case CURLE_OPERATION_TIMEDOUT:
				return "Timed out";

			case CURLE_URL_MALFORMAT:
			case CURLE_UNSUPPORTED_PROTOCOL:
				return "Invalid URL";

			case CURLE_COULDNT_CONNECT:
			case CURLE_SEND_ERROR:
			case CURLE_RECV_ERROR:
			case CURLE_GOT_NOTHING:
			case CURLE_PARTIAL_FILE:
				return "Connection failure";

			case CURLE_PEER_FAILED_VERIFICATION:
			case CURLE_SSL_CONNECT_ERROR:
			case CURLE_SSL_CACERT_BADFILE:
			case CURLE_SSL_ISSUER_ERROR:
				return "Certificate required";

			case CURLE_LOGIN_DENIED:
				return "Login failure";

			default:
				return "Unknown error";
		}
	}

	bool CreateFolder(const std::string& path)
	{
		for (size_t end = path.find('/', 1); end != std::string::npos; end = path.find('/', end + 1))
		{
			if (mkdir(path.substr(0, end).c_str(), 0777) != 0 && errno != EEXIST)
			{
				return false;
			}
		}
		return true;
	}

	int ReleaseRequestId(lua_State* L)
	{
		NetworkRequestOperation** userdata = (NetworkRequestOperation**)luaL_checkudata(L, 1, kRequestIdMetatableName);
		if (*userdata)
		{
			(*userdata)->drop_ref();
			*userdata = NULL;
		}
		return 0;
	}

	int CompareRequestIds(lua_State* L)
	{
		lua_pushboolean(L, NetworkRequestOperation::ToOperation(L, 1) == NetworkRequestOperation::ToOperation(L, 2));
		return 1;
	}
}

// ----------------------------------------------------------------------------

void NetworkRequestOperation::RegisterRequestId(lua_State* L)
{
	const luaL_Reg kMetamethods[] =
	{
		{ "__eq", CompareRequestIds },
		{ "__gc", ReleaseRequestId },
		{ NULL, NULL }
	};

	luaL_newmetatable(L, kRequestIdMetatableName);
	luaL_register(L, NULL, kMetamethods);
	lua_pop(L, 1);
}

NetworkRequestOperation* NetworkRequestOperation::ToOperation(lua_State* L, int index)
{
	if (!isudatatype(L, index, kRequestIdMetatableName))
	{
		return NULL;
	}
	return *(NetworkRequestOperation**)lua_touserdata(L, index);
}

int NetworkRequestOperation::PushRequestId(lua_State* L)
{
	NetworkRequestOperation** userdata = (NetworkRequestOperation**)lua_newuserdata(L, sizeof(NetworkRequestOperation*));
	*userdata = this;
	add_ref();

	luaL_getmetatable(L, kRequestIdMetatableName);
	lua_setmetatable(L, -2);
	return 1;
}

NetworkRequestOperation::NetworkRequestOperation(NetworkRequestParameters* parameters)
	: fParameters(parameters)
	, fState(new NetworkRequestState(this, parameters->getRequestUrl(), parameters->isDebug()))
	, fIsExecuting(false)
	, fIsProcessing(false)
	, fHasBegun(false)
	, fMultiHandle(NULL)
	, fHandle(NULL)
	, fRequestHeaders(NULL)
	, fHasTransferEnded(false)
	, fUploadFile(NULL)
	, fUploadedBytes(0)
	, fReportedUploadedBytes(0)
	, fHasLocation(false)
	, fHasResponseHeaders(false)
	, fAreResponseHeadersProcessed(false)
	, fDownloadFile(NULL)
	, fActivityCount(0)
	, fLastActivityCount(0)
	, fLastConnectionStage(0)
	, fLastProcessTime(0)
	, fIdleTime(0)
{
}

NetworkRequestOperation::~NetworkRequestOperation()
{
	Cancel();
}

// ----------------------------------------------------------------------------

void NetworkRequestOperation::Start()
{
	fIsExecuting = true;
	fLastProcessTime = GetMilliseconds();

	const std::string url = fParameters->getRequestUrl();
	if (!HasPrefix(url, "http://") && !HasPrefix(url, "https://"))
	{
		CORONA_LOG_ERROR("Failure cracking URL - %s", url.c_str());
		fError = GetErrorMessage(CURLE_URL_MALFORMAT);
	}
	else if (!PrepareRequestBody())
	{
		CORONA_LOG_ERROR("Error opening request body file");
		fError = GetErrorMessage(CURLE_READ_ERROR);
	}
	else
	{
		fMultiHandle = curl_multi_init();
		fHandle = curl_easy_init();
		if (!fMultiHandle || !fHandle)
		{
			fError = GetErrorMessage(CURLE_FAILED_INIT);
		}
		else
		{
			ConfigureTransfer(EscapeUrl(url));
			ConfigureMethod();
			ConfigureHeaders();

			curl_multi_add_handle(fMultiHandle, fHandle);
			Transfer();
		}
	}

	if (!fError.empty())
	{
		// The error event is sent by Process(), because a listener is never called from within network.request().
		fHasTransferEnded = true;
	}
}

bool NetworkRequestOperation::PrepareRequestBody()
{
	Body* body = fParameters->getRequestBody();

	if (body->bodyType == TYPE_STRING)
	{
		UTF8String* contentType = fParameters->getRequestHeaderValue("Content-Type");
		if (contentType)
		{
			char* charset = getContentTypeEncoding(contentType->c_str());
			if (!charset)
			{
				contentType->append("; charset=UTF-8");
			}
			else if (!Rtt::LinuxCharsetTranscoder::IsUTF8(charset))
			{
				Rtt::LinuxCharsetTranscoder::FromUTF8(*body->bodyString, charset);
			}
			free(charset);
		}
	}
	else if (body->bodyType == TYPE_FILE)
	{
		const UTF8String filePath = body->bodyFile->getFullPath();
		struct stat fileInfo;
		if (stat(filePath.c_str(), &fileInfo) != 0 || !S_ISREG(fileInfo.st_mode))
		{
			return false;
		}

		fUploadFile = fopen(filePath.c_str(), "rb");
		return fUploadFile != NULL;
	}

	return true;
}

void NetworkRequestOperation::ConfigureTransfer(const std::string& url)
{
	curl_easy_setopt(fHandle, CURLOPT_URL, url.c_str());

	// HTTP/2 has lower case header names, and event.responseHeaders is case-sensitive.
	curl_easy_setopt(fHandle, CURLOPT_HTTP_VERSION, (long)CURL_HTTP_VERSION_1_1);

	curl_easy_setopt(fHandle, CURLOPT_FOLLOWLOCATION, fParameters->getHandleRedirects() ? 1L : 0L);
	curl_easy_setopt(fHandle, CURLOPT_MAXREDIRS, kMaxRedirects);

#if LIBCURL_VERSION_NUM >= 0x075500
	curl_easy_setopt(fHandle, CURLOPT_PROTOCOLS_STR, "http,https");
	curl_easy_setopt(fHandle, CURLOPT_REDIR_PROTOCOLS_STR, "http,https");
#else
	curl_easy_setopt(fHandle, CURLOPT_PROTOCOLS, (long)(CURLPROTO_HTTP | CURLPROTO_HTTPS));
	curl_easy_setopt(fHandle, CURLOPT_REDIR_PROTOCOLS, (long)(CURLPROTO_HTTP | CURLPROTO_HTTPS));
#endif

	// Keeps the cookies of a redirect for the requests that follow it.
	curl_easy_setopt(fHandle, CURLOPT_COOKIEFILE, "");

	curl_easy_setopt(fHandle, CURLOPT_SUPPRESS_CONNECT_HEADERS, 1L);
	Rtt::SetCertificateAuthorities(fHandle);

	// HasTimedOut() measures the timeout, so libcurl's own limit of 300 seconds must not come first.
	curl_easy_setopt(fHandle, CURLOPT_CONNECTTIMEOUT, (long)(INT_MAX / 1000));

	// Without it, a cancel waits for a name lookup that is still running.
	curl_easy_setopt(fHandle, kQuickExitOption, 1L);

	curl_easy_setopt(fHandle, CURLOPT_HEADERFUNCTION, OnHeader);
	curl_easy_setopt(fHandle, CURLOPT_HEADERDATA, this);
	curl_easy_setopt(fHandle, CURLOPT_WRITEFUNCTION, OnReceive);
	curl_easy_setopt(fHandle, CURLOPT_WRITEDATA, this);
	curl_easy_setopt(fHandle, CURLOPT_READFUNCTION, OnSend);
	curl_easy_setopt(fHandle, CURLOPT_READDATA, this);
	curl_easy_setopt(fHandle, CURLOPT_SEEKFUNCTION, OnSeek);
	curl_easy_setopt(fHandle, CURLOPT_SEEKDATA, this);
}

void NetworkRequestOperation::ConfigureMethod()
{
	const UTF8String method = fParameters->getRequestMethod();
	const curl_off_t bodySize = fParameters->getRequestBodySize();

	if (method == "HEAD")
	{
		curl_easy_setopt(fHandle, CURLOPT_NOBODY, 1L);
	}
	else if (method == "POST")
	{
		curl_easy_setopt(fHandle, CURLOPT_POST, 1L);
		curl_easy_setopt(fHandle, CURLOPT_POSTFIELDSIZE_LARGE, bodySize);
	}
	else
	{
		// These two methods announce their body even when it is empty.
		if (bodySize > 0 || method == "PUT" || method == "PATCH")
		{
			curl_easy_setopt(fHandle, CURLOPT_UPLOAD, 1L);
			curl_easy_setopt(fHandle, CURLOPT_INFILESIZE_LARGE, bodySize);

			if (method != "PUT")
			{
				curl_easy_setopt(fHandle, CURLOPT_CUSTOMREQUEST, method.c_str());
			}
		}
		else if (method != "GET")
		{
			curl_easy_setopt(fHandle, CURLOPT_CUSTOMREQUEST, method.c_str());
		}
	}
}

void NetworkRequestOperation::ConfigureHeaders()
{
	const StringMap* headers = fParameters->getRequestHeaders();
	for (StringMap::const_iterator iterator = headers->begin(); iterator != headers->end(); ++iterator)
	{
		fRequestHeaders = curl_slist_append(fRequestHeaders, (iterator->first + ": " + iterator->second).c_str());
	}

	// A name without a value removes the header that libcurl adds by itself.
	if (!fParameters->getRequestHeaderValue("Content-Type"))
	{
		fRequestHeaders = curl_slist_append(fRequestHeaders, "Content-Type:");
	}
	if (!fParameters->getRequestHeaderValue("Expect"))
	{
		fRequestHeaders = curl_slist_append(fRequestHeaders, "Expect:");
	}

	curl_easy_setopt(fHandle, CURLOPT_HTTPHEADER, fRequestHeaders);
}

// ----------------------------------------------------------------------------

size_t NetworkRequestOperation::OnHeader(char* data, size_t size, size_t count, void* userdata)
{
	NetworkRequestOperation* operation = (NetworkRequestOperation*)userdata;
	const std::string line(data, size * count);
	operation->fActivityCount++;

	if (operation->fHasResponseHeaders)
	{
		// The trailer of a chunked response.
		return line.size();
	}

	if (HasPrefix(line, "HTTP/"))
	{
		// A redirect or an interim response came before this one.
		operation->fResponseHeaders.clear();
		operation->fHasLocation = false;
	}
	else if (HasPrefix(line, "Location:"))
	{
		operation->fHasLocation = true;
	}
	operation->fResponseHeaders += line;

	if (line == "\r\n" || line == "\n")
	{
		const size_t statusStart = operation->fResponseHeaders.find(' ');
		const int status = statusStart == std::string::npos ? 0 : atoi(operation->fResponseHeaders.c_str() + statusStart);

		const bool isInterim = status >= 100 && status < 200;
		const bool isFollowed = status >= 300 && status < 400 && operation->fHasLocation && operation->fParameters->getHandleRedirects();
		operation->fHasResponseHeaders = !isInterim && !isFollowed;

		if (isFollowed)
		{
			operation->KeepRedirectSecure();
		}
	}

	return line.size();
}

// As in WinHTTP, a redirect never leaves HTTPS.
void NetworkRequestOperation::KeepRedirectSecure()
{
	const char* currentUrl = NULL;
	curl_easy_getinfo(fHandle, CURLINFO_EFFECTIVE_URL, &currentUrl);
	if (!currentUrl || !HasPrefix(currentUrl, "https://"))
	{
		return;
	}

#if LIBCURL_VERSION_NUM >= 0x075500
	curl_easy_setopt(fHandle, CURLOPT_REDIR_PROTOCOLS_STR, "https");
#else
	curl_easy_setopt(fHandle, CURLOPT_REDIR_PROTOCOLS, (long)CURLPROTO_HTTPS);
#endif
}

size_t NetworkRequestOperation::OnReceive(char* data, size_t size, size_t count, void* userdata)
{
	NetworkRequestOperation* operation = (NetworkRequestOperation*)userdata;
	operation->fActivityCount++;
	operation->fReceivedData.append(data, size * count);
	return size * count;
}

size_t NetworkRequestOperation::OnSend(char* buffer, size_t size, size_t count, void* userdata)
{
	NetworkRequestOperation* operation = (NetworkRequestOperation*)userdata;
	NetworkRequestParameters* parameters = operation->fParameters;
	operation->fActivityCount++;

	const long long bytesLeft = parameters->getRequestBodySize() - operation->fUploadedBytes;
	size_t length = (size_t)std::min((long long)(size * count), bytesLeft);
	if (length == 0)
	{
		return 0;
	}

	Body* body = parameters->getRequestBody();
	switch (body->bodyType)
	{
		case TYPE_STRING:
			memcpy(buffer, body->bodyString->data() + operation->fUploadedBytes, length);
			break;

		case TYPE_BYTES:
			memcpy(buffer, body->bodyBytes->data() + operation->fUploadedBytes, length);
			break;

		case TYPE_FILE:
			length = fread(buffer, 1, length, operation->fUploadFile);
			if (length == 0)
			{
				CORONA_LOG_ERROR("Error reading from request body file");
				return CURL_READFUNC_ABORT;
			}
			break;

		default:
			return 0;
	}

	operation->fUploadedBytes += length;
	return length;
}

int NetworkRequestOperation::OnSeek(void* userdata, curl_off_t offset, int origin)
{
	NetworkRequestOperation* operation = (NetworkRequestOperation*)userdata;
	if (origin != SEEK_SET || (operation->fUploadFile && fseeko(operation->fUploadFile, offset, SEEK_SET) != 0))
	{
		return CURL_SEEKFUNC_FAIL;
	}

	operation->fUploadedBytes = offset;
	return CURL_SEEKFUNC_OK;
}

// ----------------------------------------------------------------------------

void NetworkRequestOperation::Transfer()
{
	int runningCount = 0;
	const CURLMcode multiCode = curl_multi_perform(fMultiHandle, &runningCount);
	if (multiCode != CURLM_OK)
	{
		CORONA_LOG_ERROR("Network transfer failed: %s", curl_multi_strerror(multiCode));
		fError = GetErrorMessage(CURLE_FAILED_INIT);
		fHasTransferEnded = true;
		return;
	}

	int messageCount = 0;
	while (CURLMsg* message = curl_multi_info_read(fMultiHandle, &messageCount))
	{
		if (message->msg != CURLMSG_DONE)
		{
			continue;
		}

		fHasTransferEnded = true;

		// A redirect from HTTPS to HTTP is not followed, its response is the result.
		long status = 0;
		curl_easy_getinfo(fHandle, CURLINFO_RESPONSE_CODE, &status);
		const bool isRefusedRedirect = message->data.result == CURLE_UNSUPPORTED_PROTOCOL && status >= 300 && status < 400;

		if (message->data.result != CURLE_OK && !isRefusedRedirect)
		{
			fError = GetErrorMessage(message->data.result);
		}
		else
		{
			fHasResponseHeaders = true;
		}
	}
}

// Like WinHTTP, the timeout limits how long the request waits for the server at a time, not how long all of it takes.
bool NetworkRequestOperation::HasTimedOut()
{
	const CURLINFO kStageTimes[] = { CURLINFO_NAMELOOKUP_TIME, CURLINFO_CONNECT_TIME, CURLINFO_APPCONNECT_TIME };
	int connectionStage = 0;
	for (CURLINFO stageTime : kStageTimes)
	{
		double seconds = 0;
		curl_easy_getinfo(fHandle, stageTime, &seconds);
		connectionStage += seconds > 0 ? 1 : 0;
	}

	const uint64_t currentTime = GetMilliseconds();
	if (fActivityCount != fLastActivityCount || connectionStage != fLastConnectionStage)
	{
		fIdleTime = 0;
	}
	else
	{
		fIdleTime += std::min(currentTime - fLastProcessTime, kMaxFrameTime);
	}

	fLastProcessTime = currentTime;
	fLastActivityCount = fActivityCount;
	fLastConnectionStage = connectionStage;

	const int timeout = fParameters->getTimeout();
	return timeout > 0 && fIdleTime >= (uint64_t)timeout * 1000;
}

bool NetworkRequestOperation::ContinueTransfer()
{
	if (!fIsExecuting || fIsProcessing || fHasTransferEnded)
	{
		return false;
	}

	const unsigned int activityCount = fActivityCount;
	Transfer();
	return fActivityCount != activityCount && !fHasTransferEnded;
}

void NetworkRequestOperation::Process()
{
	if (!fIsExecuting || fIsProcessing)
	{
		return;
	}
	fIsProcessing = true;

	if (!fHasTransferEnded)
	{
		Transfer();

		if (!fHasTransferEnded && HasTimedOut())
		{
			fHasTransferEnded = true;
			fError = GetErrorMessage(CURLE_OPERATION_TIMEDOUT);
		}
	}

	// A listener can cancel the request, so every step checks whether it still runs.
	ProcessUpload();
	ProcessResponseHeaders();
	ProcessReceivedData();

	if (fIsExecuting && fHasTransferEnded)
	{
		Finish();
	}

	fIsProcessing = false;
	if (!fIsExecuting)
	{
		ReleaseData();
	}
}

void NetworkRequestOperation::ProcessUpload()
{
	if (fParameters->getProgressDirection() != Upload)
	{
		return;
	}

	if (!fHasBegun)
	{
		fHasBegun = true;
		fState->setBytesEstimated(fParameters->getRequestBodySize());
		Notify("began");
	}

	if (fIsExecuting && fUploadedBytes != fReportedUploadedBytes)
	{
		fReportedUploadedBytes = fUploadedBytes;
		fState->setBytesTransferred(fUploadedBytes);
		Notify("progress");
	}
}

void NetworkRequestOperation::ProcessResponseHeaders()
{
	if (!fIsExecuting || !fHasResponseHeaders || fAreResponseHeadersProcessed)
	{
		return;
	}
	fAreResponseHeadersProcessed = true;

	long status = 0;
	curl_easy_getinfo(fHandle, CURLINFO_RESPONSE_CODE, &status);
	fState->setStatus((int)status);
	fState->setResponseHeaders(fResponseHeaders.c_str());

	Body* body = fState->getResponseBody();
	CoronaFileSpec* responseFile = fParameters->getResponseFile();
	if (responseFile && status == kStatusOK)
	{
		body->bodyFile = new CoronaFileSpec(responseFile);
		body->bodyType = TYPE_FILE;

		if (!OpenDownloadFile())
		{
			CORONA_LOG_ERROR("Error creating temp file for download");
			fError = GetErrorMessage(CURLE_WRITE_ERROR);
			fHasTransferEnded = true;
		}
	}
	else
	{
		const UTF8String contentTypeHeader = fState->getResponseHeaderValue("Content-Type");
		char* contentType = getContentType(contentTypeHeader.c_str());
		char* charset = getContentTypeEncoding(contentTypeHeader.c_str());

		if (charset || isContentTypeText(contentType))
		{
			body->bodyString = new UTF8String();
			body->bodyType = TYPE_STRING;
		}
		else
		{
			body->bodyBytes = new ByteVector();
			body->bodyType = TYPE_BYTES;
		}

		free(contentType);
		free(charset);
	}

	if (fParameters->getProgressDirection() != Upload)
	{
		const UTF8String contentLength = fState->getResponseHeaderValue("Content-Length");
		fState->setBytesEstimated(contentLength.empty() ? -1 : atoll(contentLength.c_str()));
	}

	if (fParameters->getProgressDirection() == Download)
	{
		Notify("began");
	}
}

void NetworkRequestOperation::ProcessReceivedData()
{
	if (!fIsExecuting || fReceivedData.empty() || !fAreResponseHeadersProcessed)
	{
		return;
	}

	Body* body = fState->getResponseBody();
	switch (body->bodyType)
	{
		case TYPE_FILE:
			if (fDownloadFile && fwrite(fReceivedData.data(), 1, fReceivedData.size(), fDownloadFile) != fReceivedData.size())
			{
				CORONA_LOG_ERROR("Error writing the downloaded file: %s", strerror(errno));
				fError = GetErrorMessage(CURLE_WRITE_ERROR);
				fHasTransferEnded = true;
			}
			break;

		case TYPE_STRING:
			body->bodyString->append(fReceivedData);
			break;

		case TYPE_BYTES:
			body->bodyBytes->insert(body->bodyBytes->end(), fReceivedData.begin(), fReceivedData.end());
			break;

		default:
			break;
	}

	if (fParameters->getProgressDirection() != Upload)
	{
		fState->incrementBytesTransferred(fReceivedData.size());
	}
	fReceivedData.clear();

	if (fParameters->getProgressDirection() == Download)
	{
		Notify("progress");
	}
}

void NetworkRequestOperation::Finish()
{
	if (fError.empty() && fState->getResponseBody()->bodyType == TYPE_FILE && !CompleteDownloadFile())
	{
		fError = GetErrorMessage(CURLE_WRITE_ERROR);
	}
	ReleaseTransfer();

	if (!fError.empty())
	{
		fState->setError(new UTF8String(fError));
	}
	else if (fState->getResponseBody()->bodyType == TYPE_STRING)
	{
		DecodeResponseText();
	}

	Notify("ended");
	Cancel();
}

// ----------------------------------------------------------------------------

bool NetworkRequestOperation::OpenDownloadFile()
{
	static unsigned int sDownloadCount = 0;

	const UTF8String path = fParameters->getResponseFile()->getFullPath();
	const size_t separator = path.rfind('/');
	if (separator == std::string::npos)
	{
		return false;
	}

	// The download gets its name when it is complete, so a failed one leaves an existing file alone.
	const std::string folder = path.substr(0, separator + 1);
	fDownloadPath = folder + "download-" + std::to_string(getpid()) + "-" + std::to_string(GetMilliseconds()) + "-" + std::to_string(sDownloadCount++);

	fDownloadFile = CreateFolder(folder) ? fopen(fDownloadPath.c_str(), "wbx") : NULL;
	if (!fDownloadFile)
	{
		fDownloadPath.clear();
	}
	return fDownloadFile != NULL;
}

bool NetworkRequestOperation::CompleteDownloadFile()
{
	const bool isWritten = fDownloadFile && fclose(fDownloadFile) == 0;
	fDownloadFile = NULL;
	if (!isWritten)
	{
		CORONA_LOG_ERROR("Error writing the downloaded file: %s", strerror(errno));
		return false;
	}

	if (rename(fDownloadPath.c_str(), fParameters->getResponseFile()->getFullPath().c_str()) != 0)
	{
		// The temporary file is deleted with the transfer, and as on Windows the event reports no error.
		CORONA_LOG_ERROR("Failed to rename temp download file to final download file: %s", strerror(errno));
		return true;
	}

	fDownloadPath.clear();
	return true;
}

void NetworkRequestOperation::DecodeResponseText()
{
	const UTF8String contentType = fState->getResponseHeaderValue("Content-Type");
	UTF8String* text = fState->getResponseBody()->bodyString;

	UTF8String charset;
	const char* charsetSource = "implicit";

	char* headerCharset = getContentTypeEncoding(contentType.c_str());
	if (headerCharset)
	{
		charset = headerCharset;
		charsetSource = "protocol";
		free(headerCharset);
	}
	else
	{
		charset = getEncodingFromContent(contentType.c_str(), *text);
		charsetSource = charset.empty() ? "implicit" : "content";
	}

	fState->setDebugValue("charset", charset.empty() ? "utf-8" : charset);
	fState->setDebugValue("charsetSource", charsetSource);

	// Text in an unknown character set stays as it was received.
	if (!charset.empty() && !Rtt::LinuxCharsetTranscoder::IsUTF8(charset))
	{
		Rtt::LinuxCharsetTranscoder::ToUTF8(*text, charset);
	}
}

// ----------------------------------------------------------------------------

void NetworkRequestOperation::Notify(const char* phase)
{
	fState->setPhase(phase);

	LuaCallback* callback = fParameters->getLuaCallback();
	if (callback)
	{
		callback->callWithNetworkRequestState(fState);
	}
}

void NetworkRequestOperation::Cancel()
{
	fIsExecuting = false;
	ReleaseTransfer();

	if (!fIsProcessing)
	{
		ReleaseData();
	}
}

void NetworkRequestOperation::ReleaseTransfer()
{
	if (fMultiHandle && fHandle)
	{
		curl_multi_remove_handle(fMultiHandle, fHandle);
	}
	if (fHandle)
	{
		curl_easy_cleanup(fHandle);
		fHandle = NULL;
	}
	if (fMultiHandle)
	{
		curl_multi_cleanup(fMultiHandle);
		fMultiHandle = NULL;
	}

	curl_slist_free_all(fRequestHeaders);
	fRequestHeaders = NULL;

	if (fUploadFile)
	{
		fclose(fUploadFile);
		fUploadFile = NULL;
	}
	if (fDownloadFile)
	{
		fclose(fDownloadFile);
		fDownloadFile = NULL;
	}
	if (!fDownloadPath.empty())
	{
		if (remove(fDownloadPath.c_str()) != 0)
		{
			CORONA_LOG_ERROR("Error deleting temp file: %s", strerror(errno));
		}
		fDownloadPath.clear();
	}
}

void NetworkRequestOperation::ReleaseData()
{
	// The parameters own the listener, whose Lua reference has to go while the Lua state exists.
	fParameters = NULL;
	fState = NULL;
	fReceivedData.clear();
}
