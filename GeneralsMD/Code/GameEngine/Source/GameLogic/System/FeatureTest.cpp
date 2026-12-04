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
#include "Common/GlobalData.h"
#include "Common/Player.h"
#include "Common/PlayerList.h"
#include "Common/Team.h"
#include "Common/ThingFactory.h"
#include "Common/ThingTemplate.h"
#include "Common/Upgrade.h"
#include "GameClient/Display.h"
#include "GameClient/DisplayString.h"
#include "GameClient/DisplayStringManager.h"
#include "GameClient/GameFont.h"
#include "GameClient/Keyboard.h"
#include "GameClient/KeyDefs.h"
#include "GameClient/View.h"
#include "GameLogic/AI.h"
#include "GameLogic/AIPathfind.h"
#include "GameLogic/AIStateMachine.h"
#include "GameLogic/Damage.h"
#include "GameLogic/ExperienceTracker.h"
#include "GameLogic/Module/ContainModule.h"
#include "GameLogic/GameLogic.h"
#include "GameLogic/Module/AIUpdate.h"
#include "GameLogic/Module/BodyModule.h"
#include "GameLogic/Module/FireWeaponWhenDeadBehavior.h"
#include "GameLogic/Module/PhysicsUpdate.h"
#include "GameLogic/Object.h"
#include "GameLogic/PartitionManager.h"
#include "GameLogic/TerrainLogic.h"
#include "GameLogic/Weapon.h"

#include <algorithm>
#include <cstring>
#include <ctime>
#include <set>
#include <string>
#include <vector>

namespace
{
	enum Phase { PHASE_LOADING, PHASE_CLEAR, PHASE_SPAWN, PHASE_SETTLE, PHASE_FROZEN, PHASE_START, PHASE_RUN, PHASE_DONE, PHASE_FINISHED };

	const UnsignedInt SETTLE_FRAMES = 3;
	const UnsignedInt TIMEOUT_FRAMES = 150 * LOGICFRAMES_PER_SECOND;
	const UnsignedInt QUIET_FRAMES = 2 * LOGICFRAMES_PER_SECOND;	// everyone idle this long means it is over
	const Real RANGE_FRACTION = 0.88f;		// artillery must not get closer than this part of its own range
	const Real STOP_TOLERANCE = 30.0f;		// how far a unit may roll on
	const Real SPOT_MARGIN = 45.0f;				// how exactly the weapon range has to meet the red circle
	const Real PUSH_IN = 80.0f;						// a tank on artillery gets this close
	const size_t COMMENT_LENGTH = 600;
	const Real HOME_TOLERANCE = 60.0f;
	const Real ARRIVE_TOLERANCE = 60.0f;	// run over: this close to its destination counts as there, more in a group
	const Real ROLL_AFTER_STOP = 40.0f;		// run over: how far a unit may roll on after Stop
	const Real HOLD_TOLERANCE = 25.0f;		// hold ground: how far a holding unit may be nudged or turn
	const Real CHASE_DISTANCE = 60.0f;		// hold ground: a unit that went this far chased

	struct Spawn
	{
		Bool mine;
		Bool ally;
		std::string name;
		Real x, y;
		// mine: artillery or tank (slayer); crusher, infantry, or helper (gets no order) for run over.
		// enemy: target (has to die), left (has to survive), runner, soldier. Run over: victim (has to be
		// run over), safe (must not be run over), prey (counted only). Allies are always safe.
		std::string role;
		Bool moves;					// enemies: drive off to moveX, moveY when the case starts. mine: its own destination
		Real moveX, moveY;
		std::vector<std::string> flags;	// awake: fights back. inside: into the building spawned last. deploy: sets up first.
		// hp:N starts at N% health. as:NAME labels it. via:X / then:Y the repair it must pick first / later. doomed: destroyed on cue
	};

	// Hold ground: something done to my units some seconds after the case starts.
	struct Step
	{
		Real at;
		// hold [x y]: Hold Ground for the units marked hold (else all), to the spot or each where it stands;
		// holdall [x y]: the same for all; move x y, attack (the first target), stop, guard (where each stands),
		// slayer / reverse / runover / waypoint x y (Y, Z, Shift+R, a Shift-click), repair (Repair and Return)
		std::string action;
		Bool spot;	// x y were given
		Real x, y;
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
		std::string order;	// slayer, runover or move
		Real delay;					// seconds before the order
		Real stopAfter;			// seconds after the order that Stop is given, -1 for never
		Real limit;					// run over: seconds a unit may take to arrive, -1 for no limit
		Bool guns;					// run over: my units may shoot; otherwise only running over kills
		Bool free;					// run over: played freely, so where my units end up is not judged
		std::string enemyUpgrade;	// an upgrade the enemy has in this case
		std::string mineUpgrade;	// an upgrade I have in this case
		Real destroyAfter;	// repair: seconds after the order that the doomed are destroyed, -1 for never
		Bool back;					// reverse: when done, a plain move back to where each unit started
		Real watch;					// hold ground: seconds the case runs at least
		std::vector<Step> steps;	// hold ground: what is done to my units, in time order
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
		// Run over.
		std::string label;
		Bool helper;
		Coord3D to;							// mine: its destination
		Int group;							// mine: units sent to the same place
		Int lane;								// enemies: the unit of mine whose way they are near
		Bool crushed;						// enemies: died run over
		Bool hiddenNear;				// enemies: hidden (stealthed, not detected) while a unit of mine was within 110
		Bool wantedNear;				// enemies: counted as a run-over victim by a unit of mine within 110
		Bool chased;						// enemies: a unit of mine swerved at it
		Real mineNearest;						// enemies: nearest a unit of mine came
		Real nearSide;						// enemies: then, how far beside that unit's heading
		Real nearSpeed;						// enemies: then, that unit's speed
		Real moved;								// enemies: furthest from where it was put
		Real givenUpAt;						// enemies: how far the unit chasing it was when it gave up, -1 if never
		std::string killer;				// enemies: what dealt the last damage, when not run over
		Real offCourse;					// mine: furthest from the line home - destination
		Int arrivedAfter;				// mine: frames after the order, -1 until there
		Coord3D stopPos;
		Real afterStop;					// mine: how far it went after Stop
		// Repair and Return.
		Bool doomed;						// destroyed on cue
		Int rankAtStart;				// pilots: its rank when the case started (a pilot climbing in raises it)
		std::string via, then;	// mine: the repair it has to pick first, and later
		Real hpStart;						// mine: health % at the start
		Int firstMode;					// mine: the first repair it picked, 0 if none
		std::string firstPlace;
		std::string plan;				// mine: every repair it picked, in order
		Int lastMode;
		ObjectID lastPlace;
		Int healedAfter;				// mine: frames after the order until full health, -1 if never
		Int backAfter;					// mine: frames after the order until back home, fixed, -1 if never
		Real maxAway;						// mine: furthest from home
		Real endHome;						// mine: from home, now
		UnsignedInt homeFrame;		// mine: when it set off home
		Coord3D homeFrom;
		std::string homeEnd;		// mine: how the trip home ended
		std::string homeStates;	// mine: the AI states it went through on the way home
		Int lastState;
		// Reverse move: frames moving with the rear ahead, and nose ahead; [0] the order, [1] the plain move back.
		Int backFrames[2];
		Int noseFrames[2];
		Bool facesFront;				// mine: this one is expected to go nose first (soldiers)
		// Hold ground.
		std::vector<std::string> flags;
		Int hits;							// mine: times it was damaged (and healed back)
		Int firstHit;						// mine: frames after the start of the first hit, -1 for none
		Coord3D anchor;					// mine: where it stands, or where a move or attack order left it
		Bool anchored;					// mine: FALSE while an order of mine is still taking it somewhere
		Real holdAway;					// mine: furthest from the anchor
		Bool shooting, gone;			// enemies: began shooting, ran off
		Coord3D away;						// enemies: where it runs to
	};

	std::string s_directory;
	Bool s_unattended = FALSE;
	Bool s_fast = FALSE;						// fast forward (Tab)
	Int s_normalFps = 0;					// the speed limits to go back to after fast forward
	Int s_normalLogicFps = 0;
	const Int FAST_FPS = 4 * LOGICFRAMES_PER_SECOND;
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
	Bool s_wantOrder = FALSE;				// the case gives its order itself
	Bool s_ordered = FALSE;
	Bool s_stopped = FALSE;
	UnsignedInt s_orderAt = 0;
	UnsignedInt s_orderFrame = 0;
	Bool s_backGiven = FALSE;				// reverse: the plain move back has been given
	size_t s_nextStep = 0;					// hold ground: the next step to do
	UnsignedInt s_stepFrame = 0;			// hold ground: when the last move or attack step was done

	Bool isReverseCase()
	{
		return s_cases[s_current].order == "reverse";
	}

	Bool isHoldCase()
	{
		return s_cases[s_current].order == "hold";
	}

	// Ejected pilots: a veteran vehicle is destroyed on cue (destroy|N) and its pilot is followed.
	Bool isPilotCase()
	{
		return s_cases[s_current].order == "pilot";
	}

	struct Pilot
	{
		ObjectID id;
		Bool mine;					// came out of one of my vehicles (else an enemy's)
		size_t from;				// the doomed vehicle it came out of, in s_mine or s_enemies
		Coord3D landed;			// where it first stood on the ground, out of its parachute
		Coord3D last;				// where it was last seen
		Int landedAfter;		// frames after the order, -1 while still in the air
		Bool gone;					// no longer there: climbed into a vehicle (or died)
		Bool idle;					// standing idle when last seen
	};
	std::vector<Pilot> s_pilots;

	Bool isRepairCase()
	{
		return s_cases[s_current].order == "repair";
	}

	Bool s_destroyed = FALSE;

	// The value of a flag like hp:40, or empty.
	std::string flagValue(const std::vector<std::string> &flags, const char *name)
	{
		const std::string prefix = std::string(name) + ":";
		for (size_t i = 0; i < flags.size(); ++i)
			if (flags[i].compare(0, prefix.size(), prefix) == 0)
				return flags[i].substr(prefix.size());
		return std::string();
	}

	Bool isRunOverCase()
	{
		return s_cases[s_current].order == "runover" || s_cases[s_current].order == "move" || isReverseCase();
	}

	Bool hasFlag(const Spawn &spawn, const char *flag)
	{
		for (size_t i = 0; i < spawn.flags.size(); ++i)
			if (spawn.flags[i] == flag)
				return TRUE;
		return FALSE;
	}

	Bool hasFlag(const Track &track, const char *flag)
	{
		return std::find(track.flags.begin(), track.flags.end(), std::string(flag)) != track.flags.end();
	}

	Bool isNumber(const std::string &text)
	{
		return !text.empty() && (isdigit((unsigned char)text[0]) || text[0] == '-' || text[0] == '.');
	}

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
				current.order = "slayer";
				current.delay = 0.0f;
				current.stopAfter = current.limit = -1.0f;
				current.guns = FALSE;
				current.free = FALSE;
				current.enemyUpgrade.clear();
				current.mineUpgrade.clear();
				current.destroyAfter = -1.0f;
				current.back = FALSE;
				current.watch = 0.0f;
			}
			else if ((key == "mine" || key == "enemy" || key == "ally") && fields.size() >= 5)
			{
				Spawn spawn;
				spawn.mine = key == "mine";
				spawn.ally = key == "ally";
				spawn.name = fields[1];
				spawn.x = (Real)atof(fields[2].c_str());
				spawn.y = (Real)atof(fields[3].c_str());
				spawn.role = fields[4];
				spawn.moves = FALSE;
				spawn.moveX = spawn.moveY = 0.0f;
				for (size_t i = 5; i < fields.size(); ++i)
				{
					if (!spawn.moves && i + 1 < fields.size() && isNumber(fields[i]) && isNumber(fields[i + 1]))
					{
						spawn.moves = TRUE;
						spawn.moveX = (Real)atof(fields[i].c_str());
						spawn.moveY = (Real)atof(fields[++i].c_str());
					}
					else if (!fields[i].empty())
						spawn.flags.push_back(fields[i]);
				}
				current.spawns.push_back(spawn);
			}
			else if (key == "order" && fields.size() >= 2)
				current.order = fields[1];
			else if (key == "delay" && fields.size() >= 2)
				current.delay = (Real)atof(fields[1].c_str());
			else if (key == "stop" && fields.size() >= 2)
				current.stopAfter = (Real)atof(fields[1].c_str());
			else if (key == "limit" && fields.size() >= 2)
				current.limit = (Real)atof(fields[1].c_str());
			else if (key == "guns")
				current.guns = TRUE;
			else if (key == "free")
				current.free = TRUE;
			else if (key == "upgrade" && fields.size() >= 2)
				current.enemyUpgrade = fields[1];
			else if (key == "myupgrade" && fields.size() >= 2)
				current.mineUpgrade = fields[1];
			else if (key == "destroy" && fields.size() >= 2)
				current.destroyAfter = (Real)atof(fields[1].c_str());
			else if (key == "back")
				current.back = TRUE;
			else if (key == "watch" && fields.size() >= 2)
				current.watch = (Real)atof(fields[1].c_str());
			else if (key == "step" && fields.size() >= 3)
			{
				Step step;
				step.at = (Real)atof(fields[1].c_str());
				step.action = fields[2];
				step.spot = fields.size() >= 5;
				step.x = step.spot ? (Real)atof(fields[3].c_str()) : 0.0f;
				step.y = step.spot ? (Real)atof(fields[4].c_str()) : 0.0f;
				current.steps.push_back(step);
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

	// Would it blow up if run over? The same test the run-over move makes.
	Bool explodesWhenRunOver(const Object *obj)
	{
		static const NameKeyType key_deathWeapon = NAMEKEY("FireWeaponWhenDeadBehavior");
		DamageInfo crushed;
		crushed.in.m_damageType = DAMAGE_CRUSH;
		crushed.in.m_deathType = DEATH_CRUSHED;
		for (BehaviorModule **module = obj->getBehaviorModules(); *module; ++module)
			if ((*module)->getModuleNameKey() == key_deathWeapon && static_cast<FireWeaponWhenDeadBehavior *>(*module)->wouldFireOnDeath(&crushed))
				return TRUE;
		return FALSE;
	}

	Player *enemyPlayer()
	{
		return ThePlayerList->findPlayerWithNameKey(NAMEKEY("EnemyArmy"));
	}

	Player *allyPlayer()
	{
		return ThePlayerList->findPlayerWithNameKey(NAMEKEY("Friends"));
	}

	void clearArena()
	{
		Object *next;
		for (Object *obj = TheGameLogic->getFirstObject(); obj; obj = next)
		{
			next = obj->getNextObject();
			const Player *player = obj->getControllingPlayer();
			if (player == ThePlayerList->getLocalPlayer() || player == enemyPlayer() || (player && player == allyPlayer()))
				TheGameLogic->destroyObject(obj);
		}
		s_mine.clear();
		s_enemies.clear();
		s_pilots.clear();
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

	// A side has only the upgrade this case asks for; given is the one it got last time.
	void setUpgrade(Player *player, const UpgradeTemplate *&given, const std::string &name)
	{
		if (player == nullptr)
			return;
		if (given != nullptr)
			player->removeUpgrade(given);
		given = nullptr;
		if (name.empty())
			return;
		given = TheUpgradeCenter->findUpgrade(name.c_str());
		if (given == nullptr)
			s_error = "no upgrade " + name;
		else
			player->addUpgrade(given, UPGRADE_STATUS_COMPLETE);
	}

	void spawnCase()
	{
		const Case &test = s_cases[s_current];
		static const UpgradeTemplate *s_enemyGiven = nullptr;
		static const UpgradeTemplate *s_mineGiven = nullptr;
		setUpgrade(enemyPlayer(), s_enemyGiven, test.enemyUpgrade);
		setUpgrade(ThePlayerList->getLocalPlayer(), s_mineGiven, test.mineUpgrade);
		s_destroyed = FALSE;
		// Hold ground: what it is about only happens with the game's Retaliation option on.
		if (isHoldCase())
		{
			TheWritableGlobalData->m_clientRetaliationModeEnabled = TRUE;
			ThePlayerList->getLocalPlayer()->setLogicalRetaliationModeEnabled(TRUE);
		}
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
		Object *lastBuilding = nullptr;
		for (size_t i = 0; i < test.spawns.size(); ++i)
		{
			const Spawn &spawn = test.spawns[i];
			const ThingTemplate *thing = TheThingFactory->findTemplate(spawn.name.c_str(), FALSE);
			Player *player = spawn.mine ? ThePlayerList->getLocalPlayer() : (spawn.ally ? allyPlayer() : enemyPlayer());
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
			// As a building put up at once is: units path round it, rather than through it.
			if (obj->isKindOf(KINDOF_STRUCTURE))
				TheAI->pathfinder()->addObjectToPathfindMap(obj);
			if (spawn.mine)
			{
				// Survive, so that every case gets to its end. Hold ground: they have to be hurt to retaliate,
				// so they are healed after each hit instead.
				if (!isHoldCase())
					obj->getBodyModule()->setIndestructible(TRUE);
				// Run over: hold fire, so that whoever dies was run over. Repair: nobody to shoot at anyway.
				if ((isRunOverCase() || isRepairCase()) && !test.guns)
					obj->setStatus(MAKE_OBJECT_STATUS_MASK(OBJECT_STATUS_NO_ATTACK));
			}
			// Attackers too, until they start shooting: otherwise they open fire on their own at whoever comes in range.
			else if (obj->getAI() && !hasFlag(spawn, "awake"))
			{
				// tough: cannot be destroyed (hold ground: an attacker my unit would kill before it runs off)
				if (hasFlag(spawn, "tough"))
					obj->getBodyModule()->setIndestructible(TRUE);
				// The enemy stands there: the case is about what my units do.
				obj->getAI()->setAttitude(ATTITUDE_SLEEP);
			}
			const std::string hp = flagValue(spawn.flags, "hp");
			if (!hp.empty())
				obj->getBodyModule()->setInitialHealth(atoi(hp.c_str()));
			// vet:N starts at that rank (1 veteran, 2 elite, 3 heroic); pilots only come out of veterans and up.
			const std::string vet = flagValue(spawn.flags, "vet");
			if (!vet.empty() && obj->getExperienceTracker())
				obj->getExperienceTracker()->setVeterancyLevel((VeterancyLevel)atoi(vet.c_str()), FALSE);
			if (obj->isKindOf(KINDOF_STRUCTURE))
				lastBuilding = obj;
			else if (hasFlag(spawn, "inside") && lastBuilding && lastBuilding->getContain())
				lastBuilding->getContain()->addToContain(obj);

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
			track.label = flagValue(spawn.flags, "as").empty() ? spawn.name : flagValue(spawn.flags, "as");
			track.helper = spawn.role == "helper" || spawn.role == "place";
			track.doomed = hasFlag(spawn, "doomed");
			track.rankAtStart = (Int)obj->getVeterancyLevel();
			track.via = flagValue(spawn.flags, "via");
			track.then = flagValue(spawn.flags, "then");
			track.hpStart = 100.0f * obj->getBodyModule()->getHealth() / max(1.0f, obj->getBodyModule()->getMaxHealth());
			track.firstMode = track.lastMode = 0;
			track.lastPlace = INVALID_ID;
			track.healedAfter = track.backAfter = -1;
			track.maxAway = track.endHome = 0.0f;
			track.homeFrame = 0;
			track.lastState = -1;
			track.homeFrom = pos;
			track.to = test.spot;
			if (spawn.mine && spawn.moves)
				track.to.set(spawn.moveX, spawn.moveY, 0.0f);
			track.group = 0;
			track.lane = -1;
			track.crushed = FALSE;
			track.hiddenNear = FALSE;
			track.wantedNear = FALSE;
			track.chased = FALSE;
			track.mineNearest = 1.0e6f;
			track.nearSide = track.nearSpeed = track.moved = 0.0f;
			track.givenUpAt = -1.0f;
			track.offCourse = 0.0f;
			track.arrivedAfter = -1;
			track.stopPos = pos;
			track.afterStop = 0.0f;
			track.backFrames[0] = track.backFrames[1] = track.noseFrames[0] = track.noseFrames[1] = 0;
			track.facesFront = flagValue(spawn.flags, "faces") == "front";
			track.flags = spawn.flags;
			track.hits = 0;
			track.firstHit = -1;
			track.anchor = pos;
			track.anchored = TRUE;
			track.holdAway = 0.0f;
			track.shooting = track.gone = FALSE;
			track.away.set(spawn.moveX, spawn.moveY, 0.0f);
			(spawn.mine ? s_mine : s_enemies).push_back(track);
			middle.x += pos.x / test.spawns.size();
			middle.y += pos.y / test.spawns.size();
		}
		// Run over: units sent to the same place are one group; enemies belong to the way they are nearest to.
		Real low = 1.0e6f, high = -1.0e6f;
		for (size_t i = 0; i < s_mine.size(); ++i)
		{
			s_mine[i].group = (Int)i;
			for (size_t j = 0; j < i; ++j)
				if (flatDistance(s_mine[j].to, s_mine[i].to) < 1.0f)
				{
					s_mine[i].group = s_mine[j].group;
					break;
				}
			if (!s_mine[i].helper)
			{
				low = min(low, min(s_mine[i].home.y, s_mine[i].to.y));
				high = max(high, max(s_mine[i].home.y, s_mine[i].to.y));
			}
		}
		for (size_t e = 0; e < s_enemies.size(); ++e)
		{
			Real best = 1.0e6f;
			for (size_t i = 0; i < s_mine.size(); ++i)
			{
				const Real off = fabs(s_enemies[e].home.y - (s_mine[i].home.y + s_mine[i].to.y) * 0.5f);
				if (!s_mine[i].helper && off < best)
				{
					best = off;
					s_enemies[e].lane = (Int)i;
				}
			}
		}

		// Far enough out to see home, target and spot together.
		Real zoom = 1.2f;
		if (!s_mine.empty())
			middle.x = (s_mine[0].home.x + test.spot.x) * 0.5f;
		if (isRunOverCase() && high >= low)
		{
			middle.x = (s_mine[0].home.x + s_mine[0].to.x) * 0.5f;
			middle.y = (low + high) * 0.5f;
			if (high - low > 250.0f)
				zoom = 1.7f;
		}
		TheTacticalView->setZoomLimited(FALSE);
		TheTacticalView->setZoom(zoom);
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
			if (!spawn.moves || obj == nullptr || obj->getAI() == nullptr || !flagValue(spawn.flags, "shoots").empty())
				continue;
			Coord3D to;
			to.set(spawn.moveX, spawn.moveY, TheTerrainLogic->getGroundHeight(spawn.moveX, spawn.moveY));
			obj->getAI()->aiMoveToPositionEvenIfSleeping(&to, CMD_FROM_SCRIPT);
		}
		// My places that move (a repair vehicle driving off) go when the case starts.
		size_t place = 0;
		for (size_t i = 0; i < test.spawns.size(); ++i)
		{
			const Spawn &spawn = test.spawns[i];
			if (!spawn.mine || place >= s_mine.size())
				continue;
			const Track &track = s_mine[place++];
			Object *obj = TheGameLogic->findObjectByID(track.id);
			if (!track.helper || !spawn.moves || obj == nullptr || obj->getAI() == nullptr)
				continue;
			Coord3D to;
			to.set(spawn.moveX, spawn.moveY, TheTerrainLogic->getGroundHeight(spawn.moveX, spawn.moveY));
			obj->getAI()->aiMoveToPosition(&to, CMD_FROM_AI);
		}
		// Units that have to set up first (Nuke Cannon) fire at the ground off to the side until the order.
		size_t mine = 0;
		for (size_t i = 0; i < test.spawns.size(); ++i)
		{
			const Spawn &spawn = test.spawns[i];
			if (!spawn.mine || mine >= s_mine.size())
				continue;
			Object *obj = TheGameLogic->findObjectByID(s_mine[mine++].id);
			if (obj && obj->getAI() && hasFlag(spawn, "deploy"))
			{
				Coord3D ground = *obj->getPosition();
				ground.y += 420.0f;
				obj->getAI()->aiAttackPosition(&ground, NO_MAX_SHOTS_LIMIT, CMD_FROM_AI);
			}
		}
	}

	void selectMine(Int group)
	{
		GameMessage *select = TheMessageStream->appendMessage(GameMessage::MSG_CREATE_SELECTED_GROUP_NO_SOUND);
		select->appendBooleanArgument(TRUE);
		for (size_t i = 0; i < s_mine.size(); ++i)
			if (!s_mine[i].helper && (group < 0 || s_mine[i].group == group))
				select->appendObjectIDArgument(s_mine[i].id);
	}

	void giveOrder()
	{
		const std::string &kind = s_cases[s_current].order;
		// Pilots: doomed ones that move (a helicopter to be shot down in the air) set off; destroy|N does the rest.
		if (kind == "pilot")
		{
			size_t m = 0;
			const Case &test = s_cases[s_current];
			for (size_t i = 0; i < test.spawns.size(); ++i)
			{
				if (!test.spawns[i].mine || m >= s_mine.size())
					continue;
				const Track &track = s_mine[m++];
				Object *obj = TheGameLogic->findObjectByID(track.id);
				if (track.doomed && test.spawns[i].moves && obj && obj->getAI())
				{
					Coord3D to;
					to.set(test.spawns[i].moveX, test.spawns[i].moveY, TheTerrainLogic->getGroundHeight(test.spawns[i].moveX, test.spawns[i].moveY));
					obj->getAI()->aiMoveToPosition(&to, CMD_FROM_SCRIPT);
				}
			}
		}
		// Hold ground: the steps do it all, over time. Pilots: steps too (an order to the pilot).
		if (kind == "hold" || kind == "pilot")
		{
			s_nextStep = 0;
			s_ordered = TRUE;
			s_orderFrame = TheGameLogic->getFrame();
			return;
		}
		if (kind == "repair")
		{
			selectMine(-1);
			TheMessageStream->appendMessage(GameMessage::MSG_DO_REPAIR_RETURN);
			s_ordered = TRUE;
			s_orderFrame = TheGameLogic->getFrame();
			return;
		}
		const GameMessage::Type type = kind == "runover" ? GameMessage::MSG_DO_RUN_OVER
			: kind == "reverse" ? GameMessage::MSG_DO_REVERSE_MOVETO
			: (kind == "move" ? GameMessage::MSG_DO_MOVETO : GameMessage::MSG_DO_ARTILLERY_SLAYER);
		std::set<Int> done;
		for (size_t i = 0; i < s_mine.size(); ++i)
		{
			if (s_mine[i].helper || done.count(s_mine[i].group) > 0)
				continue;
			done.insert(s_mine[i].group);
			selectMine(s_mine[i].group);
			GameMessage *order = TheMessageStream->appendMessage(type);
			order->appendLocationArgument(s_mine[i].to);
		}
		s_ordered = TRUE;
		s_orderFrame = TheGameLogic->getFrame();
	}

	// Reverse: each unit gets a plain move back to where it started.
	void giveBack()
	{
		for (size_t i = 0; i < s_mine.size(); ++i)
		{
			if (s_mine[i].helper)
				continue;
			GameMessage *select = TheMessageStream->appendMessage(GameMessage::MSG_CREATE_SELECTED_GROUP_NO_SOUND);
			select->appendBooleanArgument(TRUE);
			select->appendObjectIDArgument(s_mine[i].id);
			GameMessage *order = TheMessageStream->appendMessage(GameMessage::MSG_DO_MOVETO);
			order->appendLocationArgument(s_mine[i].home);
		}
		s_backGiven = TRUE;
	}

	void giveStop()
	{
		selectMine(-1);
		TheMessageStream->appendMessage(GameMessage::MSG_DO_STOP);
		for (size_t i = 0; i < s_mine.size(); ++i)
		{
			const Object *obj = TheGameLogic->findObjectByID(s_mine[i].id);
			if (obj)
				s_mine[i].stopPos = *obj->getPosition();
		}
		s_stopped = TRUE;
	}

	void measureRunOver()
	{
		const UnsignedInt now = TheGameLogic->getFrame();
		for (size_t i = 0; i < s_mine.size(); ++i)
		{
			Track &track = s_mine[i];
			const Object *obj = TheGameLogic->findObjectByID(track.id);
			if (obj == nullptr || track.helper)
				continue;
			const Coord3D &pos = *obj->getPosition();
			track.spotNow = flatDistance(pos, track.to);
			Int together = 0;
			for (size_t j = 0; j < s_mine.size(); ++j)
				if (!s_mine[j].helper && s_mine[j].group == track.group)
					++together;
			if (track.arrivedAfter < 0 && track.spotNow <= ARRIVE_TOLERANCE + 30.0f * (together - 1))
				track.arrivedAfter = (Int)(now - s_orderFrame);
			const Real length = flatDistance(track.home, track.to);
			if (length > 1.0f)
			{
				const Real side = fabs((track.to.x - track.home.x) * (pos.y - track.home.y) - (track.to.y - track.home.y) * (pos.x - track.home.x)) / length;
				track.offCourse = max(track.offCourse, side);
			}
			if (s_stopped)
				track.afterStop = max(track.afterStop, flatDistance(pos, track.stopPos));
			// Rear first or nose first: the way it moves against the way it faces.
			const PhysicsBehavior *physics = obj->getPhysics();
			if (s_ordered && physics && physics->getVelocityMagnitude() * LOGICFRAMES_PER_SECOND > 3.0f)
			{
				const Coord3D *v = physics->getVelocity();
				const Coord3D *facing = obj->getUnitDirectionVector2D();
				const Int leg = s_backGiven ? 1 : 0;
				if (facing->x * v->x + facing->y * v->y < 0.0f)
					++track.backFrames[leg];
				else
					++track.noseFrames[leg];
			}
		}
		for (size_t i = 0; i < s_enemies.size(); ++i)
		{
			Track &track = s_enemies[i];
			Object *obj = TheGameLogic->findObjectByID(track.id);
			if (track.deadAfter < 0 && obj && !obj->isEffectivelyDead())
			{
				const Bool hiddenNow = obj->testStatus(OBJECT_STATUS_STEALTHED) && !obj->testStatus(OBJECT_STATUS_DETECTED);
				track.moved = max(track.moved, flatDistance(*obj->getPosition(), track.home));
				for (size_t j = 0; j < s_mine.size(); ++j)
				{
					Object *mine = TheGameLogic->findObjectByID(s_mine[j].id);
					if (mine == nullptr || s_mine[j].helper)
						continue;
					const Real d = flatDistance(*mine->getPosition(), *obj->getPosition());
					if (d < track.mineNearest)
					{
						track.mineNearest = d;
						const Coord3D *dir = mine->getUnitDirectionVector2D();
						track.nearSide = fabs(dir->x * (obj->getPosition()->y - mine->getPosition()->y) - dir->y * (obj->getPosition()->x - mine->getPosition()->x));
						track.nearSpeed = mine->getPhysics() ? mine->getPhysics()->getVelocityMagnitude() * LOGICFRAMES_PER_SECOND : 0.0f;
					}
					const AIUpdateInterface *ai = mine->getAI();
					if (ai && ai->friend_getRunOverVictim() == obj->getID())
						track.chased = TRUE;
					if (ai && ai->friend_getRunOverGivenUp() == obj->getID() && track.givenUpAt < 0)
						track.givenUpAt = d;
					if (d <= 110.0f)
					{
						track.hiddenNear = track.hiddenNear || hiddenNow;
						track.wantedNear = track.wantedNear || (ai && ai->friend_isRunOverVictim(obj));
					}
				}
			}
			if (track.deadAfter >= 0 || (obj && !obj->isEffectivelyDead()))
				continue;
			track.deadAfter = (Int)(now - s_phaseFrame);
			const DamageInfo *info = (obj && obj->getBodyModule()) ? obj->getBodyModule()->getLastDamageInfo() : nullptr;
			track.crushed = info != nullptr && (info->in.m_damageType == DAMAGE_CRUSH || info->in.m_deathType == DEATH_CRUSHED);
			if (info != nullptr && !track.crushed)
			{
				const Object *source = TheGameLogic->findObjectByID(info->in.m_sourceID);
				track.killer = std::string(source ? source->getTemplate()->getName().str() : "something gone") + " (damage type " + number((Real)info->in.m_damageType) + ")";
			}
		}
	}

	std::string labelOf(ObjectID id)
	{
		for (size_t i = 0; i < s_mine.size(); ++i)
			if (s_mine[i].id == id)
				return s_mine[i].label;
		for (size_t i = 0; i < s_enemies.size(); ++i)
			if (s_enemies[i].id == id)
				return s_enemies[i].label;
		const Object *obj = TheGameLogic->findObjectByID(id);
		return obj ? obj->getTemplate()->getName().str() : "something gone";
	}

	// Numbers as in AIUpdate's RepairReturnMode.
	const char *repairModeName(Int mode)
	{
		switch (mode)
		{
			case 1: return "heals where it is";
			case 2: return "repair point";
			case 3: return "barracks";
			case 4: return "airfield";
			case 5: return "repair vehicle";
			case 6: return "home";
			default: return "nothing";
		}
	}

	Real healthPercent(const Object *obj)
	{
		const BodyModuleInterface *body = obj->getBodyModule();
		return 100.0f * body->getHealth() / max(1.0f, body->getMaxHealth());
	}

	void measureRepair()
	{
		const UnsignedInt now = TheGameLogic->getFrame();
		for (size_t i = 0; i < s_mine.size(); ++i)
		{
			Track &track = s_mine[i];
			const Object *obj = TheGameLogic->findObjectByID(track.id);
			if (obj == nullptr || track.helper || obj->getAI() == nullptr)
				continue;
			const Coord3D &pos = *obj->getPosition();
			track.endHome = flatDistance(pos, track.home);
			track.maxAway = max(track.maxAway, track.endHome);
			if (s_stopped)
				track.afterStop = max(track.afterStop, flatDistance(pos, track.stopPos));
			if (!s_ordered)
				continue;
			if (track.healedAfter < 0 && healthPercent(obj) >= 99.9f)
				track.healedAfter = (Int)(now - s_orderFrame);
			const Int mode = obj->getAI()->friend_getRepairMode();
			const ObjectID place = obj->getAI()->friend_getRepairPlace();
			if (mode != 0 && (mode != track.lastMode || place != track.lastPlace))
			{
				const std::string where = mode == 1 ? std::string("self") : (place != INVALID_ID ? labelOf(place) : std::string("home"));
				if (track.firstMode == 0)
				{
					track.firstMode = mode;
					track.firstPlace = where;
				}
				track.plan += std::string(track.plan.empty() ? "" : ", then ") + repairModeName(mode) + (mode == 1 || mode == 6 ? std::string() : " " + where);
			}
			if (mode == 6 && track.lastMode != 6)
			{
				track.homeFrame = now;
				track.homeFrom = pos;
			}
			if (mode == 6 && (Int)obj->getAI()->getCurrentStateID() != track.lastState)
			{
				track.lastState = (Int)obj->getAI()->getCurrentStateID();
				track.homeStates += " " + number((Real)track.lastState) + "@" + number((now - track.homeFrame) / (Real)LOGICFRAMES_PER_SECOND) + "s/" + number(flatDistance(pos, track.homeFrom));
			}
			if (mode != 6 && track.lastMode == 6 && track.homeEnd.empty())
				track.homeEnd = "the trip home ended after " + number((now - track.homeFrame) / (Real)LOGICFRAMES_PER_SECOND) + " s" + ", " + number(flatDistance(pos, track.homeFrom))
					+ " from where it set off, in AI state " + number((Real)obj->getAI()->getCurrentStateID()) + (obj->getAI()->isMoving() ? ", moving" : ", not moving")
					+ (obj->getContainedBy() ? ", inside" : "") + "; states" + track.homeStates;
			track.lastMode = mode;
			track.lastPlace = place;
			if (track.healedAfter >= 0 && track.backAfter < 0 && mode == 0 && track.endHome <= HOME_TOLERANCE)
				track.backAfter = (Int)(now - s_orderFrame);
		}
	}

	// Repair: the places marked doomed go, on cue.
	void destroyDoomed()
	{
		for (int side = 0; side < 2; ++side)
		{
			std::vector<Track> &tracks = side == 0 ? s_mine : s_enemies;
			for (size_t i = 0; i < tracks.size(); ++i)
			{
				Object *obj = TheGameLogic->findObjectByID(tracks[i].id);
				if (!tracks[i].doomed || obj == nullptr)
					continue;
				obj->getBodyModule()->setIndestructible(FALSE);
				tracks[i].stopPos = *obj->getPosition();	// where it died: its pilot comes out there
				obj->kill();
			}
		}
		s_destroyed = TRUE;
	}

	// Hold ground: whether a unit of mine is one a step is for.
	Bool isForStep(size_t i, Bool onlyMarked)
	{
		Bool anyMarked = FALSE;
		for (size_t k = 0; k < s_mine.size(); ++k)
			if (!s_mine[k].helper && std::find(s_mine[k].flags.begin(), s_mine[k].flags.end(), "hold") != s_mine[k].flags.end())
				anyMarked = TRUE;
		const Bool marked = std::find(s_mine[i].flags.begin(), s_mine[i].flags.end(), "hold") != s_mine[i].flags.end();
		return !s_mine[i].helper && (!onlyMarked || !anyMarked || marked);
	}

	void selectForStep(Bool onlyMarked, Int only = -1)
	{
		GameMessage *select = TheMessageStream->appendMessage(GameMessage::MSG_CREATE_SELECTED_GROUP_NO_SOUND);
		select->appendBooleanArgument(TRUE);
		for (size_t i = 0; i < s_mine.size(); ++i)
			if (isForStep(i, onlyMarked) && (only < 0 || (size_t)only == i))
				select->appendObjectIDArgument(s_mine[i].id);
	}

	void doHoldSteps()
	{
		const Case &test = s_cases[s_current];
		const UnsignedInt now = TheGameLogic->getFrame();
		while (s_nextStep < test.steps.size() && now >= s_orderFrame + REAL_TO_INT(test.steps[s_nextStep].at * LOGICFRAMES_PER_SECOND))
		{
			const Step &step = test.steps[s_nextStep++];
			const Bool onlyMarked = step.action == "hold";
			if (step.action == "hold" || step.action == "holdall")
			{
				// As the player does it: the button or Shift+G, then a click on the spot (or on its own spot).
				for (size_t i = 0; i < s_mine.size(); ++i)
				{
					const Object *obj = TheGameLogic->findObjectByID(s_mine[i].id);
					if (step.spot || obj == nullptr || !isForStep(i, onlyMarked))
						continue;
					selectForStep(onlyMarked, (Int)i);
					GameMessage *order = TheMessageStream->appendMessage(GameMessage::MSG_DO_HOLD_GROUND);
					order->appendLocationArgument(*obj->getPosition());
				}
				if (step.spot)
				{
					selectForStep(onlyMarked);
					Coord3D to;
					to.set(step.x, step.y, TheTerrainLogic->getGroundHeight(step.x, step.y));
					GameMessage *order = TheMessageStream->appendMessage(GameMessage::MSG_DO_HOLD_GROUND);
					order->appendLocationArgument(to);
				}
				// From here on, how far each one goes on.
				for (size_t i = 0; i < s_mine.size(); ++i)
				{
					const Object *obj = TheGameLogic->findObjectByID(s_mine[i].id);
					if (obj)
						s_mine[i].stopPos = *obj->getPosition();
					s_mine[i].afterStop = 0.0f;
					if (step.spot)
						s_mine[i].anchored = FALSE;
				}
				s_stopped = TRUE;
				s_stepFrame = now;
			}
			else
			{
				ObjectID target = INVALID_ID;
				for (size_t e = 0; e < s_enemies.size() && target == INVALID_ID; ++e)
					if (s_enemies[e].role == "target")
						target = s_enemies[e].id;
				selectForStep(FALSE);
				Coord3D to;
				to.set(step.x, step.y, TheTerrainLogic->getGroundHeight(step.x, step.y));
				if (step.action == "move")
					TheMessageStream->appendMessage(GameMessage::MSG_DO_MOVETO)->appendLocationArgument(to);
				else if (step.action == "slayer")
					TheMessageStream->appendMessage(GameMessage::MSG_DO_ARTILLERY_SLAYER)->appendLocationArgument(to);
				else if (step.action == "reverse")
					TheMessageStream->appendMessage(GameMessage::MSG_DO_REVERSE_MOVETO)->appendLocationArgument(to);
				else if (step.action == "runover")
					TheMessageStream->appendMessage(GameMessage::MSG_DO_RUN_OVER)->appendLocationArgument(to);
				else if (step.action == "waypoint")
					TheMessageStream->appendMessage(GameMessage::MSG_ADD_WAYPOINT)->appendLocationArgument(to);
				else if (step.action == "repair")
					TheMessageStream->appendMessage(GameMessage::MSG_DO_REPAIR_RETURN);
				else if (step.action == "pilotmove")
				{
					// Pilots: the player sends my pilots somewhere, in place of their own run.
					GameMessage *select = TheMessageStream->appendMessage(GameMessage::MSG_CREATE_SELECTED_GROUP_NO_SOUND);
					select->appendBooleanArgument(TRUE);
					for (size_t p = 0; p < s_pilots.size(); ++p)
						if (s_pilots[p].mine && !s_pilots[p].gone)
							select->appendObjectIDArgument(s_pilots[p].id);
					TheMessageStream->appendMessage(GameMessage::MSG_DO_MOVETO)->appendLocationArgument(to);
				}
				else if (step.action == "attack")
					TheMessageStream->appendMessage(GameMessage::MSG_DO_ATTACK_OBJECT)->appendObjectIDArgument(target);
				else if (step.action == "stop")
					TheMessageStream->appendMessage(GameMessage::MSG_DO_STOP);
				else if (step.action == "guard")
				{
					const Object *first = nullptr;
					for (size_t i = 0; i < s_mine.size() && first == nullptr; ++i)
						if (!s_mine[i].helper)
							first = TheGameLogic->findObjectByID(s_mine[i].id);
					if (first)
					{
						GameMessage *order = TheMessageStream->appendMessage(GameMessage::MSG_DO_GUARD_POSITION);
						order->appendLocationArgument(*first->getPosition());
						order->appendIntegerArgument(GUARDMODE_NORMAL);
					}
				}
				else
					s_error = "unknown step " + step.action;
				if (step.action == "pilotmove")
				{
					s_stepFrame = now;
					continue;
				}
				// Stop and Guard leave it where it is: where it started still counts.
				if (step.action != "stop" && step.action != "guard")
					for (size_t i = 0; i < s_mine.size(); ++i)
						s_mine[i].anchored = FALSE;
				s_stepFrame = now;
			}
		}
	}

	void measureHold()
	{
		const UnsignedInt now = TheGameLogic->getFrame();
		for (size_t i = 0; i < s_mine.size(); ++i)
		{
			Track &track = s_mine[i];
			Object *obj = TheGameLogic->findObjectByID(track.id);
			if (obj == nullptr || track.helper || obj->getAI() == nullptr || obj->isEffectivelyDead())
				continue;
			BodyModuleInterface *body = obj->getBodyModule();
			// Healed after each hit, except one that starts damaged on purpose (hp:N, for Repair and Return).
			if (flagValue(track.flags, "hp").empty() && body->getHealth() < body->getMaxHealth() - 0.5f)
			{
				if (track.hits++ == 0)
					track.firstHit = (Int)(now - s_orderFrame);
				body->setInitialHealth(100);
			}
			const Coord3D &pos = *obj->getPosition();
			track.endHome = flatDistance(pos, track.home);
			track.maxAway = max(track.maxAway, track.endHome);
			if (s_stopped)
				track.afterStop = max(track.afterStop, flatDistance(pos, track.stopPos));
			if (track.firedAt < 0.0f && obj->getLastShotFiredFrame() != track.lastShot)
				track.firedAt = 0.0f;
			// Where an order of mine took it is where it should stay.
			if (!track.anchored)
			{
				track.anchor = pos;
				if (now > s_stepFrame + LOGICFRAMES_PER_SECOND && obj->getAI()->isIdle() && !obj->getAI()->isMoving())
				{
					track.anchored = TRUE;
					track.arrivedAfter = (Int)(now - s_orderFrame);
				}
			}
			else
				track.holdAway = max(track.holdAway, flatDistance(pos, track.anchor));
		}
		// Attackers shoot at the unit of mine they are given, from their own range, and may run off later.
		for (size_t e = 0; e < s_enemies.size(); ++e)
		{
			Track &track = s_enemies[e];
			Object *obj = TheGameLogic->findObjectByID(track.id);
			if (obj == nullptr || obj->isEffectivelyDead())
			{
				if (track.deadAfter < 0)
					track.deadAfter = (Int)(now - s_orderFrame);
				continue;
			}
			const std::string shoots = flagValue(track.flags, "shoots");
			if (shoots.empty() || obj->getAI() == nullptr)
				continue;
			const std::string at = flagValue(track.flags, "at");
			const std::string away = flagValue(track.flags, "away");
			const size_t victim = (size_t)max(1, atoi(shoots.c_str())) - 1;
			if (!track.shooting && victim < s_mine.size() && now >= s_orderFrame + REAL_TO_INT((Real)atof(at.c_str()) * LOGICFRAMES_PER_SECOND))
			{
				Object *mine = TheGameLogic->findObjectByID(s_mine[victim].id);
				obj->getAI()->setAttitude(ATTITUDE_NORMAL);
				if (mine)
					obj->getAI()->aiAttackObject(mine, NO_MAX_SHOTS_LIMIT, CMD_FROM_SCRIPT);
				track.shooting = TRUE;
			}
			if (track.shooting && !track.gone && !away.empty() && now >= s_orderFrame + REAL_TO_INT((Real)atof(away.c_str()) * LOGICFRAMES_PER_SECOND))
			{
				Coord3D to = track.away;
				to.z = TheTerrainLogic->getGroundHeight(to.x, to.y);
				obj->getAI()->aiMoveToPosition(&to, CMD_FROM_SCRIPT);
				track.gone = TRUE;
			}
		}
	}

	// Pilots: picks up each pilot that came out, then follows it.
	void measurePilots()
	{
		if (!s_destroyed)
			return;
		const UnsignedInt now = TheGameLogic->getFrame();
		for (Object *obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject())
		{
			// (ShockWave keeps a dead INFANTRY helper named ...PilotNoCanEnterDummyObject: not a pilot.)
			if (!obj->isKindOf(KINDOF_INFANTRY) || obj->isEffectivelyDead() || strstr(obj->getTemplate()->getName().str(), "Pilot") == nullptr)
				continue;
			Bool known = FALSE;
			for (size_t p = 0; p < s_pilots.size() && !known; ++p)
				known = s_pilots[p].id == obj->getID();
			if (known)
				continue;
			// It belongs to the nearest doomed vehicle of its side.
			Pilot pilot;
			pilot.id = obj->getID();
			pilot.mine = obj->getControllingPlayer() == ThePlayerList->getLocalPlayer();
			pilot.from = 0;
			Real best = 1.0e9f;
			const std::vector<Track> &side = pilot.mine ? s_mine : s_enemies;
			for (size_t i = 0; i < side.size(); ++i)
			{
				const Real d = flatDistance(*obj->getPosition(), side[i].stopPos);
				if (side[i].doomed && d < best)
				{
					best = d;
					pilot.from = i;
				}
			}
			pilot.landed = pilot.last = *obj->getPosition();
			pilot.landedAfter = -1;
			pilot.gone = FALSE;
			pilot.idle = FALSE;
			s_pilots.push_back(pilot);
		}
		for (size_t p = 0; p < s_pilots.size(); ++p)
		{
			Pilot &pilot = s_pilots[p];
			const Object *obj = TheGameLogic->findObjectByID(pilot.id);
			if (obj == nullptr || obj->isEffectivelyDead())
			{
				pilot.gone = TRUE;
				continue;
			}
			pilot.last = *obj->getPosition();
			pilot.idle = obj->getAI() && obj->getAI()->isIdle() && !obj->getAI()->isMoving();
			if (pilot.landedAfter < 0 && obj->getContainedBy() == nullptr && !obj->isSignificantlyAboveTerrain())
			{
				pilot.landedAfter = (Int)(now - s_orderFrame);
				pilot.landed = pilot.last;
			}
		}
	}

	void measure()
	{
		if (isPilotCase())
		{
			measurePilots();
			return;
		}
		if (isHoldCase())
		{
			measureHold();
			return;
		}
		if (isRepairCase())
		{
			measureRepair();
			return;
		}
		if (isRunOverCase())
		{
			measureRunOver();
			return;
		}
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

	std::string seconds(Int frames)
	{
		return number(frames / (Real)LOGICFRAMES_PER_SECOND) + " s";
	}

	Real backShare(const Track &track, Int leg)
	{
		const Int all = track.backFrames[leg] + track.noseFrames[leg];
		return all > 0 ? 100.0f * track.backFrames[leg] / all : 0.0f;
	}

	void judgeReverse(const Track &track, const std::string &who, const Object *obj)
	{
		const Case &test = s_cases[s_current];
		const Int moving = track.backFrames[0] + track.noseFrames[0];
		if (moving > LOGICFRAMES_PER_SECOND / 2)
		{
			if (track.facesFront)
				check(backShare(track, 0) <= 10.0f, who + "went nose first, backwards " + number(backShare(track, 0)) + "% of the time it moved");
			else
				check(backShare(track, 0) >= 90.0f, who + "backed up " + number(backShare(track, 0)) + "% of the time it moved");
		}
		else
			check(test.stopAfter >= 0.0f, who + "hardly moved");
		if (test.back)
		{
			const Real fromHome = flatDistance(*obj->getPosition(), track.home);
			check(s_backGiven, who + "was sent back with a plain move");
			check(backShare(track, 1) <= 10.0f, who + "drove back nose first, backwards " + number(backShare(track, 1)) + "% of the time");
			check(fromHome <= HOME_TOLERANCE, who + "ended " + number(fromHome) + " from its white circle");
		}
		s_verdict.push_back("note  " + who + "backwards " + number(backShare(track, 0)) + "% of " + seconds(moving) + " moving, up to "
			+ number(track.offCourse) + " off its line" + (test.back ? "; on the plain move back, backwards " + number(backShare(track, 1)) + "% of "
			+ seconds(track.backFrames[1] + track.noseFrames[1]) : std::string()));
	}

	void judgeRunOver()
	{
		const Case &test = s_cases[s_current];
		Int victims = 0, victimsRunOver = 0, safeRunOver = 0;
		for (size_t i = 0; i < s_enemies.size(); ++i)
		{
			if (s_enemies[i].role == "victim")
			{
				++victims;
				if (s_enemies[i].crushed)
					++victimsRunOver;
			}
			else if (s_enemies[i].role == "safe" && s_enemies[i].crushed)
				++safeRunOver;
		}
		if (victims > 0)
			check(victimsRunOver == victims, "run over " + number((Real)victimsRunOver) + " of the " + number((Real)victims) + " that have to be");
		if (hasRole("safe"))
			check(safeRunOver == 0, "run over though they must be left alone: " + number((Real)safeRunOver));

		for (size_t i = 0; i < s_mine.size(); ++i)
		{
			const Track &track = s_mine[i];
			if (track.helper)
				continue;
			const std::string who = number((Real)(i + 1)) + " " + track.label + ": ";
			const Object *obj = TheGameLogic->findObjectByID(track.id);
			if (obj == nullptr)
			{
				check(FALSE, who + "is gone");
				continue;
			}
			if (test.stopAfter >= 0.0f)
			{
				check(s_stopped, who + "was given Stop");
				check(track.afterStop <= ROLL_AFTER_STOP, who + "went " + number(track.afterStop) + " after Stop");
				check(track.arrivedAfter < 0, who + "stayed short of its destination");
			}
			else if (!test.free)
			{
				check(track.arrivedAfter >= 0, who + (track.arrivedAfter >= 0 ? "reached its destination after " + seconds(track.arrivedAfter)
					: "did not reach its destination, ended " + number(track.spotNow) + " from it"));
				if (test.limit > 0.0f && track.arrivedAfter >= 0)
					check(track.arrivedAfter <= test.limit * LOGICFRAMES_PER_SECOND, who + "took " + seconds(track.arrivedAfter)
						+ ", at most " + number(test.limit) + " s allowed");
			}
			if (test.manual && obj->getAI())
				check(!(obj->getAI()->getCurrentStateID() == AI_GUARD && obj->getAI()->getGuardMode() == GUARDMODE_GUARD_FLYING_UNITS_ONLY),
					who + "Guard Air was not switched on");
			Int nearby = 0, runOver = 0;
			for (size_t e = 0; e < s_enemies.size(); ++e)
			{
				if (s_enemies[e].lane != (Int)i || (s_enemies[e].role != "victim" && s_enemies[e].role != "prey"))
					continue;
				++nearby;
				if (s_enemies[e].crushed)
					++runOver;
			}
			if (isReverseCase())
			{
				judgeReverse(track, who, obj);
				continue;
			}
			s_verdict.push_back("note  " + who + "ran over " + number((Real)runOver) + " of " + number((Real)nearby)
				+ " near its way, up to " + number(track.offCourse) + " off its line");
		}
	}

	void judgeRepair()
	{
		const Case &test = s_cases[s_current];
		Int together = 0;
		for (size_t i = 0; i < s_mine.size(); ++i)
			if (!s_mine[i].helper)
				++together;
		for (size_t i = 0; i < s_mine.size(); ++i)
		{
			const Track &track = s_mine[i];
			if (track.helper)
				continue;
			const std::string who = number((Real)(i + 1)) + " " + track.label + ": ";
			const Object *obj = TheGameLogic->findObjectByID(track.id);
			if (obj == nullptr)
			{
				check(FALSE, who + "is gone");
				continue;
			}
			const Real hp = healthPercent(obj);
			const Int modeNow = obj->getAI() ? obj->getAI()->friend_getRepairMode() : 0;
			if (track.via == "none" || track.via.empty())
			{
				check(track.firstMode == 0, who + (track.firstMode == 0 ? std::string("did not set off to get fixed") : "picked " + track.plan));
				check(track.maxAway <= STOP_TOLERANCE, who + "stayed where it was (moved " + number(track.maxAway) + ")");
				continue;
			}
			check(track.firstPlace == track.via, who + "picked first: " + (track.firstMode ? track.firstPlace : std::string("nothing"))
				+ (track.firstPlace == track.via ? std::string() : " (should be " + track.via + ")"));
			if (!track.then.empty())
				check(track.plan.find(track.then) != std::string::npos, who + "then picked " + track.then);
			if (test.stopAfter >= 0.0f)
			{
				check(s_stopped, who + "was given Stop");
				check(track.afterStop <= ROLL_AFTER_STOP, who + "went " + number(track.afterStop) + " after Stop");
				check(modeNow == 0, who + "gave up Repair and Return after Stop");
				continue;
			}
			check(track.healedAfter >= 0, who + (track.healedAfter >= 0 ? "fully fixed after " + seconds(track.healedAfter)
				: "not fully fixed: " + number(hp) + "%"));
			if (track.via == "self")
				check(track.maxAway <= STOP_TOLERANCE, who + "healed where it stood (moved " + number(track.maxAway) + ")");
			else
			{
				const Real tolerance = HOME_TOLERANCE + 30.0f * (together - 1);
				check(track.endHome <= tolerance, who + (track.backAfter >= 0 ? "back where it started after " + seconds(track.backAfter)
					: "ended " + number(track.endHome) + " from where it started"));
				if (test.limit > 0.0f && track.backAfter >= 0)
					check(track.backAfter <= test.limit * LOGICFRAMES_PER_SECOND, who + "took " + seconds(track.backAfter)
						+ ", at most " + number(test.limit) + " s allowed");
			}
			check(modeNow == 0, who + "Repair and Return has finished");
		}
		for (size_t i = 0; i < s_mine.size(); ++i)
			if (!s_mine[i].helper)
				s_verdict.push_back("note  " + number((Real)(i + 1)) + " " + s_mine[i].label + ": started at " + number(s_mine[i].hpStart)
					+ "%; " + (s_mine[i].plan.empty() ? std::string("picked nothing") : s_mine[i].plan) + "; furthest " + number(s_mine[i].maxAway) + " from where it started"
					+ (s_mine[i].homeEnd.empty() ? std::string() : "; " + s_mine[i].homeEnd));
	}

	// Pilots. On the doomed vehicle: pilot:LABEL (climbs into that vehicle), pilot:base (runs to the
	// Command Center labelled base and waits there), pilot:stays (stays where it landed), pilot:there
	// (goes where the pilotmove step sent it, and stays).
	void judgePilots()
	{
		const Case &test = s_cases[s_current];
		for (int side = 0; side < 2; ++side)
		{
			const std::vector<Track> &tracks = side == 0 ? s_mine : s_enemies;
			for (size_t i = 0; i < tracks.size(); ++i)
			{
				if (!tracks[i].helper)
					continue;
				const Object *obj = TheGameLogic->findObjectByID(tracks[i].id);
				const Int rank = obj ? (Int)obj->getVeterancyLevel() : -1;
				if (rank != tracks[i].rankAtStart && obj && obj->isKindOf(KINDOF_VEHICLE))
					s_verdict.push_back("note  " + tracks[i].label + ": rank " + number((Real)tracks[i].rankAtStart) + " -> " + number((Real)rank));
			}
		}
		for (int side = 0; side < 2; ++side)
		{
			const std::vector<Track> &tracks = side == 0 ? s_mine : s_enemies;
			for (size_t i = 0; i < tracks.size(); ++i)
			{
				const std::string expect = flagValue(tracks[i].flags, "pilot");
				if (!tracks[i].doomed || expect.empty())
					continue;
				const std::string who = (side == 0 ? "my " : "the enemy's ") + tracks[i].label + "'s pilot: ";
				const Pilot *pilot = nullptr;
				for (size_t p = 0; p < s_pilots.size() && pilot == nullptr; ++p)
					if (s_pilots[p].mine == (side == 0) && s_pilots[p].from == i)
						pilot = &s_pilots[p];
				if (pilot == nullptr)
				{
					check(FALSE, who + "came out");
					continue;
				}
				s_verdict.push_back("note  " + who + (pilot->landedAfter >= 0 ? "on the ground after " + number(pilot->landedAfter / (Real)LOGICFRAMES_PER_SECOND) + " s, " : std::string("never landed, "))
					+ (pilot->gone ? std::string("gone") : "ended " + number(flatDistance(pilot->last, pilot->landed)) + " from where it landed" + (pilot->idle ? ", idle" : ", still busy")));
				if (expect == "stays")
				{
					check(!pilot->gone, who + "is still there");
					check(flatDistance(pilot->last, pilot->landed) <= 30.0f, who + "stayed where it landed");
				}
				else if (expect == "there")
				{
					Coord3D target;
					target.zero();
					for (size_t s = 0; s < test.steps.size(); ++s)
						if (test.steps[s].action == "pilotmove")
							target.set(test.steps[s].x, test.steps[s].y, 0.0f);
					check(!pilot->gone, who + "is still there");
					check(flatDistance(pilot->last, target) <= 40.0f, who + "went where I sent it: " + number(flatDistance(pilot->last, target)) + " from the spot");
				}
				else
				{
					// A place (vehicle or Command Center) of the pilot's side, by label.
					const Track *place = nullptr;
					for (size_t k = 0; k < tracks.size() && place == nullptr; ++k)
						if (tracks[k].helper && tracks[k].label == expect)
							place = &tracks[k];
					const Object *placeObj = place ? TheGameLogic->findObjectByID(place->id) : nullptr;
					if (placeObj == nullptr)
					{
						check(FALSE, who + "has a place labelled " + expect);
						continue;
					}
					if (placeObj->isKindOf(KINDOF_STRUCTURE))
					{
						check(!pilot->gone, who + "is still there");
						check(flatDistance(pilot->last, *placeObj->getPosition()) <= 200.0f,
							who + "waits at the " + expect + ": " + number(flatDistance(pilot->last, *placeObj->getPosition())) + " from its middle");
						check(pilot->idle, who + "stands idle there");
					}
					else
					{
						check(pilot->gone, who + "climbed in somewhere");
						check((Int)placeObj->getVeterancyLevel() > place->rankAtStart, who + "climbed into the " + expect + " (its rank went up)");
						for (size_t k = 0; k < tracks.size(); ++k)
						{
							const Object *other = TheGameLogic->findObjectByID(tracks[k].id);
							if (&tracks[k] != place && tracks[k].helper && other && other->isKindOf(KINDOF_VEHICLE))
								check((Int)other->getVeterancyLevel() == tracks[k].rankAtStart, who + "left the " + tracks[k].label + " alone");
						}
					}
				}
			}
		}
	}

	void judgeHold()
	{
		if (hasRole("target"))
			check(livingWithRole("target") == 0, "enemies to be destroyed, still alive: " + number((Real)livingWithRole("target")));
		for (size_t i = 0; i < s_mine.size(); ++i)
		{
			const Track &track = s_mine[i];
			const Object *obj = TheGameLogic->findObjectByID(track.id);
			if (track.helper)
				continue;
			const std::string who = number((Real)(i + 1)) + " " + track.label + ": ";
			if (obj == nullptr || obj->getAI() == nullptr)
			{
				check(FALSE, who + "is gone");
				continue;
			}
			const Bool holding = obj->getAI()->isHoldingGround();
			s_verdict.push_back("note  " + who + (holding ? "holding" : "not holding") + ", went up to " + number(track.maxAway) + " from where it started"
				+ (track.arrivedAfter >= 0 ? ", got there after " + number(track.arrivedAfter / (Real)LOGICFRAMES_PER_SECOND) + " s, up to " + number(track.holdAway) + " from where my order left it" : std::string())
				+ ", hit " + number((Real)track.hits) + " times" + (track.firstHit >= 0 ? " (first after " + number(track.firstHit / (Real)LOGICFRAMES_PER_SECOND) + " s)" : std::string()) + ", " + (track.firedAt >= 0.0f ? "fired" : "never fired")
				+ (s_stopped ? ", " + number(track.afterStop) + " after the last Hold Ground" : std::string()));
			if (hasFlag(track, "hit"))
				check(track.hits > 0, who + "was shot at (" + number((Real)track.hits) + " hits)");
			// Sent somewhere: a hit on the way proves nothing, a moving unit never chases.
			if (hasFlag(track, "hit") && track.arrivedAfter >= 0)
				check(track.firstHit >= track.arrivedAfter, who + "was first hit after it got there");
			if (hasFlag(track, "stays"))
				check(track.holdAway <= HOLD_TOLERANCE, who + "stayed put: at most " + number(track.holdAway) + " from where it stood");
			// Sent somewhere by an order: the chase counts from where the order left it.
			if (hasFlag(track, "chases") && track.arrivedAfter >= 0)
				check(track.holdAway >= CHASE_DISTANCE, who + "went after the attacker: up to " + number(track.holdAway) + " from where my order left it");
			else if (hasFlag(track, "chases"))
				check(track.maxAway >= CHASE_DISTANCE, who + "went after the attacker: up to " + number(track.maxAway) + " from where it started");
			if (hasFlag(track, "fires"))
				check(track.firedAt >= 0.0f, who + "fired");
			if (hasFlag(track, "holding"))
				check(holding, who + "is holding ground at the end");
			if (hasFlag(track, "free"))
				check(!holding, who + "is not holding ground at the end");
			if (hasFlag(track, "arrives"))
				check(track.arrivedAfter >= 0, who + "got where it was sent");
			const std::string stops = flagValue(track.flags, "stopsafter");
			if (!stops.empty())
				check(track.afterStop <= (Real)atof(stops.c_str()), who + "went " + number(track.afterStop) + " after Hold Ground");
		}
	}

	void judge(Bool timedOut)
	{
		s_verdict.clear();
		s_passed = TRUE;
		if (!s_error.empty())
			check(FALSE, s_error);
		if (timedOut)
			check(FALSE, "not finished after " + number(TIMEOUT_FRAMES / (Real)LOGICFRAMES_PER_SECOND) + " s");
		if (isPilotCase())
		{
			judgePilots();
			return;
		}
		if (isHoldCase())
		{
			judgeHold();
			return;
		}
		if (isRepairCase())
		{
			judgeRepair();
			return;
		}
		if (isRunOverCase())
		{
			judgeRunOver();
			return;
		}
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
		// Run over: who is left, and whether my side could see them.
		for (size_t i = 0; isRunOverCase() && i < s_enemies.size(); ++i)
		{
			const Object *obj = TheGameLogic->findObjectByID(s_enemies[i].id);
			if (s_enemies[i].deadAfter >= 0 || obj == nullptr || s_enemies[i].role == "building")
				continue;
			const Bool hidden = obj->testStatus(OBJECT_STATUS_STEALTHED) && !obj->testStatus(OBJECT_STATUS_DETECTED);
			s_verdict.push_back("note  " + s_enemies[i].role + " " + number((Real)(i + 1)) + " " + s_enemies[i].label + " is alive"
				+ (hidden ? ", hidden" : "") + (explodesWhenRunOver(obj) ? ", would blow up if run over" : "") + (s_enemies[i].hiddenNear ? ", was hidden when one of mine came near" : "")
				+ ", nearest " + number(s_enemies[i].mineNearest) + " (" + number(s_enemies[i].nearSide) + " beside its heading, at speed " + number(s_enemies[i].nearSpeed) + ")"
				+ (s_enemies[i].wantedNear ? ", a victim" : ", never a victim") + (s_enemies[i].chased ? ", chased" : ", never chased")
				+ ", moved " + number(s_enemies[i].moved)
				+ (s_enemies[i].givenUpAt >= 0.0f ? ", given up " + number(s_enemies[i].givenUpAt) + " away" : std::string())
				+ (obj->getContainedBy() ? ", inside" : ""));
		}
		for (size_t i = 0; i < s_enemies.size(); ++i)
			if (s_enemies[i].deadAfter >= 0)
				s_verdict.push_back("note  " + s_enemies[i].role + " " + number((Real)(i + 1)) + " died after "
					+ number(s_enemies[i].deadAfter / (Real)LOGICFRAMES_PER_SECOND) + " s"
					+ (isRunOverCase() ? (s_enemies[i].crushed ? std::string(", run over") : ", not run over, last hit by " + s_enemies[i].killer) : ", my first unit at "
					+ number(s_enemies[i].deadAtProgress) + (s_enemies[i].deadReturning ? " (heading home or there)" : " (heading out)")));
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
			s_ordered = s_stopped = s_backGiven = FALSE;
			s_wantOrder = !s_cases[s_current].manual || s_unattended;
			s_orderFrame = now;
			s_orderAt = now + REAL_TO_INT(s_cases[s_current].delay * LOGICFRAMES_PER_SECOND);
			if (s_wantOrder && now >= s_orderAt)
				giveOrder();
			s_quietSince = now;
			setPhase(PHASE_RUN);
			break;

		case PHASE_RUN:
		{
			if (s_wantOrder && !s_ordered && now >= s_orderAt)
				giveOrder();
			if (s_ordered && (isHoldCase() || isPilotCase()))
				doHoldSteps();
			if (s_ordered && !s_stopped && s_cases[s_current].stopAfter >= 0.0f
				&& now >= s_orderFrame + REAL_TO_INT(s_cases[s_current].stopAfter * LOGICFRAMES_PER_SECOND))
				giveStop();
			if (s_ordered && !s_destroyed && s_cases[s_current].destroyAfter >= 0.0f
				&& now >= s_orderFrame + REAL_TO_INT(s_cases[s_current].destroyAfter * LOGICFRAMES_PER_SECOND))
				destroyDoomed();
			measure();
			Bool quiet = !s_wantOrder || s_ordered;
			if (isRepairCase() && s_cases[s_current].destroyAfter >= 0.0f && !s_destroyed && s_ordered)
				quiet = FALSE;
			if ((isHoldCase() || isPilotCase()) && s_ordered && (s_nextStep < s_cases[s_current].steps.size()
				|| now < s_orderFrame + REAL_TO_INT(s_cases[s_current].watch * LOGICFRAMES_PER_SECOND)))
				quiet = FALSE;
			// Pilots: not over before the destruction, nor while a pilot is still in the air or on its way.
			if (isPilotCase() && (!s_destroyed || (s_pilots.empty() && now < s_orderFrame + REAL_TO_INT((s_cases[s_current].destroyAfter + 3.0f) * LOGICFRAMES_PER_SECOND))))
				quiet = FALSE;
			for (size_t p = 0; p < s_pilots.size(); ++p)
				if (!s_pilots[p].gone && (!s_pilots[p].idle || s_pilots[p].landedAfter < 0))
					quiet = FALSE;
			for (size_t i = 0; i < s_mine.size(); ++i)
			{
				Object *obj = TheGameLogic->findObjectByID(s_mine[i].id);
				// Hold ground: one told to guard never goes idle; standing guard is quiet enough.
				const Bool guarding = isHoldCase() && obj && obj->getAI() && obj->getAI()->getCurrentStateID() == AI_GUARD && !obj->getAI()->isMoving();
				if (obj && !s_mine[i].helper && obj->getAI() && (!obj->getAI()->isIdle() || obj->getAI()->isMoving()) && !guarding)
					quiet = FALSE;
				// Healing where it stands looks idle.
				if (obj && !s_mine[i].helper && obj->getAI() && isRepairCase() && obj->getAI()->friend_getRepairMode() != 0)
					quiet = FALSE;
			}
			if (!quiet)
				s_quietSince = now;

			// A manual case is over when the player says so.
			if (s_cases[s_current].manual && !s_unattended)
				break;
			const Bool timedOut = now > s_phaseFrame + TIMEOUT_FRAMES;
			// Reverse: once there, a plain move back, judged with the rest.
			if (!timedOut && s_cases[s_current].back && !s_backGiven && s_ordered && now > s_quietSince + QUIET_FRAMES)
			{
				giveBack();
				s_quietSince = now;
				break;
			}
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
	if (state & (KEY_STATE_CONTROL | KEY_STATE_ALT | KEY_STATE_SHIFT))
		return FALSE;
	if (key == KEY_T)
	{
		startTyping(FALSE);
		return TRUE;
	}
	if (key == KEY_TAB)
	{
		// Fast forward: let the game run 4 times as fast, until Tab again.
		s_fast = !s_fast;
		if (s_fast)
		{
			s_normalFps = TheFramePacer->getFramesPerSecondLimit();
			s_normalLogicFps = TheFramePacer->getLogicTimeScaleFps();
			TheFramePacer->setFramesPerSecondLimit(max(s_normalFps, FAST_FPS));
			TheFramePacer->setLogicTimeScaleFps(FAST_FPS);
		}
		else
		{
			TheFramePacer->setFramesPerSecondLimit(s_normalFps);
			TheFramePacer->setLogicTimeScaleFps(s_normalLogicFps);
		}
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
		if (s_phase >= PHASE_SETTLE && isHoldCase())
		{
			for (size_t i = 0; i < s_mine.size(); ++i)
			{
				const Object *obj = TheGameLogic->findObjectByID(s_mine[i].id);
				if (s_mine[i].helper || obj == nullptr || obj->getAI() == nullptr)
					continue;
				text.push_back(std::make_pair(number((Real)(i + 1)) + " " + s_mine[i].label + ": " + (obj->getAI()->isHoldingGround() ? "HOLDING" : "not holding")
					+ ", hit " + number((Real)s_mine[i].hits) + " times, " + number(s_mine[i].endHome) + " from its white circle", unitColor(i)));
			}
		}
		else if (s_phase >= PHASE_SETTLE && isRepairCase())
		{
			for (size_t i = 0; i < s_mine.size(); ++i)
			{
				const Object *obj = TheGameLogic->findObjectByID(s_mine[i].id);
				if (s_mine[i].helper || obj == nullptr || obj->getAI() == nullptr)
					continue;
				text.push_back(std::make_pair(number((Real)(i + 1)) + " " + s_mine[i].label + ": health " + number(healthPercent(obj)) + "%, "
					+ repairModeName(obj->getAI()->friend_getRepairMode()) + ", " + number(s_mine[i].endHome) + " from where it started", unitColor(i)));
			}
		}
		else if (s_phase >= PHASE_SETTLE && isRunOverCase())
		{
			for (size_t i = 0; i < s_mine.size(); ++i)
			{
				if (s_mine[i].helper)
					continue;
				Int runOver = 0;
				for (size_t e = 0; e < s_enemies.size(); ++e)
					if (s_enemies[e].lane == (Int)i && s_enemies[e].crushed)
						++runOver;
				if (isReverseCase())
					text.push_back(std::make_pair(number((Real)(i + 1)) + " " + s_mine[i].label + ": backwards " + number(backShare(s_mine[i], s_backGiven ? 1 : 0))
						+ "% of the time moving" + (s_backGiven ? std::string(" (plain move back)") : std::string()) + ", " + number(s_mine[i].spotNow) + " to go", unitColor(i)));
				else
				text.push_back(std::make_pair(number((Real)(i + 1)) + " " + s_mine[i].label + ": ran over " + number((Real)runOver)
					+ ", " + number(s_mine[i].spotNow) + " to go", unitColor(i)));
			}
		}
		else if (s_phase >= PHASE_SETTLE)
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
		text.push_back(std::make_pair(std::string(keys) + (s_fast ? "   [Tab] normal speed - FAST x4" : "   [Tab] fast x4"), yellow));

		if (s_phase >= PHASE_SETTLE && (isRepairCase() || isHoldCase()))
		{
			for (size_t i = 0; i < s_mine.size(); ++i)
			{
				const Object *obj = TheGameLogic->findObjectByID(s_mine[i].id);
				if (obj == nullptr)
					continue;
				if (s_mine[i].helper)
				{
					drawLabel(20 + (Int)i, *obj->getPosition(), 40.0f, s_mine[i].label, green);
					continue;
				}
				drawCircle(s_mine[i].home, 18.0f, white);
				drawLabel((Int)i, *obj->getPosition(), 25.0f, number((Real)(i + 1)), unitColor(i));
			}
			for (size_t i = 0; i < s_enemies.size() && i < 16; ++i)
			{
				const Object *obj = TheGameLogic->findObjectByID(s_enemies[i].id);
				if (obj && !obj->isEffectivelyDead())
					drawLabel(40 + (Int)i, *obj->getPosition(), 40.0f, s_enemies[i].label + (s_enemies[i].role == "place" ? " (ally)" : ""), green);
			}
		}
		else if (s_phase >= PHASE_SETTLE && isRunOverCase())
		{
			for (size_t i = 0; i < s_mine.size(); ++i)
			{
				const Object *obj = TheGameLogic->findObjectByID(s_mine[i].id);
				if (s_mine[i].helper || obj == nullptr)
					continue;
				drawCircle(s_mine[i].home, 18.0f, white);
				drawCircle(s_mine[i].to, 18.0f, red);
				drawLabel((Int)i, *obj->getPosition(), 25.0f, number((Real)(i + 1)), unitColor(i));
			}
			// Who must be left alone.
			for (size_t i = 0; i < s_enemies.size() && i < 16; ++i)
			{
				const Object *obj = TheGameLogic->findObjectByID(s_enemies[i].id);
				if (obj && !obj->isEffectivelyDead() && s_enemies[i].role == "safe" && obj->getContainedBy() == nullptr)
					drawLabel(20 + (Int)i, *obj->getPosition(), 25.0f, "keep", green);
			}
		}
		else if (s_phase >= PHASE_SETTLE)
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
