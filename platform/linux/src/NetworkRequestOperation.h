//////////////////////////////////////////////////////////////////////////////
//
// This file is part of the Corona game engine.
// For overview and more information on licensing please refer to README.md
// Home page: https://github.com/coronalabs/corona
// Contact: support@coronalabs.com
//
//////////////////////////////////////////////////////////////////////////////

#pragma once

#include <cstdint>
#include <cstdio>
#include <string>
#include <curl/curl.h>
#include "NetworkSupport.h"

// One HTTP request. Everything runs on the main thread, inside Start() and Process().
class NetworkRequestOperation : public ref_counted
{
public:
	// Registers the Lua type of the request ids.
	static void RegisterRequestId(lua_State* L);

	// Returns NULL when the value is not a request id.
	static NetworkRequestOperation* ToOperation(lua_State* L, int index);

	explicit NetworkRequestOperation(NetworkRequestParameters* parameters);
	virtual ~NetworkRequestOperation();

	void Start();

	// Moves the transfer forward without waiting and sends the events that are due.
	void Process();

	// Moves the transfer forward without waiting and without events. Returns true while more data is likely to be ready.
	bool ContinueTransfer();

	// Ends the request without a further event.
	void Cancel();

	bool IsExecuting() const { return fIsExecuting; }

	int PushRequestId(lua_State* L);

private:
	NetworkRequestOperation(const NetworkRequestOperation&);
	void operator=(const NetworkRequestOperation&);

	static size_t OnHeader(char* data, size_t size, size_t count, void* operation);
	static size_t OnReceive(char* data, size_t size, size_t count, void* operation);
	static size_t OnSend(char* buffer, size_t size, size_t count, void* operation);
	static int OnSeek(void* operation, curl_off_t offset, int origin);

	bool PrepareRequestBody();
	void ConfigureMethod();
	void ConfigureHeaders();
	void ConfigureTransfer(const std::string& url);

	void KeepRedirectSecure();

	void Transfer();
	bool HasTimedOut();

	void ProcessUpload();
	void ProcessResponseHeaders();
	void ProcessReceivedData();
	void Finish();

	bool OpenDownloadFile();
	bool CompleteDownloadFile();
	void DecodeResponseText();

	void Notify(const char* phase);
	void ReleaseTransfer();
	void ReleaseData();

	smart_ptr<NetworkRequestParameters> fParameters;
	smart_ptr<NetworkRequestState> fState;

	bool fIsExecuting;
	bool fIsProcessing;
	bool fHasBegun;

	CURLM* fMultiHandle;
	CURL* fHandle;
	struct curl_slist* fRequestHeaders;
	bool fHasTransferEnded;
	std::string fError;

	FILE* fUploadFile;
	long long fUploadedBytes;
	long long fReportedUploadedBytes;

	std::string fResponseHeaders;
	bool fHasLocation;
	bool fHasResponseHeaders;
	bool fAreResponseHeadersProcessed;
	std::string fReceivedData;

	FILE* fDownloadFile;
	std::string fDownloadPath;

	unsigned int fActivityCount;
	unsigned int fLastActivityCount;
	int fLastConnectionStage;
	uint64_t fLastProcessTime;
	uint64_t fIdleTime;
};
