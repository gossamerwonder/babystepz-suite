#pragma once

enum FetchKind { FK_CHEST = 0, FK_CLOSET = 1, FK_BOX = 2, FK_SPOON = 3, FK_BOWL = 4, FK_BOTTLE = 5, FK_COUNT };
enum FetchGate { FG_STAGE = 0, FG_AREA = 1, FG_HOST = 2, FG_HELD = 3, FG_HOLDING = 4, FG_GAP = 5, FG_COUNT };
#define FETCH_FORCE_WINDOW_MS 5000u
#define FETCH_HEADS 48u

struct FetchArrField { const char *name; unsigned off; unsigned size; };
#define FETCH_ARR_FIELDS 12u

struct FetchIds { int goalToy, goalFood, planToy, planFood, goalEat, goalSuckle, goalWant, goalThrow, goalDrop, goalFight; };

struct FetchEnv {
	void       *stockAddGoal;
	void       *fnTokenCtor;
	void       *fnTokenDtor;
	bool      (*linkAssign)(void *link, void *s);
	void      **emptyCell;
	void       *fnInHostAlpo;
	void       *fnInHostArea;
	void       *oberon;
	void       *fnMoveToHere;
	void       *fnMoveToHost;
	void       *fnDllNew;
	void       *fnRtCast;
	const void *rtSrcType, *rtDstType;
	void       *fnToyCanBeInst;
	void       *toyNameBuf;
	void       *toyDataDst;
	void      **caseCell;
	const void *fastList;
	void      **herePtr;
	void       *pickUpExecute;
	bool      (*registryHolds)(char *why, unsigned cap);
	unsigned    vslotGetStage;
	unsigned    vslotBio;
	unsigned    vslotShelfMin;
	unsigned    vslotGetRect;
	unsigned    vslotSetRect;
	unsigned    vslotDirty;
	unsigned    vslotToyInit;
	unsigned    vslotClosetClick;
	void       *stockClosetClick;
	unsigned    vslotGetNewTrea;
	void       *stockGetNewTrea;
	unsigned    vslotGoalMgrActive;
	unsigned    vslotPlanFail;
	unsigned    vslotAsleep;
	unsigned    offGoalManager, offGoals, offGoalCount, goalStride, offGuid;
	unsigned    offTokGoal, offTokStatus, offTokPriority, offTokMark, offTokLink1, offTokSprite1, offTokPlan, offDrop;
	unsigned    offPlanState, offPlanStep;
	unsigned    offTokPlanId;
	unsigned    offShift;
	unsigned    offHeldByHand;
	unsigned    offHostSub;
	unsigned    offState;
	unsigned    offClPage, offClPerPage, offClList, offClCount, clRecSize, offRecName, offRecDll;
	unsigned    offClCells, offClPlace, offClCountdown, offClFlags, offToyData, toyDataDwords, countdownSet;
	int         goalToy, goalFood, planToy, planFood;
	int         goalEat, skillWalk, bioFullness, statusDelete, mark, stateHeld;
	int         goalWant;
	bool        onChest, onClosets, onFood, foodHungryOnly;
	bool        onFeed;
	int       (*feedKind)(void *sprite);
	bool      (*feedUnheld)(void *sprite);
	bool      (*feedTierOk)(void *baby);
	bool      (*feedDip)(void *baby, void *spoon, void *bowl);
	unsigned    vslotPlanSuccess;
	unsigned    feedGapMs;
	bool        onBottle;
	bool      (*bottleOk)(void *baby);
	bool      (*bottleMark)(void *baby, void *bottle, unsigned untilMs);
	void      (*bottleClear)(void *baby);
	bool      (*bottleRelease)(void *baby, void *bottle);
	bool      (*bottleHanded)(void *baby, void *bottle);
	int         goalSuckle;
	unsigned    suckleWindowMs;
	bool        hungryFetch;
	int         foodMinWalk, foodMinGrasp, skillGrasp;
	int         drinkGrasp, eatGrasp;
	int         eatWalk;
	unsigned    fumbleRestMs;
	unsigned    hungryFailMs;
	int         hungryPriority;
	int         hungrySure;
	int         closetClosePx;
	int         spoonMeal;
	int         spoonHere, sitNeed;
	bool      (*spoonOk)(void *baby), (*spoonOffered)(void *spoon), (*spoonTake)(void *baby, void *spoon);
	void     *(*chairBowl)(void *baby, void **seat);
	void      (*sitDown)(void *baby, bool on);
	void      (*dockAt)(void *baby, void *bowl);
	int         fightYield, goalFight, stateDock, stateFight;
	bool      (*letGo)(void *baby);
	int         shareFood;
	int         grabHelp, grabHandPx;
	void       *stockAttachSim;
	bool        hungryBottle, offerDrink;
	unsigned    hungryMs, offerMs;
	int         offerPx;
	const char *hungryOver;
	int       (*bottleOffered)(void *baby, void *bottle);
	bool        onBottleHeld;
	bool        bottlePickup;
	bool        bottleHeldOnly;
	int         reachPx, minStage, busyPriority, priority, chancePct, hungryBelow, eatPriority;
	int         feedPriority;
	int         heldPriority;
	int         treatHeldPriority;
	int         retireRelease, goalThrow, goalDrop;
	int         bottlePutDown, putDownPriority, bottleLand;
	int         forcePriority;
	unsigned    offLocoReach;
	int         widenR;
	unsigned    offHorizon;
	int         horizonFlag;
	int         closetNearPx;
	int         closetLand;
	int         chestLand;
	int         toySkipsFood, foodFromChest;
	bool      (*foodThing)(void *sprite);
	int         baskets, closetFood;
	unsigned    vslotIsBasket;
	void       *stockBasketTrue, *stockBasketPres, *vtKitchenCloset;
	int         closetFoodAny, closetProbeTries;
	int         goalSearch;
	unsigned    searchCtxMask, offGoalIndex;
	int         searchToyWeight, searchFoodWeight;
	int         wantHandoff;
	void       *stockFind;
	unsigned    wantFrom, wantTo;
	int         wantFoodLo, wantFoodHi;
	int         wantTest;
	void       *fnSetWant;
	int         wantStrength, toyFirst, toyLast;
	int         cravingFood;
	bool      (*cravingMatch)(void *sprite, int want);
	void       *stockCry;
	int         cabinets;
	void       *stockCabinetClick, *stockDoorState;
	unsigned    offCabCount, offCabSprites, offCabCells, offCabPlace, offCabFilm, offCabDoor, vslotDoorState;
	int         doorOpenState;
	unsigned    widenMs;
	unsigned    nArrFields;
	FetchArrField arrFields[FETCH_ARR_FIELDS];
	unsigned    gapMs, giveUpMs, lookMs, foodGapMs;
	const char *(*goalName)(int goal);
	const char *freeGoals;
	unsigned  (*now)(void);
	unsigned  (*rnd)(void);
	bool      (*resolveGoals)(struct FetchIds *ids);
	void      (*describe)(const void *s, char *out, unsigned cap);
	void      (*note)(const char *fmt, ...);
	void      (*log)(const char *fmt, ...);
};

struct FetchStats {
	unsigned looks, gated, noContainer, chanceMissed, busy;
	unsigned trips[FK_COUNT];
	unsigned addRefused;
	unsigned arrived[FK_COUNT];
	unsigned pulled[FK_COUNT];
	unsigned noneInReach[FK_COUNT];
	unsigned pullFailed[FK_COUNT];
	unsigned gaveUp, interrupted;
	unsigned grabbed[FK_COUNT];
	unsigned eatQueued, eatDropped;
	unsigned kindOff[FK_COUNT];
	unsigned faults;
	unsigned gone;
	unsigned foodSkipped;
	unsigned foodReleased;
	unsigned basketTrips;
	unsigned foodWrong;
	unsigned cabinetTrips, cabinetClosed;
	unsigned widened, widenRestored, widenFaults;
	unsigned searchCalls, searchOffered[2], searchAdopted;
	unsigned searchStale, searchMismatch, searchNoMark;
	unsigned testKeys, testLooks, testStarted, testNoMiss, testGated, testRefused, testGapSkipped;
	unsigned wantHit;
	unsigned wantMiss, wantQueued, wantStale, wantNotHead, wantFood, wantGated, wantGap, wantNone;
	unsigned wantNoTrip, wantCrave, craveQueued, craveNone, cryHeld, cryPassed;
	unsigned craveClosetTried, craveClosetMatched;
	unsigned closetFoodTrips, closetProbed, closetLearned;
	unsigned horizonSet, horizonRestored, horizonFaults;
	unsigned forceKeys, forcedLooks, forcedTrips;
	unsigned refusalDumps;
	unsigned feedLooks;
	unsigned feedGated, feedBusy;
	unsigned feedNoSpoon, feedNoBowl;
	unsigned feedFlip;
	unsigned dipped, dipRefused;
	unsigned feedGone;
	unsigned bottleNone;
	unsigned suckleQueued, suckleRefused;
	unsigned suckleSeen, suckleEnded;
	unsigned suckleNeverRan, suckleLate;
	unsigned bottleLet;
	unsigned putDownQueued, putDownRefused, putDownLanded;
	unsigned heldSeen, heldRested;
	unsigned heldNotHungry, heldGated;
	unsigned heldBusy, heldMarked;
	unsigned heldMarkRefused;
	unsigned pickHeld, pickFloor;
	unsigned pickLost, pickKept;
	unsigned pickRetried;
	unsigned gateWhy[FG_COUNT];
	unsigned over;
	unsigned fumbled, fumbleNoDrop;
	unsigned foodTooYoung;
	unsigned treatTooYoung;
	unsigned grabAsked, grabHelped, grabFar;
	unsigned fightsOver, fightSpoons;
	unsigned hereBites, hereChair, hereGiven, hereSat;
	unsigned mealLegs, mealSaved, mealSpoons;
	unsigned closeWaits, closeStalled;
	unsigned shareBottle, shareBox, shareEnded;
	unsigned unsureTrips, unsureHeld;
	unsigned hungryOver99;
	unsigned hungryFetchTrips, hungryGuess;
	unsigned hungryLooks, hungryBusy, hungryTrips;
	unsigned offers, offerQueued, offerRaised, offerBusy, offerRefused;
	unsigned heldAt;
	unsigned heldTreatAt, retired;
	unsigned feedAt, feedPast;
	unsigned feedOverEat;
	unsigned nheads, headsLost;
	struct { int goal, pri; unsigned looks, blocked; char name[24]; } heads[FETCH_HEADS];
};

void *fetch_goal_exec(void);
void *fetch_plan_exec(void);
void *fetch_goal_filter(void);
void *fetch_find_wrapper(void);
void *fetch_attach_wrapper(void);
void fetch_handoff_off(void);
void *fetch_cry_wrapper(void);
void fetch_cry_off(void);

bool fetch_install(const FetchEnv &env, char *why, unsigned whyCap);

void fetch_containers_off(FetchEnv &env);

bool fetch_live(void);

void fetch_force(void);

#define FETCH_KIND_BIT(k) (1u << (k))
#define FETCH_ALL_KINDS   0xFFFFFFFFu
void fetch_force_kinds(unsigned kindMask);

#define FETCH_WANT_TOY    0
#define FETCH_WANT_FLAVOR 1
#define FETCH_WANT_FOOD   2
void fetch_want_test(int what = FETCH_WANT_TOY);

void fetch_tick(void *baby);

bool fetch_holds(char *why, unsigned whyCap);

void fetch_stats(FetchStats *s);

void fetch_gates_text(char *out, unsigned cap);
void fetch_heads_text(char *out, unsigned cap);

void fetch_remove(void);
