//////////////////////////////////////////////////////////////////////////////
//
// This file is part of the Corona game engine.
// For overview and more information on licensing please refer to README.md
// Home page: https://github.com/coronalabs/corona
// Contact: support@coronalabs.com
//
//////////////////////////////////////////////////////////////////////////////

#include "Core/Rtt_Build.h"
#include "Rtt_LinuxCrypto.h"
#include <openssl/evp.h>
#include <openssl/hmac.h>
#include <string>

#define CRYPTOPP_ENABLE_NAMESPACE_WEAK 1
#include "CryptoPP/md4.h"

namespace
{
	const size_t kMD4BlockLength = 64;
	const size_t kMD4DigestLength = 16;

	typedef CryptoPP::Weak1::MD4 MD4;

	// OpenSSL 3 has MD4 only in its legacy provider, which a system can leave out.
	void CalculateMD4(const std::string &data, U8 *digest)
	{
		std::string message = data;
		message += '\x80';
		message.resize((message.size() + 8 + kMD4BlockLength - 1) / kMD4BlockLength * kMD4BlockLength - 8);

		const unsigned long long bitCount = (unsigned long long)data.size() * 8;
		for (int i = 0; i < 8; i++)
		{
			message += (char)(bitCount >> (8 * i));
		}

		CryptoPP::word32 state[kMD4DigestLength / 4];
		MD4::InitState(state);

		for (size_t offset = 0; offset < message.size(); offset += kMD4BlockLength)
		{
			CryptoPP::word32 block[kMD4BlockLength / 4];
			memcpy(block, message.data() + offset, kMD4BlockLength);
			MD4::Transform(state, block);
		}

		memcpy(digest, state, kMD4DigestLength);
	}

	void CalculateHMACMD4(const Rtt::Data<const char> &key, const Rtt::Data<const char> &data, U8 *digest)
	{
		std::string blockKey(key.GetData(), key.GetLength());
		if (blockKey.size() > kMD4BlockLength)
		{
			U8 keyDigest[kMD4DigestLength];
			CalculateMD4(blockKey, keyDigest);
			blockKey.assign((const char*)keyDigest, kMD4DigestLength);
		}
		blockKey.resize(kMD4BlockLength);

		std::string inner = blockKey;
		std::string outer = blockKey;
		for (size_t i = 0; i < kMD4BlockLength; i++)
		{
			inner[i] ^= 0x36;
			outer[i] ^= 0x5c;
		}

		U8 innerDigest[kMD4DigestLength];
		CalculateMD4(inner.append(data.GetData(), data.GetLength()), innerDigest);
		CalculateMD4(outer.append((const char*)innerDigest, kMD4DigestLength), digest);
	}

	// Returns NULL for an algorithm that OpenSSL does not calculate here.
	const EVP_MD* GetOpenSSLAlgorithm(Rtt::MCrypto::Algorithm algorithm)
	{
		switch (algorithm)
		{
			case Rtt::MCrypto::kMD5Algorithm:
				return EVP_md5();
			case Rtt::MCrypto::kSHA1Algorithm:
				return EVP_sha1();
			case Rtt::MCrypto::kSHA224Algorithm:
				return EVP_sha224();
			case Rtt::MCrypto::kSHA256Algorithm:
				return EVP_sha256();
			case Rtt::MCrypto::kSHA384Algorithm:
				return EVP_sha384();
			case Rtt::MCrypto::kSHA512Algorithm:
				return EVP_sha512();
			default:
				return NULL;
		}
	}
}

namespace Rtt
{
	size_t LinuxCrypto::GetDigestLength(Algorithm algorithm) const
	{
		if (algorithm == kMD4Algorithm)
		{
			return kMD4DigestLength;
		}

		const EVP_MD* openSSLAlgorithm = GetOpenSSLAlgorithm(algorithm);
		if (openSSLAlgorithm)
		{
			return (size_t)EVP_MD_size(openSSLAlgorithm);
		}

		// The given algorithm is not supported or unknown.
		Rtt_LogException("The given crypto algorithm is not supported on this platform.\r\n");

		return 0;
	}

	void LinuxCrypto::CalculateDigest(Algorithm algorithm, const Rtt::Data<const char> &data, U8 *digest) const
	{
		if (algorithm == kMD4Algorithm)
		{
			CalculateMD4(std::string(data.GetData(), data.GetLength()), digest);
			return;
		}

		const EVP_MD* openSSLAlgorithm = GetOpenSSLAlgorithm(algorithm);
		if (!openSSLAlgorithm || !EVP_Digest(data.GetData(), data.GetLength(), digest, NULL, openSSLAlgorithm, NULL))
		{
			Rtt_LogException("ERROR: crypto.digest() failed, OpenSSL does not provide this algorithm.\n");
			memset(digest, 0, kMaxDigestSize);
		}
	}

	void LinuxCrypto::CalculateHMAC(Algorithm algorithm, const Rtt::Data<const char> &key, const Rtt::Data<const char> &data, U8 *digest) const
	{
		if (algorithm == kMD4Algorithm)
		{
			CalculateHMACMD4(key, data, digest);
			return;
		}

		const EVP_MD* openSSLAlgorithm = GetOpenSSLAlgorithm(algorithm);
		if (!openSSLAlgorithm || !HMAC(openSSLAlgorithm, key.GetData(), key.GetLength(), (const U8*)data.GetData(), data.GetLength(), digest, NULL))
		{
			Rtt_LogException("ERROR: crypto.hmac() failed, OpenSSL does not provide this algorithm.\n");
			memset(digest, 0, kMaxDigestSize);
		}
	}
}; // namespace Rtt
