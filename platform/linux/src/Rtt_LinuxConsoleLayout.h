//////////////////////////////////////////////////////////////////////////////
//
// This file is part of the Corona game engine.
// For overview and more information on licensing please refer to README.md
// Home page: https://github.com/coronalabs/corona
// Contact: support@coronalabs.com
//
//////////////////////////////////////////////////////////////////////////////

#pragma once

#include "Rtt_LinuxConsoleLog.h"
#include <cstdint>
#include <deque>
#include <vector>

namespace Rtt
{
	// Wraps the lines of a log at a width, and knows which line is in which row. Rows count from the first line of the log.
	class ConsoleLayout
	{
	public:
		// Measures the lines that have come or grown since the last call, or all of them for a new width.
		void Update(const ConsoleLog& log, float width);

		uint64_t NumRows() const { return fRowEnds.empty() ? 0 : fRowEnds.back() - fNumRemovedRows; }
		uint64_t GetLineAt(uint64_t row) const;
		uint64_t GetFirstRow(uint64_t line) const;
		uint64_t GetRow(const ConsoleLog& log, const ConsolePosition& position) const;
		ConsolePosition GetRowStart(const ConsoleLog& log, uint64_t row) const;

		// The offsets at which the rows of a line start.
		std::vector<size_t> GetRowStarts(const ConsoleLine& line) const;

		float GetWidth() const { return fWidth; }
		uint64_t FirstLine() const { return fFirstLine; }

	private:
		// The row after each line, counted from the first line that was ever measured.
		std::deque<uint64_t> fRowEnds;
		uint64_t fNumRemovedRows = 0;
		uint64_t fFirstLine = 0;
		float fWidth = 0;
	};
}
