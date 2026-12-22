//////////////////////////////////////////////////////////////////////////////
//
// This file is part of the Corona game engine.
// For overview and more information on licensing please refer to README.md
// Home page: https://github.com/coronalabs/corona
// Contact: support@coronalabs.com
//
//////////////////////////////////////////////////////////////////////////////

#include "Rtt_LinuxCertificates.h"
#include "Core/Rtt_Assert.h"
#include <cstdlib>
#include <string>
#include <unistd.h>

namespace
{
	// Distributions keep the bundle in different places, and libcurl knows only the one of the system it was built on.
	const char* const kBundleFiles[] =
	{
		"/etc/ssl/certs/ca-certificates.crt",
		"/etc/pki/tls/certs/ca-bundle.crt",
		"/etc/pki/ca-trust/extracted/pem/tls-ca-bundle.pem",
		"/etc/ssl/ca-bundle.pem",
		"/etc/ssl/cert.pem",
	};

	const char* const kCertificateFolder = "/etc/ssl/certs";

	struct CertificateAuthorities
	{
		std::string file;
		std::string folder;
	};

	bool IsReadable(const char* path)
	{
		return path && access(path, R_OK) == 0;
	}

	CertificateAuthorities FindCertificateAuthorities()
	{
		CertificateAuthorities result;

		const char* builtInFile = NULL;
		const char* builtInFolder = NULL;
#if LIBCURL_VERSION_NUM >= 0x074600
		const curl_version_info_data* info = curl_version_info(CURLVERSION_NOW);
		if (info->age >= CURLVERSION_SEVENTH)
		{
			builtInFile = info->cainfo;
			builtInFolder = info->capath;
		}
#endif

		if (IsReadable(builtInFile))
		{
			result.file = builtInFile;
		}
		else
		{
			for (const char* bundleFile : kBundleFiles)
			{
				if (IsReadable(bundleFile))
				{
					result.file = bundleFile;
					break;
				}
			}
		}

		if (IsReadable(builtInFolder))
		{
			result.folder = builtInFolder;
		}
		else if (result.file.empty() && IsReadable(kCertificateFolder))
		{
			result.folder = kCertificateFolder;
		}

		// The variables of OpenSSL replace the system's file and folder.
		const char* environmentFile = getenv("SSL_CERT_FILE");
		if (environmentFile && *environmentFile)
		{
			result.file = environmentFile;
		}

		const char* environmentFolder = getenv("SSL_CERT_DIR");
		if (environmentFolder && *environmentFolder)
		{
			result.folder = environmentFolder;
		}

		if (result.file.empty() && result.folder.empty())
		{
			Rtt_LogException("WARNING: No certificate authorities found, HTTPS requests will fail. Install the package ca-certificates or set SSL_CERT_FILE.\n");
		}

		return result;
	}
}

namespace Rtt
{
	void SetCertificateAuthorities(CURL* curl)
	{
		static const CertificateAuthorities authorities = FindCertificateAuthorities();

		curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 1L);
		curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 2L);

		// NULL keeps libcurl from failing on a built-in path that this system does not have.
		curl_easy_setopt(curl, CURLOPT_CAINFO, authorities.file.empty() ? NULL : authorities.file.c_str());
		curl_easy_setopt(curl, CURLOPT_CAPATH, authorities.folder.empty() ? NULL : authorities.folder.c_str());
	}
}
