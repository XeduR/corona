//////////////////////////////////////////////////////////////////////////////
//
// This file is part of the Solar2D game engine.
// For overview and more information on licensing please refer to README.md
// Home page: https://github.com/coronalabs/corona
// Contact: support@Solar2D.com
//
//////////////////////////////////////////////////////////////////////////////

#include "Rtt_LinuxExeResources.h"

#include <algorithm>
#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <map>
#include <set>
#include <stdexcept>
#include <tuple>
#include <vector>

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace Rtt
{
	namespace
	{
		typedef std::vector<uint8_t> Bytes;

		const uint32_t kIconType = 3;
		const uint32_t kGroupIconType = 14;
		const uint32_t kVersionType = 16;
		const uint32_t kLanguageEnglishUS = 0x0409;

		const size_t kSectionHeaderSize = 40;
		const size_t kDebugEntrySize = 28;
		const size_t kFixedFileInfoSize = 52;

		// Windows cannot load a larger image.
		const uint64_t kMaxImageSize = 0x7FFFFFFF;
		const uint64_t kMaxIconFileSize = 64 * 1024 * 1024;

		enum DirectoryIndex
		{
			kResourceDirectory = 2,
			kSecurityDirectory = 4,
			kRelocationDirectory = 5,
			kDebugDirectory = 6
		};

		[[noreturn]] void Fail(const std::string &message)
		{
			throw std::runtime_error(message);
		}

		void CheckRange(const Bytes &bytes, uint64_t offset, uint64_t size)
		{
			if (offset > bytes.size() || size > bytes.size() - offset)
			{
				Fail("The file is damaged: it refers to data beyond its end.");
			}
		}

		uint16_t Get16(const Bytes &bytes, uint64_t offset)
		{
			CheckRange(bytes, offset, 2);
			return (uint16_t)(bytes[offset] | (bytes[offset + 1] << 8));
		}

		uint32_t Get32(const Bytes &bytes, uint64_t offset)
		{
			return Get16(bytes, offset) | ((uint32_t)Get16(bytes, offset + 2) << 16);
		}

		void Put16(Bytes &bytes, uint64_t offset, uint32_t value)
		{
			CheckRange(bytes, offset, 2);
			bytes[offset] = (uint8_t)value;
			bytes[offset + 1] = (uint8_t)(value >> 8);
		}

		void Put32(Bytes &bytes, uint64_t offset, uint32_t value)
		{
			Put16(bytes, offset, value);
			Put16(bytes, offset + 2, value >> 16);
		}

		void Append16(Bytes &bytes, uint32_t value)
		{
			bytes.push_back((uint8_t)value);
			bytes.push_back((uint8_t)(value >> 8));
		}

		void Append32(Bytes &bytes, uint32_t value)
		{
			Append16(bytes, value);
			Append16(bytes, value >> 16);
		}

		void AppendBytes(Bytes &bytes, const Bytes &other)
		{
			bytes.insert(bytes.end(), other.begin(), other.end());
		}

		void AppendText(Bytes &bytes, const std::u16string &text)
		{
			for (char16_t unit : text)
			{
				Append16(bytes, unit);
			}
		}

		Bytes Slice(const Bytes &bytes, uint64_t offset, uint64_t size)
		{
			CheckRange(bytes, offset, size);
			return Bytes(bytes.begin() + offset, bytes.begin() + offset + size);
		}

		uint64_t AlignUp(uint64_t value, uint64_t alignment)
		{
			return (value + alignment - 1) / alignment * alignment;
		}

		void PadTo(Bytes &bytes, uint64_t alignment)
		{
			bytes.resize(AlignUp(bytes.size(), alignment), 0);
		}

		bool IsPowerOfTwo(uint32_t value)
		{
			return value != 0 && (value & (value - 1)) == 0;
		}

		// Invalid input becomes U+FFFD, as in the Windows conversion.
		std::u16string ToUTF16(const char *utf8)
		{
			std::u16string result;
			const uint8_t *next = (const uint8_t *)(utf8 ? utf8 : "");

			while (*next)
			{
				uint32_t lead = *next++;
				if (lead < 0x80)
				{
					result.push_back((char16_t)lead);
					continue;
				}

				int trailCount = 0;
				uint32_t codePoint = 0xFFFD;
				uint8_t minTrail = 0x80;
				uint8_t maxTrail = 0xBF;

				if (lead >= 0xC2 && lead <= 0xDF)
				{
					trailCount = 1;
					codePoint = lead & 0x1F;
				}
				else if (lead >= 0xE0 && lead <= 0xEF)
				{
					trailCount = 2;
					codePoint = lead & 0x0F;
					minTrail = (lead == 0xE0) ? 0xA0 : 0x80;
					maxTrail = (lead == 0xED) ? 0x9F : 0xBF;
				}
				else if (lead >= 0xF0 && lead <= 0xF4)
				{
					trailCount = 3;
					codePoint = lead & 0x07;
					minTrail = (lead == 0xF0) ? 0x90 : 0x80;
					maxTrail = (lead == 0xF4) ? 0x8F : 0xBF;
				}

				for (; trailCount > 0; trailCount--)
				{
					if (*next < minTrail || *next > maxTrail)
					{
						codePoint = 0xFFFD;
						break;
					}

					codePoint = (codePoint << 6) | (*next++ & 0x3F);
					minTrail = 0x80;
					maxTrail = 0xBF;
				}

				if (codePoint >= 0x10000)
				{
					codePoint -= 0x10000;
					result.push_back((char16_t)(0xD800 + (codePoint >> 10)));
					result.push_back((char16_t)(0xDC00 + (codePoint & 0x3FF)));
				}
				else
				{
					result.push_back((char16_t)codePoint);
				}
			}

			return result;
		}

		class FileDescriptor
		{
		public:
			explicit FileDescriptor(int descriptor) : fDescriptor(descriptor) {}

			~FileDescriptor()
			{
				if (fDescriptor >= 0)
				{
					close(fDescriptor);
				}
			}

			FileDescriptor(const FileDescriptor &) = delete;
			FileDescriptor &operator=(const FileDescriptor &) = delete;

			int Get() const { return fDescriptor; }

			int Release()
			{
				int descriptor = fDescriptor;
				fDescriptor = -1;
				return descriptor;
			}

		private:
			int fDescriptor;
		};

		[[noreturn]] void FailWithErrno(const std::string &action, const std::string &filePath)
		{
			std::string reason = strerror(errno);
			Fail(action + " \"" + filePath + "\": " + reason);
		}

		Bytes ReadFile(const std::string &filePath, uint64_t maxSize)
		{
			// Non-blocking, so that a named pipe does not hang the build.
			FileDescriptor file(open(filePath.c_str(), O_RDONLY | O_CLOEXEC | O_NONBLOCK));
			struct stat info;
			if (file.Get() < 0 || fstat(file.Get(), &info) != 0)
			{
				FailWithErrno("Cannot open", filePath);
			}
			if (!S_ISREG(info.st_mode))
			{
				Fail("\"" + filePath + "\" is not a file.");
			}
			if ((uint64_t)info.st_size > maxSize)
			{
				Fail("\"" + filePath + "\" is too large.");
			}

			Bytes bytes((size_t)info.st_size);
			size_t position = 0;
			while (position < bytes.size())
			{
				ssize_t count = read(file.Get(), bytes.data() + position, bytes.size() - position);
				if (count < 0 && errno == EINTR)
				{
					continue;
				}
				if (count < 0)
				{
					FailWithErrno("Cannot read", filePath);
				}
				if (count == 0)
				{
					Fail("\"" + filePath + "\" was changed while it was read.");
				}
				position += (size_t)count;
			}

			return bytes;
		}

		void ReplaceFile(const std::string &filePath, const Bytes &bytes)
		{
			struct stat info;
			if (stat(filePath.c_str(), &info) != 0)
			{
				FailWithErrno("Cannot open", filePath);
			}

			std::string temporaryPath = filePath + ".XXXXXX";
			FileDescriptor file(mkstemp(&temporaryPath[0]));
			if (file.Get() < 0)
			{
				FailWithErrno("Cannot create a temporary file for", filePath);
			}

			try
			{
				size_t position = 0;
				while (position < bytes.size())
				{
					ssize_t count = write(file.Get(), bytes.data() + position, bytes.size() - position);
					if (count < 0 && errno != EINTR)
					{
						FailWithErrno("Cannot write", temporaryPath);
					}
					position += (count > 0) ? (size_t)count : 0;
				}

				if (fchmod(file.Get(), info.st_mode & 07777) != 0 || fsync(file.Get()) != 0 || close(file.Release()) != 0)
				{
					FailWithErrno("Cannot write", temporaryPath);
				}
				if (rename(temporaryPath.c_str(), filePath.c_str()) != 0)
				{
					FailWithErrno("Cannot replace", filePath);
				}
			}
			catch (...)
			{
				unlink(temporaryPath.c_str());
				throw;
			}
		}

		// A type, name or language in the resource directory.
		struct ResourceKey
		{
			ResourceKey(uint32_t resourceId) : isNumber(true), id(resourceId) {}
			ResourceKey(const std::u16string &resourceName) : isNumber(false), name(resourceName), id(0) {}

			// Windows searches the directory in this order: names first, then numbers, both ascending.
			bool operator<(const ResourceKey &other) const
			{
				return std::tie(isNumber, name, id) < std::tie(other.isNumber, other.name, other.id);
			}

			bool isNumber;
			std::u16string name;
			uint32_t id;
		};

		struct ResourceData
		{
			Bytes bytes;
			uint32_t codePage = 0;
		};

		typedef std::map<ResourceKey, ResourceData> ResourceLanguages;
		typedef std::map<ResourceKey, ResourceLanguages> ResourceNames;
		typedef std::map<ResourceKey, ResourceNames> ResourceTree;

		class ResourceSectionWriter
		{
		public:
			explicit ResourceSectionWriter(const ResourceTree &tree) : fTree(tree) {}

			Bytes Write(uint32_t sectionAddress)
			{
				uint64_t directorySize = GetDirectorySize(fTree);
				uint64_t dataEntryCount = 0;
				for (const auto &type : fTree)
				{
					directorySize += GetDirectorySize(type.second);
					for (const auto &name : type.second)
					{
						directorySize += GetDirectorySize(name.second);
						dataEntryCount += name.second.size();
					}
				}

				fDirectories.assign(directorySize, 0);
				fDirectoryEnd = 0;
				fNamesOffset = directorySize + dataEntryCount * 16;

				// The three levels are written one after the other.
				uint64_t typeEntry = AddDirectory(fTree);
				std::vector<std::pair<uint64_t, const ResourceNames *>> nameDirectories;
				for (const auto &type : fTree)
				{
					nameDirectories.emplace_back(AddEntry(typeEntry, type.first), &type.second);
				}

				std::vector<std::pair<uint64_t, const ResourceLanguages *>> languageDirectories;
				for (const auto &directory : nameDirectories)
				{
					Put32(fDirectories, directory.first, (uint32_t)fDirectoryEnd | 0x80000000u);
					uint64_t nameEntry = AddDirectory(*directory.second);
					for (const auto &name : *directory.second)
					{
						languageDirectories.emplace_back(AddEntry(nameEntry, name.first), &name.second);
					}
				}

				std::vector<std::pair<uint64_t, const ResourceData *>> dataEntries;
				for (const auto &directory : languageDirectories)
				{
					Put32(fDirectories, directory.first, (uint32_t)fDirectoryEnd | 0x80000000u);
					uint64_t languageEntry = AddDirectory(*directory.second);
					for (const auto &language : *directory.second)
					{
						dataEntries.emplace_back(AddEntry(languageEntry, language.first), &language.second);
					}
				}

				PadTo(fNames, 8);
				uint64_t dataOffset = AlignUp(fNamesOffset + fNames.size(), 8);
				Bytes entries;
				Bytes data;
				for (const auto &entry : dataEntries)
				{
					Put32(fDirectories, entry.first, (uint32_t)(directorySize + entries.size()));

					Append32(entries, (uint32_t)(sectionAddress + dataOffset + data.size()));
					Append32(entries, (uint32_t)entry.second->bytes.size());
					Append32(entries, entry.second->codePage);
					Append32(entries, 0);

					AppendBytes(data, entry.second->bytes);
					PadTo(data, 8);
				}

				Bytes section = fDirectories;
				AppendBytes(section, entries);
				AppendBytes(section, fNames);
				section.resize(dataOffset, 0);
				AppendBytes(section, data);
				return section;
			}

		private:
			template <typename Directory>
			static uint64_t GetDirectorySize(const Directory &directory)
			{
				return 16 + directory.size() * 8;
			}

			// Returns the offset of the directory's first entry.
			template <typename Directory>
			uint64_t AddDirectory(const Directory &directory)
			{
				uint32_t nameCount = 0;
				uint32_t numberCount = 0;
				for (const auto &entry : directory)
				{
					(entry.first.isNumber ? numberCount : nameCount)++;
				}
				if (nameCount > 0xFFFF || numberCount > 0xFFFF)
				{
					Fail("The EXE has too many resources.");
				}

				uint64_t offset = fDirectoryEnd;
				Put16(fDirectories, offset + 12, nameCount);
				Put16(fDirectories, offset + 14, numberCount);
				fDirectoryEnd += GetDirectorySize(directory);
				return offset + 16;
			}

			// Moves on to the next entry and returns the offset of this one's data field.
			uint64_t AddEntry(uint64_t &entryOffset, const ResourceKey &key)
			{
				uint32_t name = key.id;
				if (!key.isNumber)
				{
					name = (uint32_t)(fNamesOffset + fNames.size()) | 0x80000000u;
					Append16(fNames, (uint32_t)key.name.size());
					AppendText(fNames, key.name);
				}

				Put32(fDirectories, entryOffset, name);
				entryOffset += 8;
				return entryOffset - 4;
			}

			const ResourceTree &fTree;
			Bytes fDirectories;
			Bytes fNames;
			uint64_t fDirectoryEnd = 0;
			uint64_t fNamesOffset = 0;
		};

		class PeFile
		{
		public:
			explicit PeFile(const Bytes &bytes) : fBytes(bytes)
			{
				if (fBytes.size() < 0x40 || Get16(fBytes, 0) != 0x5A4D)
				{
					Fail("The file is not a Windows EXE file.");
				}

				fHeader = Get32(fBytes, 0x3C);
				if (Get32(fBytes, fHeader) != 0x00004550)
				{
					Fail("The file is not a Windows EXE file.");
				}

				ReadOptionalHeader();
				ReadSections();
			}

			const Bytes &GetBytes() const { return fBytes; }

			ResourceTree ReadResources() const
			{
				ResourceTree tree;
				uint32_t address = GetDirectoryAddress(kResourceDirectory);
				if (address == 0)
				{
					return tree;
				}

				ResourceReader reader;
				reader.base = GetFileOffset(address, 16);
				reader.end = reader.base;
				for (const Section &section : fSections)
				{
					uint64_t sectionEnd = (uint64_t)section.rawOffset + section.rawSize;
					if (reader.base >= section.rawOffset && reader.base < sectionEnd)
					{
						reader.end = sectionEnd;
					}
				}

				for (const ResourceEntry &type : ReadDirectory(reader, 0, true))
				{
					ResourceNames names;
					for (const ResourceEntry &name : ReadDirectory(reader, type.offset, true))
					{
						ResourceLanguages languages;
						for (const ResourceEntry &language : ReadDirectory(reader, name.offset, false))
						{
							AddUnique(languages, language.key, ReadData(reader, language.offset));
						}
						AddUnique(names, name.key, std::move(languages));
					}
					AddUnique(tree, type.key, std::move(names));
				}

				return tree;
			}

			void WriteResources(const ResourceTree &tree)
			{
				uint64_t initializedSize = GetInitializedSize();
				uint64_t size = ResourceSectionWriter(tree).Write(0).size();
				if (size + fBytes.size() > kMaxImageSize)
				{
					Fail("The EXE would be too large with the new resources.");
				}

				size_t index = FindResourceSection();
				if (index < fSections.size() && !MakeRoom(index, size))
				{
					RemoveSectionData(index);
					index = fSections.size();
				}
				if (index == fSections.size())
				{
					AddResourceSection(size);
				}

				Section &section = fSections[index];
				Bytes data = ResourceSectionWriter(tree).Write(section.address);
				PadTo(data, fFileAlignment);
				uint32_t rawSize = (uint32_t)data.size();
				ReplaceBytes(section.rawOffset, section.rawSize, data);
				section.rawSize = rawSize;

				SetDirectory(kResourceDirectory, section.address, (uint32_t)size);
				WriteSections();

				const Section &last = fSections.back();
				uint64_t imageSize = AlignUp((uint64_t)last.address + last.size, fSectionAlignment);
				if (imageSize > kMaxImageSize)
				{
					Fail("The EXE would be too large with the new resources.");
				}
				Put32(fBytes, fOptionalHeader + 56, (uint32_t)imageSize);

				uint32_t declaredSize = Get32(fBytes, fOptionalHeader + 8);
				Put32(fBytes, fOptionalHeader + 8, (uint32_t)(declaredSize + GetInitializedSize() - initializedSize));
			}

			bool RemoveSignature()
			{
				if (fDirectoryCount <= kSecurityDirectory)
				{
					return false;
				}

				// This directory holds a file offset, unlike the others.
				uint32_t offset = GetDirectoryAddress(kSecurityDirectory);
				uint32_t size = Get32(fBytes, GetDirectoryOffset(kSecurityDirectory) + 4);
				if (offset == 0 || size == 0)
				{
					return false;
				}

				CheckRange(fBytes, offset, size);
				if (offset < GetRawEnd())
				{
					Fail("The EXE is damaged: its digital signature overlaps its other data.");
				}

				SetDirectory(kSecurityDirectory, 0, 0);
				ReplaceBytes(offset, size, Bytes());
				WriteSections();
				return true;
			}

			void UpdateChecksum()
			{
				size_t checksumOffset = fOptionalHeader + 64;
				Put32(fBytes, checksumOffset, 0);

				uint32_t sum = 0;
				for (size_t offset = 0; offset < fBytes.size(); offset += 2)
				{
					uint32_t high = (offset + 1 < fBytes.size()) ? fBytes[offset + 1] : 0;
					sum += fBytes[offset] | (high << 8);
					sum = (sum & 0xFFFF) + (sum >> 16);
				}

				Put32(fBytes, checksumOffset, (uint32_t)(sum + fBytes.size()));
			}

		private:
			struct Section
			{
				uint64_t headerOffset;
				uint32_t size;
				uint32_t address;
				uint32_t rawSize;
				uint32_t rawOffset;
				uint32_t flags;

				bool Contains(uint32_t other) const { return other >= address && other - address < size; }
			};

			struct ResourceReader
			{
				uint64_t base = 0;
				uint64_t end = 0;
				uint64_t entryCount = 0;
				uint64_t dataSize = 0;
			};

			struct ResourceEntry
			{
				ResourceKey key;
				uint32_t offset;
			};

			void ReadOptionalHeader()
			{
				fOptionalHeader = fHeader + 24;
				uint32_t optionalHeaderSize = Get16(fBytes, fHeader + 20);
				CheckRange(fBytes, fOptionalHeader, optionalHeaderSize);

				uint32_t magic = Get16(fBytes, fOptionalHeader);
				if (magic != 0x10B && magic != 0x20B)
				{
					Fail("The file is not a Windows EXE file.");
				}

				uint32_t directoriesOffset = (magic == 0x20B) ? 112 : 96;
				fDirectories = fOptionalHeader + directoriesOffset;
				fDirectoryCount = Get32(fBytes, fDirectories - 4);
				if (fDirectoryCount <= kResourceDirectory || fDirectoryCount > 0x1000 || directoriesOffset + fDirectoryCount * 8 > optionalHeaderSize)
				{
					Fail("The EXE has no valid resource directory entry.");
				}

				fSectionAlignment = Get32(fBytes, fOptionalHeader + 32);
				fFileAlignment = Get32(fBytes, fOptionalHeader + 36);
				if (!IsPowerOfTwo(fSectionAlignment) || !IsPowerOfTwo(fFileAlignment) || fFileAlignment < 512 || fFileAlignment > 65536 || fSectionAlignment < 4096 || fSectionAlignment < fFileAlignment)
				{
					Fail("The EXE has an unsupported section alignment.");
				}

				fSectionTable = fOptionalHeader + optionalHeaderSize;
				fHeadersSize = Get32(fBytes, fOptionalHeader + 60);
				CheckRange(fBytes, 0, fHeadersSize);
			}

			void ReadSections()
			{
				uint32_t sectionCount = Get16(fBytes, fHeader + 6);
				if (sectionCount == 0 || fSectionTable + sectionCount * kSectionHeaderSize > fHeadersSize)
				{
					Fail("The EXE has a damaged section table.");
				}

				uint64_t previousEnd = fHeadersSize;
				for (uint32_t index = 0; index < sectionCount; index++)
				{
					Section section;
					section.headerOffset = fSectionTable + index * kSectionHeaderSize;
					section.size = Get32(fBytes, section.headerOffset + 8);
					section.address = Get32(fBytes, section.headerOffset + 12);
					section.rawSize = Get32(fBytes, section.headerOffset + 16);
					section.rawOffset = Get32(fBytes, section.headerOffset + 20);
					section.flags = Get32(fBytes, section.headerOffset + 36);

					if (section.size == 0)
					{
						section.size = section.rawSize;
					}

					uint64_t end = (uint64_t)section.address + section.size;
					if (section.size == 0 || section.address % fSectionAlignment != 0 || section.address < previousEnd || end > kMaxImageSize)
					{
						Fail("The EXE has a damaged section table.");
					}

					previousEnd = end;
					fSections.push_back(section);
				}

				std::vector<Section> sorted;
				for (const Section &section : fSections)
				{
					if (section.rawSize > 0)
					{
						CheckRange(fBytes, section.rawOffset, section.rawSize);
						sorted.push_back(section);
					}
				}
				std::sort(sorted.begin(), sorted.end(), [](const Section &first, const Section &second) { return first.rawOffset < second.rawOffset; });

				uint64_t rawEnd = fHeadersSize;
				for (const Section &section : sorted)
				{
					// The data after a section keeps its alignment only when the sections before it have an aligned size.
					if (section.rawOffset < rawEnd || section.rawOffset % fFileAlignment != 0 || (&section != &sorted.back() && section.rawSize % fFileAlignment != 0))
					{
						Fail("The EXE has a damaged section table.");
					}
					rawEnd = (uint64_t)section.rawOffset + section.rawSize;
				}
			}

			void WriteSections()
			{
				Put16(fBytes, fHeader + 6, (uint32_t)fSections.size());
				for (const Section &section : fSections)
				{
					Put32(fBytes, section.headerOffset + 8, section.size);
					Put32(fBytes, section.headerOffset + 12, section.address);
					Put32(fBytes, section.headerOffset + 16, section.rawSize);
					Put32(fBytes, section.headerOffset + 20, section.rawOffset);
					Put32(fBytes, section.headerOffset + 36, section.flags);
				}
			}

			uint64_t GetDirectoryOffset(uint32_t index) const { return fDirectories + index * 8; }

			uint32_t GetDirectoryAddress(uint32_t index) const
			{
				return (index < fDirectoryCount) ? Get32(fBytes, GetDirectoryOffset(index)) : 0;
			}

			void SetDirectory(uint32_t index, uint32_t address, uint32_t size)
			{
				Put32(fBytes, GetDirectoryOffset(index), address);
				Put32(fBytes, GetDirectoryOffset(index) + 4, size);
			}

			uint64_t GetFileOffset(uint32_t address, uint64_t size) const
			{
				for (const Section &section : fSections)
				{
					uint64_t offset = (uint64_t)address - section.address;
					if (address >= section.address && offset <= section.rawSize && size <= section.rawSize - offset)
					{
						return section.rawOffset + offset;
					}
				}
				Fail("The EXE is damaged: it refers to data outside its sections.");
			}

			uint64_t GetRawEnd() const
			{
				uint64_t end = fHeadersSize;
				for (const Section &section : fSections)
				{
					if (section.rawSize > 0)
					{
						end = std::max(end, (uint64_t)section.rawOffset + section.rawSize);
					}
				}
				return end;
			}

			uint64_t GetInitializedSize() const
			{
				uint64_t size = 0;
				for (const Section &section : fSections)
				{
					size += (section.flags & kInitializedDataFlag) ? section.rawSize : 0;
				}
				return size;
			}

			template <typename Map, typename Value>
			static void AddUnique(Map &map, const ResourceKey &key, Value &&value)
			{
				if (!map.emplace(key, std::forward<Value>(value)).second)
				{
					Fail("The EXE has a damaged resource directory: two resources have the same name.");
				}
			}

			uint64_t GetResourceOffset(const ResourceReader &reader, uint64_t offset, uint64_t size) const
			{
				if (reader.base + offset + size > reader.end)
				{
					Fail("The EXE has a damaged resource directory: it refers to data outside its section.");
				}
				return reader.base + offset;
			}

			std::vector<ResourceEntry> ReadDirectory(ResourceReader &reader, uint32_t directoryOffset, bool hasSubdirectories) const
			{
				uint64_t header = GetResourceOffset(reader, directoryOffset, 16);
				uint32_t count = (uint32_t)Get16(fBytes, header + 12) + Get16(fBytes, header + 14);
				uint64_t entryOffset = GetResourceOffset(reader, (uint64_t)directoryOffset + 16, count * 8ull);

				// Entries that share a directory could otherwise multiply without an end.
				reader.entryCount += count;
				if (reader.entryCount > (reader.end - reader.base) / 8)
				{
					Fail("The EXE has a damaged resource directory: it has more entries than fit in its section.");
				}

				std::vector<ResourceEntry> entries;
				for (uint32_t index = 0; index < count; index++, entryOffset += 8)
				{
					uint32_t name = Get32(fBytes, entryOffset);
					uint32_t offset = Get32(fBytes, entryOffset + 4);
					if (((offset & 0x80000000u) != 0) != hasSubdirectories)
					{
						Fail("The EXE has a damaged resource directory: it does not have the three levels type, name and language.");
					}

					ResourceKey key(name);
					if (name & 0x80000000u)
					{
						uint32_t nameOffset = name & 0x7FFFFFFFu;
						uint32_t length = Get16(fBytes, GetResourceOffset(reader, nameOffset, 2));
						uint64_t text = GetResourceOffset(reader, (uint64_t)nameOffset + 2, length * 2ull);

						std::u16string keyName;
						for (uint32_t position = 0; position < length; position++)
						{
							keyName.push_back((char16_t)Get16(fBytes, text + position * 2));
						}
						key = ResourceKey(keyName);

						reader.dataSize += length * 2ull;
						CheckResourceSize(reader);
					}

					entries.push_back({ key, offset & 0x7FFFFFFFu });
				}
				return entries;
			}

			ResourceData ReadData(ResourceReader &reader, uint32_t entryOffset) const
			{
				uint64_t entry = GetResourceOffset(reader, entryOffset, 16);
				uint32_t size = Get32(fBytes, entry + 4);
				uint64_t offset = (size > 0) ? GetFileOffset(Get32(fBytes, entry), size) : 0;
				reader.dataSize += size;
				CheckResourceSize(reader);

				ResourceData data;
				data.bytes = Slice(fBytes, offset, size);
				data.codePage = Get32(fBytes, entry + 8);
				return data;
			}

			void CheckResourceSize(const ResourceReader &reader) const
			{
				if (reader.dataSize > fBytes.size())
				{
					Fail("The EXE has a damaged resource directory: its resources overlap.");
				}
			}

			// Returns the number of sections when no section holds the resources and nothing else.
			size_t FindResourceSection() const
			{
				uint32_t resourceAddress = GetDirectoryAddress(kResourceDirectory);
				for (size_t index = 0; index < fSections.size(); index++)
				{
					const Section &section = fSections[index];
					if (resourceAddress == section.address && section.rawSize > 0 && HoldsOnly(section, kResourceDirectory))
					{
						return index;
					}
				}
				return fSections.size();
			}

			bool HoldsOnly(const Section &section, uint32_t directoryIndex) const
			{
				uint32_t entryPoint = Get32(fBytes, fOptionalHeader + 16);
				if ((section.flags & (kCodeFlag | kExecuteFlag)) || section.Contains(entryPoint))
				{
					return false;
				}

				for (uint32_t index = 0; index < fDirectoryCount; index++)
				{
					uint32_t address = GetDirectoryAddress(index);
					if (index != directoryIndex && index != kSecurityDirectory && address != 0 && section.Contains(address))
					{
						return false;
					}
				}
				return true;
			}

			// Windows requires sections without gaps, so the one after the resources has to follow their new end.
			bool MakeRoom(size_t index, uint64_t size)
			{
				Section &section = fSections[index];
				if (index + 1 == fSections.size())
				{
					section.size = (uint32_t)size;
					return true;
				}

				Section &next = fSections[index + 1];
				uint32_t relocationAddress = GetDirectoryAddress(kRelocationDirectory);
				bool canMoveNext = index + 2 == fSections.size() && next.Contains(relocationAddress) && HoldsOnly(next, kRelocationDirectory);
				if (canMoveNext)
				{
					uint64_t nextAddress = AlignUp(section.address + size, fSectionAlignment);
					if (nextAddress + next.size > kMaxImageSize)
					{
						Fail("The EXE would be too large with the new resources.");
					}

					Put32(fBytes, GetDirectoryOffset(kRelocationDirectory), (uint32_t)(relocationAddress - next.address + nextAddress));
					next.address = (uint32_t)nextAddress;
					section.size = (uint32_t)size;
					return true;
				}

				uint32_t available = next.address - section.address;
				if (size > available)
				{
					return false;
				}

				section.size = (AlignUp(size, fSectionAlignment) < available) ? available : (uint32_t)size;
				return true;
			}

			// The section stays as reserved address space, because the sections after it cannot move.
			void RemoveSectionData(size_t index)
			{
				Section &section = fSections[index];
				ReplaceBytes(section.rawOffset, section.rawSize, Bytes());
				section.rawOffset = 0;
				section.rawSize = 0;
				memcpy(&fBytes[section.headerOffset], ".oldrsrc", 8);
			}

			void AddResourceSection(uint64_t size)
			{
				uint64_t headerOffset = fSectionTable + fSections.size() * kSectionHeaderSize;
				uint64_t headerEnd = headerOffset + kSectionHeaderSize;
				if (headerEnd > fHeadersSize || std::any_of(fBytes.begin() + headerOffset, fBytes.begin() + headerEnd, [](uint8_t value) { return value != 0; }))
				{
					Fail("The EXE has no room for another section header.");
				}

				const Section &last = fSections.back();
				uint64_t address = AlignUp((uint64_t)last.address + last.size, fSectionAlignment);
				if (address + size > kMaxImageSize)
				{
					Fail("The EXE would be too large with the new resources.");
				}

				uint64_t rawEnd = GetRawEnd();
				uint64_t rawOffset = AlignUp(rawEnd, fFileAlignment);
				ReplaceBytes(rawEnd, 0, Bytes(rawOffset - rawEnd, 0));

				Section section;
				section.headerOffset = headerOffset;
				section.size = (uint32_t)size;
				section.address = (uint32_t)address;
				section.rawSize = 0;
				section.rawOffset = (uint32_t)rawOffset;
				section.flags = kInitializedDataFlag | kReadFlag;
				fSections.push_back(section);
				memcpy(&fBytes[headerOffset], ".rsrc\0\0\0", 8);
			}

			// Replaces a part of the file and corrects every file offset that points behind it.
			void ReplaceBytes(uint64_t offset, uint64_t oldSize, const Bytes &data)
			{
				uint64_t oldEnd = offset + oldSize;
				uint32_t change = (uint32_t)(data.size() - oldSize);

				auto moveOffset = [this, oldEnd, change](uint64_t fieldOffset)
				{
					uint32_t value = Get32(fBytes, fieldOffset);
					if (value != 0 && value >= oldEnd)
					{
						Put32(fBytes, fieldOffset, value + change);
					}
				};

				// COFF symbols, written by MinGW.
				moveOffset(fHeader + 12);

				if (GetDirectoryAddress(kDebugDirectory) != 0)
				{
					uint32_t size = Get32(fBytes, GetDirectoryOffset(kDebugDirectory) + 4);
					uint64_t entries = GetFileOffset(GetDirectoryAddress(kDebugDirectory), size);
					for (uint32_t position = 0; position + kDebugEntrySize <= size; position += kDebugEntrySize)
					{
						moveOffset(entries + position + 24);
					}
				}

				for (Section &section : fSections)
				{
					// Relocations and line numbers of the section.
					moveOffset(section.headerOffset + 24);
					moveOffset(section.headerOffset + 28);

					if (section.rawSize > 0 && section.rawOffset >= oldEnd)
					{
						section.rawOffset += change;
					}
				}

				Bytes result;
				result.reserve(fBytes.size() - oldSize + data.size());
				result.insert(result.end(), fBytes.begin(), fBytes.begin() + offset);
				AppendBytes(result, data);
				result.insert(result.end(), fBytes.begin() + oldEnd, fBytes.end());
				fBytes.swap(result);
			}

			static const uint32_t kCodeFlag = 0x00000020;
			static const uint32_t kInitializedDataFlag = 0x00000040;
			static const uint32_t kExecuteFlag = 0x20000000;
			static const uint32_t kReadFlag = 0x40000000;

			Bytes fBytes;
			uint64_t fHeader = 0;
			uint64_t fOptionalHeader = 0;
			uint64_t fDirectories = 0;
			uint32_t fDirectoryCount = 0;
			uint32_t fSectionAlignment = 0;
			uint32_t fFileAlignment = 0;
			uint64_t fSectionTable = 0;
			uint64_t fHeadersSize = 0;
			std::vector<Section> fSections;
		};

		struct Icon
		{
			// The eight bytes that .ico files and icon groups have in common: size, colours, planes and bit count.
			Bytes description;
			Bytes image;
		};

		uint32_t GetBigEndian32(const Bytes &bytes, uint64_t offset)
		{
			CheckRange(bytes, offset, 4);
			return ((uint32_t)bytes[offset] << 24) | ((uint32_t)bytes[offset + 1] << 16) | ((uint32_t)bytes[offset + 2] << 8) | bytes[offset + 3];
		}

		bool IsPng(const Bytes &image)
		{
			const uint8_t signature[] = { 0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n' };
			return image.size() >= sizeof(signature) && memcmp(image.data(), signature, sizeof(signature)) == 0;
		}

		bool IsValidPng(const Bytes &image)
		{
			uint64_t offset = 8;
			bool isFirst = true;
			while (offset + 12 <= image.size())
			{
				uint64_t length = GetBigEndian32(image, offset);
				uint32_t type = GetBigEndian32(image, offset + 4);
				if (length > image.size() - offset - 12)
				{
					return false;
				}

				bool isHeader = (type == 0x49484452);
				if (isFirst && (!isHeader || length != 13 || GetBigEndian32(image, offset + 8) == 0 || GetBigEndian32(image, offset + 12) == 0))
				{
					return false;
				}
				if (type == 0x49454E44)
				{
					return true;
				}

				isFirst = false;
				offset += 12 + length;
			}
			return false;
		}

		bool IsValidBitmap(const Bytes &image)
		{
			if (image.size() < 40)
			{
				return false;
			}

			uint32_t headerSize = Get32(image, 0);
			uint32_t width = Get32(image, 4);
			uint32_t doubleHeight = Get32(image, 8);
			uint32_t bitCount = Get16(image, 14);
			uint32_t compression = Get32(image, 16);
			uint32_t colorCount = Get32(image, 32);

			bool hasPalette = bitCount == 1 || bitCount == 4 || bitCount == 8;
			bool isDirect = bitCount == 16 || bitCount == 24 || bitCount == 32;
			if (headerSize < 40 || width == 0 || width > 0x4000 || doubleHeight < 2 || doubleHeight > 0x8000 || (!hasPalette && !isDirect) || colorCount > 256)
			{
				return false;
			}
			if (compression != 0 && !(compression == 3 && (bitCount == 16 || bitCount == 32)))
			{
				return false;
			}

			uint64_t paletteSize = (hasPalette && colorCount == 0) ? (1u << bitCount) : colorCount;
			uint64_t maskSize = (compression == 3 && headerSize == 40) ? 12 : 0;
			uint64_t rowSize = AlignUp((uint64_t)width * bitCount, 32) / 8;
			return headerSize + maskSize + paletteSize * 4 + rowSize * (doubleHeight / 2) <= image.size();
		}

		std::vector<Icon> ReadIcons(const std::string &filePath)
		{
			Bytes file = ReadFile(filePath, kMaxIconFileSize);
			std::string subject = "The icon file \"" + filePath + "\"";

			if (file.size() < 6 || Get16(file, 0) != 0 || Get16(file, 2) != 1)
			{
				Fail(subject + " is not a Windows .ico file.");
			}

			uint32_t count = Get16(file, 4);
			if (count == 0)
			{
				Fail(subject + " has no images.");
			}
			if (6 + count * 16ull > file.size())
			{
				Fail(subject + " is damaged: its list of images is cut off.");
			}

			std::vector<Icon> icons;
			uint64_t totalSize = 0;
			for (uint32_t index = 0; index < count; index++)
			{
				uint64_t entry = 6 + index * 16ull;
				uint64_t size = Get32(file, entry + 8);
				uint64_t offset = Get32(file, entry + 12);
				std::string image = "image " + std::to_string(index + 1) + " of " + std::to_string(count);

				if (size == 0 || offset + size > file.size())
				{
					Fail(subject + " is damaged: " + image + " is cut off.");
				}

				totalSize += size;
				if (totalSize > kMaxIconFileSize)
				{
					Fail(subject + " is too large.");
				}

				Icon icon;
				icon.description = Slice(file, entry, 8);
				icon.image = Slice(file, offset, size);
				if (!(IsPng(icon.image) ? IsValidPng(icon.image) : IsValidBitmap(icon.image)))
				{
					Fail(subject + " is damaged: " + image + " is not a valid PNG or BMP image.");
				}
				icons.push_back(std::move(icon));
			}
			return icons;
		}

		std::set<uint32_t> GetGroupImageIds(const Bytes &group)
		{
			std::set<uint32_t> ids;
			if (group.size() >= 6)
			{
				uint32_t count = Get16(group, 4);
				for (uint64_t entry = 6; count > 0 && entry + 14 <= group.size(); entry += 14, count--)
				{
					ids.insert(Get16(group, entry + 12));
				}
			}
			return ids;
		}

		void ReplaceIcons(ResourceTree &tree, const std::vector<Icon> &icons)
		{
			// Explorer shows the group with the lowest number.
			ResourceNames &groups = tree[kGroupIconType];
			uint32_t groupId = 1;
			for (const auto &group : groups)
			{
				if (group.first.isNumber)
				{
					groupId = group.first.id;
					break;
				}
			}

			std::set<uint32_t> oldIds;
			auto oldGroup = groups[groupId].find(kLanguageEnglishUS);
			if (oldGroup != groups[groupId].end())
			{
				oldIds = GetGroupImageIds(oldGroup->second.bytes);
				groups[groupId].erase(oldGroup);
			}
			for (const auto &group : groups)
			{
				for (const auto &language : group.second)
				{
					for (uint32_t id : GetGroupImageIds(language.second.bytes))
					{
						oldIds.erase(id);
					}
				}
			}

			ResourceNames &images = tree[kIconType];
			for (uint32_t id : oldIds)
			{
				images.erase(id);
			}

			ResourceData group;
			Append16(group.bytes, 0);
			Append16(group.bytes, 1);
			Append16(group.bytes, (uint32_t)icons.size());

			uint32_t id = 1;
			for (const Icon &icon : icons)
			{
				while (images.count(id) > 0)
				{
					id++;
				}
				if (id > 0xFFFF)
				{
					Fail("The EXE has too many icons.");
				}

				AppendBytes(group.bytes, icon.description);
				Append32(group.bytes, (uint32_t)icon.image.size());
				Append16(group.bytes, id);
				images[id][kLanguageEnglishUS].bytes = icon.image;
			}
			groups[groupId][kLanguageEnglishUS] = group;
		}

		// The version resource is a tree of blocks: length, value length, type, key, value and child blocks.
		class VersionInfo
		{
		public:
			VersionInfo() : fFixedInfo(kFixedFileInfoSize, 0)
			{
				Put32(fFixedInfo, 0, 0xFEEF04BD);
				Put32(fFixedInfo, 4, 0x00010000);
				Put32(fFixedInfo, 24, 0x3F);
				Put32(fFixedInfo, 32, 0x00040004);
				Put32(fFixedInfo, 36, 1);

				Bytes language;
				Append16(language, kLanguageEnglishUS);
				Append16(language, 1200);
				Bytes translation = MakeBlock(0, language.size(), u"Translation", language);
				fOtherBlocks.push_back(MakeBlock(1, 0, u"VarFileInfo", translation));
			}

			explicit VersionInfo(const Bytes &data)
			{
				Block root = ReadBlock(data, 0, data.size());
				if (root.key != u"VS_VERSION_INFO" || root.valueLength < kFixedFileInfoSize || root.valueOffset + root.valueLength > root.end)
				{
					Fail("The EXE has damaged version information.");
				}
				fFixedInfo = Slice(data, root.valueOffset, kFixedFileInfoSize);

				for (const Block &child : ReadChildren(data, root, root.valueOffset + root.valueLength))
				{
					if (child.key != u"StringFileInfo")
					{
						Bytes bytes = Slice(data, child.offset, child.end - child.offset);
						PadTo(bytes, 4);
						fOtherBlocks.push_back(bytes);
						continue;
					}

					for (const Block &tableBlock : ReadChildren(data, child, child.valueOffset))
					{
						StringTable table;
						table.key = tableBlock.key;
						for (const Block &stringBlock : ReadChildren(data, tableBlock, tableBlock.valueOffset))
						{
							table.strings.emplace_back(stringBlock.key, ReadText(data, stringBlock));
						}
						fTables.push_back(table);
					}
				}
			}

			void SetString(const std::u16string &name, const std::u16string &value)
			{
				if (fTables.empty())
				{
					fTables.push_back({ u"040904b0", {} });
				}

				for (StringTable &table : fTables)
				{
					auto found = std::find_if(table.strings.begin(), table.strings.end(), [&name](const StringEntry &entry) { return entry.first == name; });
					if (found != table.strings.end())
					{
						found->second = value;
					}
					else
					{
						table.strings.emplace_back(name, value);
					}
				}

				// Fails here, where the caller knows which text is too long.
				Write();
			}

			void SetFileVersion(const uint16_t *parts) { SetFixedVersion(8, parts); }
			void SetProductVersion(const uint16_t *parts) { SetFixedVersion(16, parts); }

			Bytes Write() const
			{
				Bytes content = fFixedInfo;
				if (!fTables.empty())
				{
					Bytes tables;
					for (const StringTable &table : fTables)
					{
						Bytes strings;
						for (const StringEntry &entry : table.strings)
						{
							AppendBytes(strings, MakeStringBlock(entry));
						}
						AppendBytes(tables, MakeBlock(1, 0, table.key, strings, kLengthReduction));
					}
					AppendBytes(content, MakeBlock(1, 0, u"StringFileInfo", tables, kLengthReduction));
				}

				for (const Bytes &block : fOtherBlocks)
				{
					AppendBytes(content, block);
				}
				return MakeBlock(0, kFixedFileInfoSize, u"VS_VERSION_INFO", content);
			}

		private:
			typedef std::pair<std::u16string, std::u16string> StringEntry;

			struct StringTable
			{
				std::u16string key;
				std::vector<StringEntry> strings;
			};

			struct Block
			{
				uint64_t offset;
				uint64_t end;
				uint32_t valueLength;
				std::u16string key;
				uint64_t valueOffset;
			};

			static Block ReadBlock(const Bytes &data, uint64_t offset, uint64_t limit)
			{
				Block block;
				block.offset = offset;
				block.end = offset + Get16(data, offset);
				block.valueLength = Get16(data, offset + 2);

				uint64_t position = offset + 6;
				if (block.end < position + 2 || block.end > limit)
				{
					Fail("The EXE has damaged version information.");
				}
				for (;;)
				{
					if (position + 2 > block.end)
					{
						Fail("The EXE has damaged version information.");
					}

					char16_t unit = (char16_t)Get16(data, position);
					position += 2;
					if (unit == 0)
					{
						break;
					}
					block.key.push_back(unit);
				}

				block.valueOffset = AlignUp(position, 4);
				return block;
			}

			static std::vector<Block> ReadChildren(const Bytes &data, const Block &parent, uint64_t firstOffset)
			{
				std::vector<Block> children;
				uint64_t offset = AlignUp(firstOffset, 4);
				while (offset + 6 < parent.end && Get16(data, offset) != 0)
				{
					children.push_back(ReadBlock(data, offset, parent.end));
					offset = AlignUp(children.back().end, 4);
				}
				return children;
			}

			// Some tools store the value length in bytes and some in characters, so the block's end limits it.
			static std::u16string ReadText(const Bytes &data, const Block &block)
			{
				std::u16string text;
				uint64_t end = std::min(block.end, block.valueOffset + block.valueLength * (uint64_t)2);
				for (uint64_t offset = block.valueOffset; offset + 2 <= end; offset += 2)
				{
					text.push_back((char16_t)Get16(data, offset));
				}
				while (!text.empty() && text.back() == 0)
				{
					text.pop_back();
				}
				return text;
			}

			// The Windows packager writes string blocks and their parents two bytes shorter than they are.
			static const uint32_t kLengthReduction = 2;

			static Bytes MakeBlock(uint32_t type, size_t valueLength, const std::u16string &key, const Bytes &content, uint32_t lengthReduction = 0)
			{
				Bytes block;
				Append16(block, 0);
				Append16(block, (uint32_t)valueLength);
				Append16(block, type);
				AppendText(block, key);
				Append16(block, 0);
				PadTo(block, 4);
				AppendBytes(block, content);
				PadTo(block, 4);

				if (block.size() > 0xFFFF)
				{
					Fail("The version information is too long: Windows limits all its texts together to 64 KB.");
				}
				Put16(block, 0, (uint32_t)block.size() - lengthReduction);
				return block;
			}

			static Bytes MakeStringBlock(const StringEntry &entry)
			{
				Bytes value;
				AppendText(value, entry.second);
				Append16(value, 0);
				PadTo(value, 4);

				// The value length leaves out the last character, which is the terminator or its padding.
				return MakeBlock(1, value.size() / 2 - 1, entry.first, value, kLengthReduction);
			}

			void SetFixedVersion(uint64_t offset, const uint16_t *parts)
			{
				Put32(fFixedInfo, offset, ((uint32_t)parts[0] << 16) | parts[1]);
				Put32(fFixedInfo, offset + 4, ((uint32_t)parts[2] << 16) | parts[3]);
			}

			Bytes fFixedInfo;
			std::vector<StringTable> fTables;
			std::vector<Bytes> fOtherBlocks;
		};

		// Returns the version resource's name and its lowest language, or 1 and US English when there is none.
		std::pair<ResourceKey, ResourceKey> FindVersion(const ResourceTree &tree)
		{
			std::pair<ResourceKey, ResourceKey> result(1, kLanguageEnglishUS);
			auto versions = tree.find(kVersionType);
			bool wasFound = false;
			if (versions != tree.end())
			{
				for (const auto &name : versions->second)
				{
					for (const auto &language : name.second)
					{
						if (name.first.isNumber && (!wasFound || language.first < result.second))
						{
							result = std::make_pair(name.first, language.first);
							wasFound = true;
						}
					}
				}
			}
			return result;
		}

		// Reads up to four dotted numbers like the "%d.%d.%d.%d" format of scanf.
		void ParseVersion(const char *version, uint16_t *parts)
		{
			for (int index = 0; index < 4; index++)
			{
				char *end = nullptr;
				long long number = strtoll(version, &end, 10);
				if (end == version)
				{
					return;
				}

				parts[index] = (uint16_t)number;
				if (*end != '.')
				{
					return;
				}
				version = end + 1;
			}
		}
	}

	struct LinuxExeResources::State
	{
		State(const std::string &exeFilePath, const Bytes &bytes)
			: filePath(exeFilePath),
			  file(bytes),
			  resources(file.ReadResources()),
			  versionKey(FindVersion(resources))
		{
			auto versions = resources.find(kVersionType);
			if (versions != resources.end())
			{
				auto name = versions->second.find(versionKey.first);
				if (name != versions->second.end())
				{
					version = VersionInfo(name->second.at(versionKey.second).bytes);
				}
			}
		}

		std::string filePath;
		PeFile file;
		ResourceTree resources;
		std::pair<ResourceKey, ResourceKey> versionKey;
		VersionInfo version;
		bool hasNewVersion = false;
	};

	LinuxExeResources::LinuxExeResources()
	{
	}

	LinuxExeResources::~LinuxExeResources()
	{
	}

	template <typename Function>
	bool LinuxExeResources::Run(Function function)
	{
		fError.clear();
		try
		{
			function();
			return true;
		}
		catch (const std::exception &exception)
		{
			fError = exception.what();
			return false;
		}
	}

	bool LinuxExeResources::Load(const char *exeFilePath)
	{
		fWarning.clear();
		fState.reset();

		return Run([this, exeFilePath]()
		{
			if (!exeFilePath || !*exeFilePath)
			{
				Fail("No EXE file was given.");
			}
			fState = std::make_unique<State>(exeFilePath, ReadFile(exeFilePath, kMaxImageSize));
		});
	}

	bool LinuxExeResources::SetIcon(const char *icoFilePath)
	{
		return Run([this, icoFilePath]()
		{
			if (!fState)
			{
				Fail("No EXE file is loaded.");
			}
			if (!icoFilePath || !*icoFilePath)
			{
				Fail("No icon file was given.");
			}

			ResourceTree resources = fState->resources;
			ReplaceIcons(resources, ReadIcons(icoFilePath));
			fState->resources.swap(resources);
		});
	}

	bool LinuxExeResources::SetVersionString(const char *name, const char *value)
	{
		return Run([this, name, value]()
		{
			if (!fState)
			{
				Fail("No EXE file is loaded.");
			}
			if (!name || !*name)
			{
				Fail("A version text needs a name.");
			}

			VersionInfo version = fState->version;
			version.SetString(ToUTF16(name), ToUTF16(value));
			fState->version = version;
			fState->hasNewVersion = true;
		});
	}

	bool LinuxExeResources::SetProductVersion(uint16_t major, uint16_t minor, uint16_t build, uint16_t special)
	{
		return Run([this, major, minor, build, special]()
		{
			if (!fState)
			{
				Fail("No EXE file is loaded.");
			}

			const uint16_t parts[4] = { major, minor, build, special };
			fState->version.SetProductVersion(parts);
			fState->hasNewVersion = true;
		});
	}

	bool LinuxExeResources::SetFileVersion(uint16_t major, uint16_t minor, uint16_t build, uint16_t special)
	{
		return Run([this, major, minor, build, special]()
		{
			if (!fState)
			{
				Fail("No EXE file is loaded.");
			}

			const uint16_t parts[4] = { major, minor, build, special };
			fState->version.SetFileVersion(parts);
			fState->hasNewVersion = true;
		});
	}

	bool LinuxExeResources::SetVersion(const char *version)
	{
		return Run([this, version]()
		{
			if (!fState)
			{
				Fail("No EXE file is loaded.");
			}

			uint16_t parts[4] = { 0, 0, 0, 0 };
			ParseVersion(version ? version : "", parts);

			VersionInfo info = fState->version;
			info.SetString(u"ProductVersion", ToUTF16(version));
			info.SetString(u"FileVersion", ToUTF16(version));
			info.SetProductVersion(parts);
			info.SetFileVersion(parts);
			fState->version = info;
			fState->hasNewVersion = true;
		});
	}

	bool LinuxExeResources::Commit()
	{
		fWarning.clear();

		return Run([this]()
		{
			if (!fState)
			{
				Fail("No EXE file is loaded.");
			}

			ResourceTree resources = fState->resources;
			if (fState->hasNewVersion)
			{
				resources[kVersionType][fState->versionKey.first][fState->versionKey.second].bytes = fState->version.Write();
			}

			PeFile file = fState->file;
			bool wasSigned = file.RemoveSignature();
			file.WriteResources(resources);
			file.UpdateChecksum();

			ReplaceFile(fState->filePath, file.GetBytes());
			fState.reset();
			if (wasSigned)
			{
				fWarning = "The EXE's digital signature was removed, because it does not cover the new icon and version information.";
			}
		});
	}

	const char *LinuxExeResources::GetError() const
	{
		return fError.c_str();
	}

	const char *LinuxExeResources::GetWarning() const
	{
		return fWarning.c_str();
	}
}
