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

#include "PreRTS.h"

#ifdef RTS_FEATURE_TESTS

#include "GameLogic/FeatureTest.h"

#include "Common/FramePacer.h"
#include "Common/GameEngine.h"
#include "Common/Player.h"
#include "Common/PlayerList.h"
#include "Common/Team.h"
#include "Common/ThingFactory.h"
#include "Common/ThingTemplate.h"
#include "GameClient/Display.h"
#include "GameClient/DisplayString.h"
#include "GameClient/DisplayStringManager.h"
#include "GameClient/GameFont.h"
#include "GameClient/Keyboard.h"
#include "GameClient/KeyDefs.h"
#include "GameClient/View.h"
#include "GameLogic/AI.h"
#include "GameLogic/GameLogic.h"
#include "GameLogic/Module/AIUpdate.h"
#include "GameLogic/Module/BodyModule.h"
#include "GameLogic/Object.h"
#include "GameLogic/PartitionManager.h"
#include "GameLogic/TerrainLogic.h"
#include "GameLogic/Weapon.h"

#include <ctime>
#include <set>
#include <string>
#include <vector>

namespace
{
	enum Phase { PHASE_LOADING, PHASE_CLEAR, PHASE_SPAWN, PHASE_SETTLE, PHASE_FROZEN, PHASE_START, PHASE_RUN, PHASE_DONE, PHASE_FINISHED };

	const UnsignedInt SETTLE_FRAMES = 3;
	const UnsignedInt TIMEOUT_FRAMES = 110 * LOGICFRAMES_PER_SECOND;
	const UnsignedInt QUIET_FRAMES = 2 * LOGICFRAMES_PER_SECOND;	// everyone idle this long means it is over
	const Real RANGE_FRACTION = 0.88f;		// artillery must not get closer than this part of its own range
	const Real STOP_TOLERANCE = 30.0f;		// how far a unit may roll on
	const Real SPOT_MARGIN = 45.0f;				// how exactly the weapon range has to meet the red circle
	const Real PUSH_IN = 80.0f;						// a tank on artillery gets this close
	const size_t COMMENT_LENGTH = 600;
	const Real HOME_TOLERANCE = 60.0f;

	struct Spawn
	{
		Bool mine;
		std::string name;
		Real x, y;
		std::string role;		// mine: artillery or tank. enemy: target (has to die), left (has to survive), runner, soldier.
		Bool moves;					// enemies: drives off to moveX, moveY when the case starts
		Real moveX, moveY;
	};

	struct Case
	{
		std::string title;
		Bool manual;
		Bool fog;						// the player only sees what units see
		Coord3D spot;
		std::vector<Spawn> spawns;
		std::string todo;
		std::vector<std::string> expect;
	};

	struct Track
	{
		ObjectID id;
		std::string role;
		std::string name;
		Coord3D home;
		Real range;
		Real startDistance;			// to the nearest target, at the start
		Real closest;						// to the nearest living target
		Real progress;					// towards the spot, now
		Real maxProgress;
		Real progressAtKill;		// -1 until every near target is dead
		Real maxAfterKill;
		Real seenAt;						// progress when the player first saw the red circle, -1 if never
		Real startSpot, spotNow, spotAtKill;	// distance to the red circle
		Real targetNow;
		Real nearestSpot;
		Int reverseFrames;
		Int forwardFrames;
		UnsignedInt lastShot;		// before the order
		Real firedAt;						// progress at the first shot, -1 if it never fired
		Int deadAfter;					// enemies: frames after the order, -1 while alive
		Real deadAtProgress;		// enemies: how far my first unit was then
		Bool deadReturning;			// enemies: my first unit was already heading home
	};

	std::string s_directory;
	Bool s_unattended = FALSE;
	std::vector<Case> s_cases;
	Int s_current = 0;
	Phase s_phase = PHASE_LOADING;
	UnsignedInt s_phaseFrame = 0;
	UnsignedInt s_quietSince = 0;
	Coord3D s_lastLane;
	std::vector<Track> s_mine;
	std::vector<Track> s_enemies;
	std::vector<std::string> s_verdict;
	Bool s_passed = FALSE;
	Int s_passCount = 0;
	std::string s_error;
	std::vector<DisplayString *> s_lines;
	Bool s_revealed = FALSE;
	Bool s_typing = FALSE;
	Bool s_typingFail = FALSE;			// writing why the case failed, rather than a note
	Bool s_pausedBeforeTyping = FALSE;
	std::wstring s_comment;
	std::set<Int> s_usedKeys;			// went down here, so they must not come up elsewhere

	Real flatDistance(const Coord3D &a, const Coord3D &b)
	{
		return sqrt(sqr(a.x - b.x) + sqr(a.y - b.y));
	}

	std::string fileName(const char *name)
	{
		return s_directory + "\\" + name;
	}

	std::string number(Real value)
	{
		char buffer[32];
		snprintf(buffer, ARRAY_SIZE(buffer), "%d", REAL_TO_INT(value));
		return buffer;
	}

	void writeResult(const std::string &line)
	{
		FILE *f = fopen(fileName("results.txt").c_str(), "a");
		if (f)
		{
			fprintf(f, "%s\n", line.c_str());
			fclose(f);
		}
	}

	void setPhase(Phase phase)
	{
		s_phase = phase;
		s_phaseFrame = TheGameLogic->getFrame();
	}

	void pause(Bool paused)
	{
		if (!s_unattended)
			TheGameLogic->setGamePaused(paused, FALSE, FALSE);
	}

	// Lines of "keyword|field|field"; a case ends with "end".
	void loadCases()
	{
		FILE *f = fopen(fileName("cases.txt").c_str(), "r");
		if (f == nullptr)
		{
			s_error = "cases.txt was not found";
			return;
		}
		Case current;
		char buffer[512];
		while (fgets(buffer, ARRAY_SIZE(buffer), f))
		{
			std::vector<std::string> fields(1);
			for (const char *c = buffer; *c != 0 && *c != '\n' && *c != '\r'; ++c)
			{
				if (*c == '|')
					fields.push_back(std::string());
				else
					fields.back() += *c;
			}
			const std::string &key = fields[0];
			if (key == "case" && fields.size() >= 5)
			{
				current = Case();
				current.title = fields[1];
				current.manual = fields[2] == "manual";
				current.fog = FALSE;
				current.spot.set((Real)atof(fields[3].c_str()), (Real)atof(fields[4].c_str()), 0.0f);
			}
			else if ((key == "mine" || key == "enemy") && fields.size() >= 5)
			{
				Spawn spawn;
				spawn.mine = key == "mine";
				spawn.name = fields[1];
				spawn.x = (Real)atof(fields[2].c_str());
				spawn.y = (Real)atof(fields[3].c_str());
				spawn.role = fields[4];
				spawn.moves = fields.size() >= 7;
				spawn.moveX = spawn.moves ? (Real)atof(fields[5].c_str()) : 0.0f;
				spawn.moveY = spawn.moves ? (Real)atof(fields[6].c_str()) : 0.0f;
				current.spawns.push_back(spawn);
			}
			else if (key == "fog")
				current.fog = TRUE;
			else if (key == "do" && fields.size() >= 2)
				current.todo = fields[1];
			else if (key == "expect" && fields.size() >= 2)
				current.expect.push_back(fields[1]);
			else if (key == "end")
				s_cases.push_back(current);
		}
		fclose(f);
		if (s_cases.empty())
			s_error = "cases.txt has no cases";
	}

	Player *enemyPlayer()
	{
		return ThePlayerList->findPlayerWithNameKey(NAMEKEY("EnemyArmy"));
	}

	void clearArena()
	{
		Object *next;
		for (Object *obj = TheGameLogic->getFirstObject(); obj; obj = next)
		{
			next = obj->getNextObject();
			const Player *player = obj->getControllingPlayer();
			if (player == ThePlayerList->getLocalPlayer() || player == enemyPlayer())
				TheGameLogic->destroyObject(obj);
		}
		s_mine.clear();
		s_enemies.clear();
		s_verdict.clear();
		s_passed = FALSE;
		s_error.clear();
	}

	Real mainGunRange(const Object *obj)
	{
		const Weapon *weapon = obj->getWeaponInWeaponSlot(PRIMARY_WEAPON);
		// The same reach the slayer rule uses: edge to edge with a vehicle.
		return weapon ? weapon->getAttackRange(obj) + obj->getGeometryInfo().getBoundingCircleRadius() + 25.0f : 0.0f;
	}

	void spawnCase()
	{
		const Case &test = s_cases[s_current];
		const Int me = ThePlayerList->getLocalPlayer()->getPlayerIndex();
		if (test.fog && s_revealed)
			ThePartitionManager->undoRevealMapForPlayerPermanently(me);
		if (test.fog)
			ThePartitionManager->revealMapForPlayer(me);	// grey, as a match starts: known ground, unseen units
		else if (!s_revealed)
			ThePartitionManager->revealMapForPlayerPermanently(me);
		s_revealed = !test.fog;

		Coord3D middle;
		middle.zero();
		for (size_t i = 0; i < test.spawns.size(); ++i)
		{
			const Spawn &spawn = test.spawns[i];
			const ThingTemplate *thing = TheThingFactory->findTemplate(spawn.name.c_str(), FALSE);
			Player *player = spawn.mine ? ThePlayerList->getLocalPlayer() : enemyPlayer();
			Object *obj = (thing && player) ? TheThingFactory->newObject(thing, player->getDefaultTeam()) : nullptr;
			if (obj == nullptr)
			{
				s_error = "could not create " + spawn.name;
				continue;
			}
			Coord3D pos;
			pos.set(spawn.x, spawn.y, TheTerrainLogic->getGroundHeight(spawn.x, spawn.y));
			obj->setOrientation(spawn.mine ? 0.0f : PI);
			obj->setPosition(&pos);
			if (spawn.mine)
			{
				// Survive, so that every case gets to its end.
				obj->getBodyModule()->setIndestructible(TRUE);
			}
			else if (obj->getAI())
			{
				// The enemy stands there: the case is about what my units do.
				obj->getAI()->setAttitude(ATTITUDE_SLEEP);
			}

			Track track;
			track.id = obj->getID();
			track.role = spawn.role;
			track.name = spawn.name;
			track.home = pos;
			track.range = mainGunRange(obj);
			track.startDistance = track.closest = track.nearestSpot = track.targetNow = 1.0e6f;
			track.startSpot = track.spotNow = flatDistance(pos, test.spot);
			track.spotAtKill = -1.0f;
			track.progress = track.maxProgress = 0.0f;
			track.progressAtKill = -1.0f;
			track.maxAfterKill = 0.0f;
			track.seenAt = -1.0f;
			track.reverseFrames = track.forwardFrames = 0;
			track.lastShot = obj->getLastShotFiredFrame();
			track.firedAt = track.deadAtProgress = -1.0f;
			track.deadAfter = -1;
			track.deadReturning = FALSE;
			(spawn.mine ? s_mine : s_enemies).push_back(track);
			middle.x += pos.x / test.spawns.size();
			middle.y += pos.y / test.spawns.size();
		}
		// Far enough out to see home, target and spot together.
		if (!s_mine.empty())
			middle.x = (s_mine[0].home.x + test.spot.x) * 0.5f;
		TheTacticalView->setZoomLimited(FALSE);
		TheTacticalView->setZoom(1.2f);
		TheTacticalView->lookAt(&middle);
	}

	Real nearestTarget(const Object *obj)
	{
		Real best = 1.0e6f;
		for (size_t i = 0; i < s_enemies.size(); ++i)
		{
			Object *enemy = TheGameLogic->findObjectByID(s_enemies[i].id);
			if ((s_enemies[i].role != "target" && s_enemies[i].role != "runner") || enemy == nullptr || enemy->isEffectivelyDead())
				continue;
			best = min(best, (Real)sqrt(ThePartitionManager->getDistanceSquared(obj, enemy, FROM_BOUNDINGSPHERE_2D)));
		}
		return best;
	}

	Int livingWithRole(const char *role)
	{
		Int count = 0;
		for (size_t i = 0; i < s_enemies.size(); ++i)
		{
			Object *enemy = TheGameLogic->findObjectByID(s_enemies[i].id);
			if (s_enemies[i].role == role && enemy && !enemy->isEffectivelyDead())
				++count;
		}
		return count;
	}

	Bool hasRole(const char *role)
	{
		for (size_t i = 0; i < s_enemies.size(); ++i)
			if (s_enemies[i].role == role)
				return TRUE;
		return FALSE;
	}

	void startEnemies()
	{
		const Case &test = s_cases[s_current];
		size_t enemy = 0;
		for (size_t i = 0; i < test.spawns.size(); ++i)
		{
			const Spawn &spawn = test.spawns[i];
			if (spawn.mine || enemy >= s_enemies.size())
				continue;
			Object *obj = TheGameLogic->findObjectByID(s_enemies[enemy++].id);
			if (!spawn.moves || obj == nullptr || obj->getAI() == nullptr)
				continue;
			Coord3D to;
			to.set(spawn.moveX, spawn.moveY, TheTerrainLogic->getGroundHeight(spawn.moveX, spawn.moveY));
			obj->getAI()->aiMoveToPositionEvenIfSleeping(&to, CMD_FROM_SCRIPT);
		}
	}

	void giveOrder()
	{
		GameMessage *select = TheMessageStream->appendMessage(GameMessage::MSG_CREATE_SELECTED_GROUP_NO_SOUND);
		select->appendBooleanArgument(TRUE);
		for (size_t i = 0; i < s_mine.size(); ++i)
			select->appendObjectIDArgument(s_mine[i].id);
		GameMessage *order = TheMessageStream->appendMessage(GameMessage::MSG_DO_ARTILLERY_SLAYER);
		order->appendLocationArgument(s_cases[s_current].spot);
	}

	void measure()
	{
		const Coord3D &spot = s_cases[s_current].spot;
		const Bool allDead = hasRole("target") && livingWithRole("target") == 0;
		for (size_t i = 0; i < s_mine.size(); ++i)
		{
			Track &track = s_mine[i];
			Object *obj = TheGameLogic->findObjectByID(track.id);
			if (obj == nullptr)
				continue;
			const Real distance = nearestTarget(obj);
			track.targetNow = distance;
			if (track.startDistance >= 1.0e6f)
				track.startDistance = distance;
			if (!allDead)
				track.closest = min(track.closest, distance);

			const Real length = max(1.0f, flatDistance(track.home, spot));
			const Real progress = ((obj->getPosition()->x - track.home.x) * (spot.x - track.home.x)
				+ (obj->getPosition()->y - track.home.y) * (spot.y - track.home.y)) / length;
			const Real step = progress - track.progress;
			if (step < -0.05f)
			{
				// On the way back: does it face where it came from, or where it goes?
				const Coord3D *facing = obj->getUnitDirectionVector2D();
				if (facing->x * (spot.x - track.home.x) + facing->y * (spot.y - track.home.y) > 0.0f)
					++track.reverseFrames;
				else
					++track.forwardFrames;
			}
			if (track.firedAt < 0.0f && obj->getLastShotFiredFrame() != track.lastShot)
				track.firedAt = max(0.0f, progress);
			track.progress = progress;
			track.maxProgress = max(track.maxProgress, progress);
			track.spotNow = flatDistance(*obj->getPosition(), spot);
			if (track.seenAt < 0.0f && ThePartitionManager->getShroudStatusForPlayer(ThePlayerList->getLocalPlayer()->getPlayerIndex(), &spot) == CELLSHROUD_CLEAR)
				track.seenAt = max(0.0f, progress);
			track.nearestSpot = min(track.nearestSpot, track.spotNow);
			if (allDead && track.spotAtKill < 0.0f)
				track.spotAtKill = track.spotNow;
			if (allDead && track.progressAtKill < 0.0f)
				track.progressAtKill = max(0.0f, progress);
			if (allDead)
				track.maxAfterKill = max(track.maxAfterKill, progress);
		}

		for (size_t i = 0; i < s_enemies.size(); ++i)
		{
			Track &track = s_enemies[i];
			const Object *obj = TheGameLogic->findObjectByID(track.id);
			if (track.deadAfter >= 0 || (obj && !obj->isEffectivelyDead()) || s_mine.empty())
				continue;
			track.deadAfter = (Int)(TheGameLogic->getFrame() - s_phaseFrame);
			track.deadAtProgress = s_mine[0].progress;
			track.deadReturning = s_mine[0].maxProgress > s_mine[0].progress + 5.0f;
		}
	}

	void check(Bool ok, const std::string &text)
	{
		s_verdict.push_back((ok ? "OK    " : "WRONG ") + text);
		if (!ok)
			s_passed = FALSE;
	}

	void judge(Bool timedOut)
	{
		s_verdict.clear();
		s_passed = TRUE;
		if (!s_error.empty())
			check(FALSE, s_error);
		if (timedOut)
			check(FALSE, "not finished after " + number(TIMEOUT_FRAMES / (Real)LOGICFRAMES_PER_SECOND) + " s");
		if (hasRole("target"))
			check(livingWithRole("target") == 0, "artillery targets still alive: " + number((Real)livingWithRole("target")));
		// Back home and idle, or with a tank along, shooting at soldiers is fine.
		Bool onlyArtillery = TRUE;
		for (size_t i = 0; i < s_mine.size(); ++i)
			if (s_mine[i].role != "artillery")
				onlyArtillery = FALSE;
		if (hasRole("soldier") && onlyArtillery)
		{
			Int shot = 0;
			for (size_t i = 0; i < s_enemies.size(); ++i)
				if (s_enemies[i].role == "soldier" && s_enemies[i].deadAfter >= 0 && !s_enemies[i].deadReturning)
					++shot;
			check(shot == 0, "soldiers killed on the way out: " + number((Real)shot));
		}
		if (hasRole("left"))
			check(livingWithRole("left") > 0, "enemies to be left alone, still alive: " + number((Real)livingWithRole("left")));

		for (size_t i = 0; i < s_mine.size(); ++i)
		{
			const Track &track = s_mine[i];
			const Object *obj = TheGameLogic->findObjectByID(track.id);
			if (obj == nullptr)
			{
				check(FALSE, "a unit of mine is gone");
				continue;
			}
			s_verdict.push_back("note  " + track.role + " " + number((Real)(i + 1)) + ": "
				+ (track.firedAt < 0.0f ? std::string("never fired") : "first shot at " + number(track.firedAt) + " from home")
				+ ", furthest " + number(track.maxProgress) + ", at the last kill " + number(track.progressAtKill)
				+ (track.seenAt >= 0.0f ? ", circle first seen at " + number(track.seenAt) : std::string(", circle never seen")));
			const std::string who = track.role + " " + number((Real)(i + 1)) + ": ";
			const Real fromHome = flatDistance(*obj->getPosition(), track.home);
			const Bool tank = track.role == "tank";
			const Bool hunting = hasRole("target") || hasRole("runner");
			if (!tank && hasRole("target") && !s_cases[s_current].fog)
			{
				const Real allowed = min(track.startDistance, track.range * RANGE_FRACTION);
				check(track.closest >= allowed - 10.0f, who + "closest to a target " + number(track.closest)
					+ ", own range " + number(track.range) + " (started at " + number(track.startDistance) + ")");
			}
			if (tank && hasRole("target") && s_mine.size() == 1)
				check(track.closest <= PUSH_IN, who + "pushed in to " + number(track.closest) + " from the target");
			check(track.nearestSpot <= track.range + SPOT_MARGIN, who + "range " + number(track.range)
				+ ", closest to the red circle " + number(track.nearestSpot));
			if (!s_cases[s_current].fog && !(tank && hasRole("target")))
				check(track.nearestSpot >= min(track.startSpot, track.range) - SPOT_MARGIN - (hunting ? 50.0f : 0.0f), who + "did not drive into the red circle");
			if (track.progressAtKill >= 0.0f && track.spotAtKill <= track.range)
				check(track.maxAfterKill <= track.progressAtKill + STOP_TOLERANCE, who + "drove on "
					+ number(max(0.0f, track.maxAfterKill - track.progressAtKill)) + " after the kill, the circle already in range");
			check(fromHome <= HOME_TOLERANCE, who + "ended " + number(fromHome) + " from home");
			if (track.maxProgress > 20.0f && track.reverseFrames + track.forwardFrames > LOGICFRAMES_PER_SECOND)
				check(track.reverseFrames >= track.forwardFrames, who + "backed up "
					+ number(100.0f * track.reverseFrames / (track.reverseFrames + track.forwardFrames)) + "% of the way home");
		}
	}

	void noteDeaths()
	{
		for (size_t i = 0; i < s_enemies.size(); ++i)
			if (s_enemies[i].deadAfter >= 0)
				s_verdict.push_back("note  " + s_enemies[i].role + " " + number((Real)(i + 1)) + " died after "
					+ number(s_enemies[i].deadAfter / (Real)LOGICFRAMES_PER_SECOND) + " s, my first unit at "
					+ number(s_enemies[i].deadAtProgress) + (s_enemies[i].deadReturning ? " (heading home or there)" : " (heading out)"));
	}

	std::string utf8(const std::wstring &text)
	{
		std::string out;
		for (size_t i = 0; i < text.size(); ++i)
		{
			const unsigned int c = text[i];
			if (c < 0x80)
				out += (char)c;
			else if (c < 0x800)
			{
				out += (char)(0xC0 | c >> 6);
				out += (char)(0x80 | (c & 0x3F));
			}
			else
			{
				out += (char)(0xE0 | c >> 12);
				out += (char)(0x80 | (c >> 6 & 0x3F));
				out += (char)(0x80 | (c & 0x3F));
			}
		}
		return out;
	}

	void writeComment(const char *kind)
	{
		if (!s_comment.empty())
			writeResult("    " + std::string(kind) + ": " + utf8(s_comment));
	}

	void startTyping(Bool fail)
	{
		s_typing = TRUE;
		s_typingFail = fail;
		s_comment.clear();
		s_pausedBeforeTyping = TheGameLogic->isGamePaused();
		pause(TRUE);
	}

	void record(const std::string &mine)
	{
		const Case &test = s_cases[s_current];
		writeResult("[" + number((Real)(s_current + 1)) + "] " + test.title);
		writeResult("  automatic: " + std::string(s_verdict.empty() ? "not judged" : (s_passed ? "PASS" : "FAIL")) + "   player: " + mine);
		for (size_t i = 0; i < s_verdict.size(); ++i)
			writeResult("    " + s_verdict[i]);
	}

	void goToCase(Int index)
	{
		pause(FALSE);
		if (index >= (Int)s_cases.size())
		{
			writeResult("finished");
			setPhase(PHASE_FINISHED);
			if (s_unattended)
				TheGameEngine->setQuitting(TRUE);
			return;
		}
		s_current = index;
		setPhase(PHASE_CLEAR);
	}

	// ---- drawing ----

	const Color UNIT_COLORS[] = { GameMakeColor(255, 220, 60, 255), GameMakeColor(80, 220, 255, 255),
		GameMakeColor(255, 130, 255, 255), GameMakeColor(255, 160, 60, 255), GameMakeColor(140, 255, 140, 255) };

	Color unitColor(size_t index)
	{
		return UNIT_COLORS[index % ARRAY_SIZE(UNIT_COLORS)];
	}

	void drawUnicode(Int index, Int x, Int &y, const UnicodeString &unicode, Color color)
	{
		while ((Int)s_lines.size() <= index)
		{
			DisplayString *line = TheDisplayStringManager->newDisplayString();
			line->setFont(TheFontLibrary->getFont("Arial", 12, TRUE));
			s_lines.push_back(line);
		}
		if (s_lines[index]->getText().compare(unicode) != 0)
			s_lines[index]->setText(unicode);
		s_lines[index]->draw(x, y, color, GameMakeColor(0, 0, 0, 255));
		Int width, height;
		s_lines[index]->getSize(&width, &height);
		y += height + 2;
	}

	void drawLineText(Int index, Int x, Int &y, const std::string &text, Color color)
	{
		UnicodeString unicode;
		unicode.translate(AsciiString(text.c_str()));
		drawUnicode(index, x, y, unicode, color);
	}

	// A label at a place in the world. Its display strings come after those of the panel.
	void drawLabel(Int index, const Coord3D &where, Real lift, const std::string &text, Color color)
	{
		Coord3D pos = where;
		pos.z = TheTerrainLogic->getGroundHeight(pos.x, pos.y) + lift;
		ICoord2D screen;
		if (!TheTacticalView->worldToScreen(&pos, &screen))
			return;
		Int y = screen.y - 8;
		drawLineText(40 + index, screen.x - 4, y, text, color);
	}

	void drawCircle(const Coord3D &center, Real radius, Color color)
	{
		const Int SEGMENTS = 64;
		ICoord2D last;
		Bool lastVisible = FALSE;
		for (Int i = 0; i <= SEGMENTS; ++i)
		{
			const Real angle = 2.0f * PI * i / SEGMENTS;
			Coord3D pos;
			pos.x = center.x + radius * cos(angle);
			pos.y = center.y + radius * sin(angle);
			pos.z = TheTerrainLogic->getGroundHeight(pos.x, pos.y);
			ICoord2D screen;
			const Bool visible = TheTacticalView->worldToScreen(&pos, &screen);
			if (visible && lastVisible)
				TheDisplay->drawLine(last.x, last.y, screen.x, screen.y, 2.0f, color);
			last = screen;
			lastVisible = visible;
		}
	}
}

//-------------------------------------------------------------------------------------------------
void FeatureTest::configure(const char *directory)
{
	s_directory = directory;
}

void FeatureTest::setUnattended()
{
	s_unattended = TRUE;
}

Bool FeatureTest::isActive()
{
	return !s_directory.empty();
}

AsciiString FeatureTest::getMapPath()
{
	return AsciiString(fileName("arena.map").c_str());
}

//-------------------------------------------------------------------------------------------------
void FeatureTest::updateLogic()
{
	if (!isActive() || !TheGameLogic->isInSinglePlayerGame())
		return;

	const UnsignedInt now = TheGameLogic->getFrame();
	switch (s_phase)
	{
		case PHASE_LOADING:
			if (now < 5)
				break;
			loadCases();
			if (s_unattended)
				TheFramePacer->setFramesPerSecondLimit(300);
			if (enemyPlayer() == nullptr && s_error.empty())
				s_error = "the arena has no enemy player";
			{
				char when[64];
				const time_t clock = time(nullptr);
				strftime(when, ARRAY_SIZE(when), "%Y-%m-%d %H:%M", localtime(&clock));
				writeResult(std::string(s_unattended ? "---- unattended run " : "---- run ") + when + " ----");
			}
			if (!s_error.empty())
			{
				writeResult("error: " + s_error);
				setPhase(PHASE_FINISHED);
				if (s_unattended)
					TheGameEngine->setQuitting(TRUE);
				break;
			}
			goToCase(0);
			break;

		case PHASE_CLEAR:
			clearArena();
			setPhase(PHASE_SPAWN);
			break;

		case PHASE_SPAWN:
			// Projectiles and the dead need a moment to go.
			if (now < s_phaseFrame + 10)
				break;
			spawnCase();
			setPhase(PHASE_SETTLE);
			break;

		case PHASE_SETTLE:
			if (now < s_phaseFrame + SETTLE_FRAMES)
				break;
			setPhase(s_unattended ? PHASE_START : PHASE_FROZEN);
			pause(TRUE);
			break;

		case PHASE_START:
			startEnemies();
			if (!s_cases[s_current].manual || s_unattended)
				giveOrder();
			s_quietSince = now;
			setPhase(PHASE_RUN);
			break;

		case PHASE_RUN:
		{
			measure();
			Bool quiet = TRUE;
			for (size_t i = 0; i < s_mine.size(); ++i)
			{
				Object *obj = TheGameLogic->findObjectByID(s_mine[i].id);
				if (obj && obj->getAI() && (!obj->getAI()->isIdle() || obj->getAI()->isMoving()))
					quiet = FALSE;
			}
			if (!quiet)
				s_quietSince = now;

			// A manual case is over when the player says so.
			if (s_cases[s_current].manual && !s_unattended)
				break;
			const Bool timedOut = now > s_phaseFrame + TIMEOUT_FRAMES;
			if (timedOut || (now > s_phaseFrame + QUIET_FRAMES && now > s_quietSince + QUIET_FRAMES))
			{
				judge(timedOut);
				noteDeaths();
				if (s_passed)
					++s_passCount;
				setPhase(PHASE_DONE);
				pause(TRUE);
				if (s_unattended)
				{
					record("-");
					goToCase(s_current + 1);
				}
			}
			break;
		}

		default:
			break;
	}
}

//-------------------------------------------------------------------------------------------------
Bool FeatureTest::isTyping()
{
	return s_typing;
}

static void finishTyping(Bool keep)
{
	s_typing = FALSE;
	pause(s_pausedBeforeTyping);
	if (!keep)
		return;
	if (s_typingFail)
	{
		record("FAIL");
		writeComment("why");
		goToCase(s_current + 1);
	}
	else if (!s_comment.empty())
	{
		writeResult("[" + number((Real)(s_current + 1)) + "] " + s_cases[s_current].title);
		writeComment("note");
	}
}

static void typeKey(Int key, Int state)
{
	if (key == KEY_ENTER || key == KEY_KPENTER)
		finishTyping(TRUE);
	else if (key == KEY_ESC)
		finishTyping(FALSE);
	else if (key == KEY_BACKSPACE)
	{
		if (!s_comment.empty())
			s_comment.erase(s_comment.size() - 1);
	}
	else if (s_comment.size() < COMMENT_LENGTH)
	{
		const WideChar c = TheKeyboard->getPrintableKey((KeyDefType)key, (state & KEY_STATE_SHIFT) ? 1 : 0);
		if (c >= L' ')
			s_comment += c;
	}
}

Bool FeatureTest::handleKey(Int key, Int state)
{
	if (!isActive() || s_unattended || s_phase == PHASE_LOADING)
		return FALSE;

	const Bool repeated = BitIsSet(state, KEY_STATE_AUTOREPEAT);	// the key is still held down
	if (s_typing)
	{
		if (!repeated || key == KEY_BACKSPACE)
			typeKey(key, state);
		return TRUE;
	}
	if (repeated)
		return s_usedKeys.count(key) > 0;
	if (state & (KEY_STATE_CONTROL | KEY_STATE_ALT))
		return FALSE;
	if (key == KEY_T)
	{
		startTyping(FALSE);
		return TRUE;
	}
	if (s_phase == PHASE_FINISHED)
		return FALSE;

	switch (key)
	{
		case KEY_SPACE:
			if (s_phase != PHASE_FROZEN)
				return FALSE;
			setPhase(PHASE_START);
			pause(FALSE);
			return TRUE;
		case KEY_R:
			goToCase(s_current);
			return TRUE;
		case KEY_N:
			goToCase(s_current + 1);
			return TRUE;
		case KEY_P:
		case KEY_F:
			if (s_phase != PHASE_RUN && s_phase != PHASE_DONE)
				return FALSE;
			if (s_phase == PHASE_RUN)
			{
				judge(FALSE);
				noteDeaths();
				s_verdict.push_back("note  answered while it was still running");
			}
			if (key == KEY_F)
			{
				startTyping(TRUE);
				return TRUE;
			}
			record("PASS");
			goToCase(s_current + 1);
			return TRUE;
	}
	return FALSE;
}

GameMessageDisposition FeatureTestTranslator::translateGameMessage(const GameMessage *msg)
{
	if (!FeatureTest::isActive())
		return KEEP_MESSAGE;
	if (msg->getType() == GameMessage::MSG_RAW_KEY_DOWN)
	{
		const Int key = msg->getArgument(0)->integer;
		if (FeatureTest::handleKey(key, msg->getArgument(1)->integer))
		{
			s_usedKeys.insert(key);
			return DESTROY_MESSAGE;
		}
	}
	else if (msg->getType() == GameMessage::MSG_RAW_KEY_UP)
	{
		if (s_usedKeys.erase(msg->getArgument(0)->integer) > 0)
			return DESTROY_MESSAGE;
	}
	return KEEP_MESSAGE;
}

//-------------------------------------------------------------------------------------------------
void FeatureTest::draw()
{
	if (!isActive() || s_phase == PHASE_LOADING)
		return;

	const Color white = GameMakeColor(255, 255, 255, 255);
	const Color yellow = GameMakeColor(255, 220, 60, 255);
	const Color green = GameMakeColor(110, 240, 110, 255);
	const Color red = GameMakeColor(255, 90, 80, 255);

	std::vector<std::pair<std::string, Color> > text;
	if (s_phase == PHASE_FINISHED)
	{
		text.push_back(std::make_pair(s_error.empty() ? std::string("ALL CASES DONE - [T] write a note, Esc to leave") : "ERROR: " + s_error, yellow));
	}
	else
	{
		const Case &test = s_cases[s_current];
		text.push_back(std::make_pair("SCENARIO " + number((Real)(s_current + 1)) + " of " + number((Real)s_cases.size()) + ": " + test.title, yellow));
		text.push_back(std::make_pair("Do: " + test.todo, white));
		text.push_back(std::make_pair(std::string("Expect:"), white));
		for (size_t i = 0; i < test.expect.size(); ++i)
			text.push_back(std::make_pair("   " + number((Real)(i + 1)) + ". " + test.expect[i], white));
		if (!s_error.empty())
			text.push_back(std::make_pair("ERROR: " + s_error, red));
		// Only a summary and what is wrong; the file has it all.
		if (!s_verdict.empty())
		{
			Int good = 0;
			for (size_t i = 0; i < s_verdict.size(); ++i)
			{
				if (s_verdict[i][0] == 'O')
					++good;
				else if (s_verdict[i][0] == 'W')
					text.push_back(std::make_pair(s_verdict[i], red));
			}
			text.push_back(std::make_pair("Automatic check: " + std::string(s_passed ? "PASS" : "FAIL") + ", " + number((Real)good) + " things OK", s_passed ? green : red));
		}
		if (s_phase >= PHASE_SETTLE)
		{
			for (size_t i = 0; i < s_mine.size(); ++i)
				text.push_back(std::make_pair(number((Real)(i + 1)) + " " + s_mine[i].role + ": range " + number(s_mine[i].range)
					+ ", red circle at " + number(s_mine[i].spotNow)
					+ (s_mine[i].targetNow < 1.0e6f ? ", nearest enemy artillery at " + number(s_mine[i].targetNow) : std::string()), unitColor(i)));
		}
		const char *keys = "[R] replay   [N] next   [T] note";
		if (s_phase == PHASE_FROZEN)
			keys = "FROZEN - [Space] start   [R] replay   [N] next   [T] note";
		else if (s_phase == PHASE_RUN || s_phase == PHASE_DONE)
			keys = "[P] pass   [F] fail (then write why)   [R] replay   [N] next   [T] note";
		text.push_back(std::make_pair(std::string(keys), yellow));

		if (s_phase >= PHASE_SETTLE)
		{
			for (size_t i = 0; i < s_mine.size(); ++i)
				drawCircle(s_mine[i].home, 18.0f, white);
			drawCircle(test.spot, 18.0f, red);
			// How far each of my units can shoot from where it stands, with its number on both.
			for (size_t i = 0; i < s_mine.size(); ++i)
			{
				const Object *obj = TheGameLogic->findObjectByID(s_mine[i].id);
				if (obj == nullptr)
					continue;
				drawCircle(*obj->getPosition(), s_mine[i].range, unitColor(i));
				drawLabel((Int)i * 2, *obj->getPosition(), 25.0f, number((Real)(i + 1)), unitColor(i));
				const Real angle = (i + 1) * -0.12f;
				Coord3D edge = *obj->getPosition();
				edge.x += s_mine[i].range * cos(angle);
				edge.y += s_mine[i].range * sin(angle);
				drawLabel((Int)i * 2 + 1, edge, 0.0f, number((Real)(i + 1)), unitColor(i));
			}
			for (size_t i = 0; i < s_enemies.size(); ++i)
			{
				const Object *obj = TheGameLogic->findObjectByID(s_enemies[i].id);
				if (obj && !obj->isEffectivelyDead() && s_enemies[i].role != "soldier" && !test.fog)
					drawLabel(20 + (Int)i, *obj->getPosition(), 25.0f, std::string(1, (char)('A' + i)), red);
			}
		}
	}

	TheDisplay->drawFillRect(10, 40, 860, 14 + 20 * (Int)text.size(), GameMakeColor(0, 0, 0, 170));
	Int y = 46;
	for (size_t i = 0; i < text.size(); ++i)
		drawLineText((Int)i, 20, y, text[i].first, text[i].second);

	if (s_typing)
	{
		// The comment, wrapped, with a cursor.
		const size_t WRAP = 70;
		const std::wstring shown = s_comment + L"_";
		const Int left = 60;
		const Int top = (Int)TheDisplay->getHeight() * 3 / 5;
		const Int rows = 1 + (Int)(shown.size() - 1) / (Int)WRAP;
		TheDisplay->drawFillRect(left, top, 800, 60 + 20 * rows, GameMakeColor(0, 0, 0, 225));
		TheDisplay->drawOpenRect(left, top, 800, 60 + 20 * rows, 2.0f, yellow);
		Int line = top + 8;
		drawLineText(100, left + 12, line, s_typingFail ? "Why did this scenario fail?" : "Your note on this scenario:", yellow);
		for (Int row = 0; row < rows; ++row)
			drawUnicode(101 + row, left + 12, line, UnicodeString(shown.substr(row * WRAP, WRAP).c_str()), white);
		drawLineText(120, left + 12, line, "[Enter] save   [Esc] cancel", yellow);
	}
}

#endif // RTS_FEATURE_TESTS
