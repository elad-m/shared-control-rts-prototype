/*
**	Command & Conquer Generals Zero Hour(tm)
**
**	This program is free software: you can redistribute it and/or modify
**	it under the terms of the GNU General Public License as published by
**	the Free Software Foundation, either version 3 of the License, or
**	(at your option) any later version.
**
**	This program is distributed in the hope that it will be useful,
**	but WITHOUT ANY WARRANTY; without even the implied warranty of
**	MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
**	GNU General Public License for more details.
**
**	You should have received a copy of the GNU General Public License
**	along with this program.  If not, see <http://www.gnu.org/licenses/>.
*/

// TheSuperHackers @feature Feature tests: ready-made situations played on an empty arena, one after
// another. Each case spawns its units, freezes, says what to expect, gives the order and measures the
// outcome. Only in builds with RTS_FEATURE_TESTS, and only with -featureTest on the command line.

#pragma once

#ifdef RTS_FEATURE_TESTS

#include "Common/MessageStream.h"

class FeatureTestTranslator : public GameMessageTranslator
{
public:
	virtual GameMessageDisposition translateGameMessage(const GameMessage *msg) override;
	virtual ~FeatureTestTranslator() override { }
};

namespace FeatureTest
{
	void configure(const char *directory);	///< Directory with arena.map and cases.txt; results are written there too.
	void setUnattended();										///< Play every case without waiting for anyone, then quit.
	Bool isActive();
	AsciiString getMapPath();

	void updateLogic();											///< Once per logic frame.
	void draw();														///< Panel and ground marks.
	Bool handleKey(Int key, Int state);			///< A key went down. True if it was used.
	Bool isTyping();												///< The player is writing a comment.
}

#endif // RTS_FEATURE_TESTS
