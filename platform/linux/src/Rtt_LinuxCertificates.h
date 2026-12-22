//////////////////////////////////////////////////////////////////////////////
//
// This file is part of the Corona game engine.
// For overview and more information on licensing please refer to README.md
// Home page: https://github.com/coronalabs/corona
// Contact: support@coronalabs.com
//
//////////////////////////////////////////////////////////////////////////////

#pragma once

#include <curl/curl.h>

namespace Rtt
{
	// Makes the handle verify servers with the certificate authorities of this system.
	void SetCertificateAuthorities(CURL* curl);
}
