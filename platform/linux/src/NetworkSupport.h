//////////////////////////////////////////////////////////////////////////////
//
// This file is part of the Corona game engine.
// For overview and more information on licensing please refer to README.md 
// Home page: https://github.com/coronalabs/corona
// Contact: support@coronalabs.com
//
//////////////////////////////////////////////////////////////////////////////

#include "Corona/CoronaLua.h"

#ifndef _LinuxNetworkSupport_H_
#define _LinuxNetworkSupport_H_

#include <map>
#include <vector>
#include <string>
#include "Rtt_LinuxContainer.h"

typedef std::map<std::string, std::string>	StringMap;
typedef std::vector<unsigned char>			ByteVector;
typedef std::string							UTF8String;

void paramValidationFailure(lua_State *luaState, const char *message, ...);
bool isudatatype(lua_State *L, int idx, const char *name);

char * getContentType(const char *contentTypeHeader);
char * getContentTypeEncoding(const char *contentTypeHeader);

bool isContentTypeXML(const char *contentType);

bool isContentTypeHTML(const char *contentType);

bool isContentTypeText(const char *contentType);

UTF8String getEncodingFromContent(const char *contentType, const UTF8String& content);

// ----------------------------------------------------------------------------

class NetworkRequestOperation;

typedef enum {
	UNKNOWN = 0,
	Upload = 1,
	Download = 2,
	None = 3,
} ProgressDirection;

ProgressDirection getProgressDirectionFromString(const char *progressString);
const char* getProgressDirectionName(ProgressDirection progressDirection);


class CoronaFileSpec
{
public:

	CoronaFileSpec(const char *filename, void *baseDirectory, const char *fullPath, bool isResourceFile)
	{
		fFilename = filename;
		fBaseDirectory = baseDirectory;
		fFullPath = fullPath ? fullPath : "";	// a missing resource file has no path
		fIsResourceFile = isResourceFile;
	}

	CoronaFileSpec(CoronaFileSpec *fileSpec)
	{
		fFilename = fileSpec->fFilename;
		fBaseDirectory = fileSpec->fBaseDirectory;
		fFullPath = fileSpec->fFullPath;
		fIsResourceFile = fileSpec->fIsResourceFile;
	}

	~CoronaFileSpec()
	{
	}

	UTF8String getFilename()
	{
		return fFilename;
	}

	void * getBaseDirectory()
	{
		return fBaseDirectory;
	}

	UTF8String getFullPath()
	{
		return fFullPath;
	}

	bool isResourceFile()
	{
		return fIsResourceFile;
	}

private:

	UTF8String	fFilename;
	void*		fBaseDirectory;
	UTF8String	fFullPath;
	bool		fIsResourceFile;

};

// ----------------------------------------------------------------------------

typedef enum
{
	TYPE_NONE,
	TYPE_STRING,
	TYPE_BYTES,
	TYPE_FILE,
} BodyType;

typedef struct
{
	BodyType bodyType;
	union
	{
		UTF8String* bodyString;
		ByteVector* bodyBytes;
		CoronaFileSpec* bodyFile;
	};
} Body;

// ----------------------------------------------------------------------------

class NetworkRequestState: public ref_counted
{
public:

	NetworkRequestState(NetworkRequestOperation* operation, const UTF8String& url, bool isDebug);
	~NetworkRequestState();

	void setError(UTF8String *message = NULL);
	void setPhase(const char *phase);
	void setResponseHeaders(const char *headers);
	void setResponseType(const char *responseType);
	void setBytesEstimated(long long nBytesTransferred);
	void setBytesTransferred(long long nBytesTransferred);
	void incrementBytesTransferred(long long newBytesTransferred);
	void setDebugValue(const char *debugKey, const UTF8String& debugValue);
	void setStatus(int status) { fStatus = status; }

	UTF8String getResponseHeaderValue(const char *headerKey);
	Body* getResponseBody();
	const char* getPhase();

	int pushToLuaState(lua_State *L);

private:

	void clearResponseBody();

	Body			fResponseBody;

	UTF8String		fRequestURL;
	int				fStatus;
	bool			fIsError;
	UTF8String		fPhase;
	StringMap		fResponseHeaders;
	UTF8String		fResponseType;

	long long		fBytesEstimated;
	long long		fBytesTransferred;
	StringMap		fDebugValues;

	NetworkRequestOperation* fOperation;
};

// ----------------------------------------------------------------------------

class LuaCallback
{
public:

	LuaCallback(lua_State* luaState, CoronaLuaRef luaReference);
	~LuaCallback();

	bool callWithNetworkRequestState(NetworkRequestState *requestState);
	void unregister();

private:

	lua_State* fLuaState;
	CoronaLuaRef fLuaReference;

	std::string fLastNotificationPhase;
	uint32_t fMinNotificationIntervalMs;
	uint64_t fLastNotificationTime;

};

class NetworkRequestParameters: public ref_counted
{
public:

	NetworkRequestParameters(lua_State *L);
	~NetworkRequestParameters();

	bool isValid();

	UTF8String getRequestUrl();
	UTF8String getRequestMethod();
	ProgressDirection getProgressDirection();
	StringMap* getRequestHeaders();
	UTF8String* getRequestHeaderValue(const char *headerKey);
	Body* getRequestBody();
	long long getRequestBodySize();
	CoronaFileSpec* getResponseFile();
	LuaCallback* getLuaCallback();
	int getTimeout();
	bool isDebug();
	bool getHandleRedirects();

private:

	UTF8String		fRequestUrl;
	UTF8String		fMethod;
	ProgressDirection fProgressDirection;
	StringMap		fRequestHeaders;
	bool			fIsBodyTypeText;
	int				fTimeout;
	bool			fIsDebug;
	Body			fRequestBody;
	long long		fRequestBodySize;
	CoronaFileSpec*	fResponseFile;

	LuaCallback*	fLuaCallback;
	bool			fIsValid;
	bool			fHandleRedirects;
};

#endif
