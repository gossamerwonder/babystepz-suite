#pragma once
#include "skills.h"
#include "goalneeds.h"

#define INFANTSTAY_FACES 4u
#define INFANTSTAY_DROPS 7u
#define INFANTSTAY_MAX_GOALS 256u
#define INFANTSTAY_TALK_SLOTS 3u
#define INFANTSTAY_WORD_BYTES 24u
#define INFANTSTAY_DEFAULT_TALK_GAP_S 20
#define INFANTSTAY_DEFAULT_ROCK_GAP_S 10
#define INFANTSTAY_DEFAULT_SMALL_SIZE 50
#define INFANTSTAY_LIE_BABIES 16u
#define INFANTSTAY_DEFAULT_READ_GAP_S 5
#define INFANTSTAY_DEFAULT_LIE_REST_S 3
#define INFANTSTAY_DEFAULT_HUNGER_CHECK_S 15
#define INFANTSTAY_DEFAULT_STRETCH_GAP_S 20
#define INFANTSTAY_DEFAULT_FUSS_AFTER_S 60
#define INFANTSTAY_DEFAULT_ROLL_GAP_S 45
#define INFANTSTAY_FREE_PRIORITY 99
#define INFANTSTAY_MAX_SCRIPTS 1024u
#define INFANTSTAY_PAGE_CALLS 2u
#define INFANTSTAY_DEFAULT_KNEEL_PHOTO_S 60

#define INFANTSTAY_DEFAULT_ENTRY_WAIT_S 20

struct InfantStayEnv {
	bool          on;
	bool        (*isInfant)(void *baby);
	const char *(*goalName)(int goal);
	int         (*goalCount)(void);
	SkillsUse     sk;
	bool          goalSkills;

	unsigned char       *addGoal;
	const unsigned char *addGoalStock;
	unsigned             addGoalLen;
	unsigned             offGmOwner;
	unsigned             offTokGoal;
	unsigned             offTokPriority;

	unsigned char       *todoHead;
	const unsigned char *todoHeadStock;
	unsigned             offTodoArr;
	unsigned             offTodoCount;
	unsigned             todoSize;
	unsigned             offTodoWeight;
	unsigned char       *updEmptyJe;
	const unsigned char *updEmptyJeStock;
	const void          *updExit;
	unsigned             updGmBelowEbp;
	unsigned char       *updRunHead;
	const unsigned char *updRunHeadStock;
	unsigned             updRunHeadLen;
	const void          *updRunCont;
	unsigned             offGmHead;

	bool                 throwGrab;
	unsigned             slotGetGrabable;
	bool                 loopGuard;
	unsigned             loopMax;
	unsigned             loopWindowMs;

	void              **locoVtable;
	unsigned            locoSlots;
	unsigned            locoSlotExecute;
	void               *locoStock;
	unsigned            offBabyGm;
	unsigned            gmSlotActive;
	unsigned            gmSlotSetStatus;
	int                 planFailed;

	unsigned char       *face[INFANTSTAY_FACES];
	const unsigned char *faceStock[INFANTSTAY_FACES];
	const char          *faceName[INFANTSTAY_FACES];
	unsigned             faceLen;
	unsigned             slotRotation;

	unsigned char       *drop[INFANTSTAY_DROPS];
	const unsigned char *dropStock[INFANTSTAY_DROPS];
	int                  dropId[INFANTSTAY_DROPS];
	void                *newState;
	int                  statePlain;
	int                  stateChairTub;
	int                  stateTableCouch;
	unsigned             offDropChair;
	unsigned             offDropLedge;
	unsigned             offPtrSprite;
	unsigned             offLedgeGoal;
	unsigned             slotAdjValue;
	int                  adjType;
	int                  typeBathtub;

	bool                 milkOnly;
	unsigned             offTokSprite;
	int                  adjFlavor;
	int                  typeMilkBottle;
	int                  typeMedicine;
	int                  flavorMilk;

	bool                 people;
	unsigned             offTokSprite2;
	unsigned             slotIsBaby;
	void               **emptyCell;
	void               **cursorCell;

	bool                 voices;
	bool                 noLearning;
	unsigned char       *voiceHead;
	const unsigned char *voiceHeadStock;
	unsigned char       *discHead;
	const unsigned char *discHeadStock;
	unsigned             headLen;
	unsigned             voiceRet, discRet;
	int                  conceptPraise;
	int                  conceptNo;
	int                  conceptLow;
	unsigned             conceptKeep;

	bool                 babyTalk;
	void               **babyVtable;
	unsigned             babySlots;
	unsigned             slotTalk[INFANTSTAY_TALK_SLOTS];
	void                *talkStock[INFANTSTAY_TALK_SLOTS];
	unsigned             wordBytes;
	unsigned             offVocToken;
	void                *fnVocIsSet;
	const void          *cryWordRet;
	const void          *fastList;
	unsigned             offListData, offListCount;
	void                *fnInHostArea;
	void                *fnInHostAlpo;
	unsigned             slotAsleep;
	unsigned             slotSoothe;
	int                  sootheBy;
	unsigned             slotGiggle;
	unsigned             slotVocScript;
	int                  giggleDrama;
	unsigned             talkGapMs;

	bool                 touchDrop;
	unsigned             slotFumble;
	void                *fumbleStock;
	const void          *reachFumbleRet;
	unsigned             offReachToy;
	bool                 toyJoy;
	unsigned char       *reachAngry;
	const unsigned char *reachAngryStock;
	void                *emoCtor;
	unsigned             offPlanBaby;
	bool                 rocking;
	unsigned char       *wiggleCall;
	const unsigned char *wiggleCallStock;
	void                *pushEvent;
	int                  eventWiggled;
	unsigned             rockGapMs;
	bool                 smallToys;
	int                (*takeGoal)(void);
	int                  emoHappy, emoAngry;
	void                *fnEmoCtor0, *fnEmoDtor;
	bool               (*linkAssign)(void *link, void *sprite);
	unsigned             offEmoMgr, emSlotAdd;
	unsigned             offEmoType, offEmoLink1, offEmoLink2, offEmoPriority, offEmoStrength, offEmoLife, offEmoDecay;
	int                  joyPriority, joyStrengthLo, joyStrengthHi, joyLifeLo, joyLifeHi, joyShortLo, joyShortHi, joyShortPct, joyLifeUnit, joyDecay;
	int        (__cdecl *rand2)(int lo, int hi);

	bool                 lying;
	unsigned char       *frameShow;
	const unsigned char *frameShowStock;
	unsigned             offFrameThis;
	unsigned             offFrameWord;
	unsigned             offAlign;
	unsigned char       *dropPlain;
	const unsigned char *dropPlainStock;
	bool               (*shiftDown)(void);
	unsigned             offAction;
	unsigned             offRecords;
	unsigned             recSize, offRecFrom, offRecTo;
	unsigned             offBabyState;
	const int           *seated;
	unsigned             nSeated;
	int                  heldPose, heldAsleep;
	const int           *sidePoses[2];
	unsigned             nSidePoses[2];
	const int           *sideRuns[2];
	unsigned             nSideRuns[2];
	int                  liftFirst[2], liftLast[2];
	int                  layFirst[2], layLast[2];
	int                  frames;
	const int           *sideBig[2];
	int                  calm[2];
	bool                 lieFlat;
	int                  restPose[2];
	int                  downFirst[2], downLast[2];
	int                  breathFirst[2], breathLast[2];
	int                  stirFirst[2], stirLast[2];
	int                  upFirst[2], upLast[2];
	unsigned             lieRestMs;
	unsigned             stretchGapMs;

	bool                 readTo;
	int                  stateBook;
	int                  stateReading;
	unsigned char       *pageCall[INFANTSTAY_PAGE_CALLS];
	const unsigned char *pageCallStock[INFANTSTAY_PAGE_CALLS];
	int                  eventPage;
	int                  planArrived;
	const char          *bookGoal;
	unsigned             readGapMs;

	bool                 noBottleTrips;
	unsigned             slotHeldByCursor;
	void               **drinkVtable;
	unsigned             drinkSlots, slotDrink;
	void                *drinkStock;
	int               *(*roomRect)(void);
	int                  drinkEdge, eventOffered;
	unsigned             slotGotCry;
	unsigned             slotPushEvent;
	bool                 hungerCry;
	unsigned             slotSetCrying;
	unsigned             slotSetWant;
	unsigned             slotBiorhythm;
	int                  bioFullness;
	unsigned             offCryStage;
	int                  hungerLow, hungerHigh;
	int                  hungerPct;
	int                  wantStrength;
	int                  conceptMilk;
	unsigned             hungerCheckMs;

	bool                 sit;
	bool                 seats;
	int                  typeHighchair;
	int                  chairGoalHigh;
	const char          *highchairGoal;
	const char          *couchGoal;

	bool                 noUp;
	bool                 bellyIdles;
	unsigned             slotAction;
	void                *actionStock;
	unsigned             slotOffscreen;
	void                *offscreenStock;
	unsigned             slotAbleCrawl;
	const int           *upScripts;
	unsigned             nUpScripts;
	const int           *upCued;
	unsigned             nUpCued;
	const int           *upTwins;
	unsigned             nUpTwins;
	const int           *crawls;
	unsigned             nCrawls;
	int                  sitIdle, foursIdle, tummyIdle, bellyCrawl;
	int                  scripts;

	bool                 kneelPhoto;
	unsigned             kneelMs;
	unsigned char       *cameraCall;
	const unsigned char *cameraCallStock;
	int                  eventCamera;
	const int           *kneelScripts;
	unsigned             nKneelScripts;

	bool                 flip;
	void               **hostVtable;
	unsigned             hostSlots;
	unsigned             slotClicks;
	void                *clicksStock;
	unsigned             offHost;
	void               **shlCell;
	unsigned             offDouble;
	unsigned             offRDouble;
	unsigned             offRight;
	unsigned             offPoint;
	void               **userGrabCell;
	void               **userStopCell;
	unsigned             slotGrabbing;
	unsigned             slotSetGrabbing;
	int                  stateBath;
	unsigned             slotRect;
	void                *hitTest;
	unsigned             offBallz, offBallState;
	int                  rollFirst[2], rollLast[2];

	unsigned char       *throwGrasp;
	const unsigned char *throwGraspStock;
	unsigned             slotGetStage;

	unsigned char       *highBottle;
	const unsigned char *highBottleStock;
	unsigned char       *highFood;
	const unsigned char *highFoodStock;
	unsigned             slotIsBottle;
	unsigned             highBabyBelow;
	int                  highFoodLine;

	bool                 fussUp;
	unsigned             offWant;
	unsigned             offCryAbout;
	int                  conceptUp, upStrength;
	int                  stateHeld;
	unsigned             fussAfterMs;

	bool                 ownRoll;
	unsigned             rollGapMs;

	bool                 ownSit;
	int                  sitFirst[2], sitLast[2];
	int                  sitTry[2];

	bool                 ownPush;
	unsigned             pushGapMs;
	int                  pushIn[2], pushOut[2];
	int                  pushFirst[2], pushRun;

	int                (*lieGoal)(void);
	bool               (*liePlaying)(void *baby);
	int                (*lieFrame)(void *baby, int frame);
	void               (*lieStop)(void *baby);

	void               (*downAny)(void *baby, bool floor, bool shift);
	bool               olderOnly;
	int                (*landAny)(void *baby, int id);
	bool                 layBack;
	int                (*headUp)(void *baby);
	int                (*liesAny)(void *baby);
	int                (*turnAny)(void *baby);

	bool               (*playTakes)(void *baby, void *toy);
	bool               (*playInstead)(void *baby, void *token);
	int                (*playGoal)(void);
	int                (*playFrame)(void *baby, int action, int frame);
	unsigned             offGoalMgr, offGmGoals, offGmGoalCount, goalStride;

	void              **hand1, **hand2;
	unsigned            handSlotAvailable;
	int                 stateHandsIn;
	unsigned            offEntryCountdown;
	int                 entryGoal;
	unsigned            entryWaitMs;
	unsigned          (*now)(void);

	unsigned            offGuid;
	void              (*log)(const char *fmt, ...);
	void              (*note)(const char *fmt, ...);
};

struct InfantStayStats {
	unsigned goalsAsked;
	unsigned goalsRefused;
	unsigned todoWeighed;
	unsigned todoZeroed;
	unsigned todoNone;
	unsigned emptyKept;
	unsigned emptyRunKept;
	unsigned tripUpdates;
	unsigned tripsFailed;
	unsigned faceAsked;
	unsigned faceSkipped;
	unsigned drops;
	unsigned dropsFloored;
	unsigned entries;
	unsigned entryCarried;
	unsigned entryWaits;
	unsigned entryStock;
	unsigned foodRefused;
	unsigned suckleRefused;
	unsigned milkGiven;
	unsigned medicineGiven;
	unsigned drinkOffers;
	unsigned drinkEdge;
	unsigned drinkCrying;
	unsigned drinkNo;
	unsigned drinkYes;
	unsigned drinkTold;
	unsigned drinkCalmed;
	unsigned peopleRefused;
	unsigned peopleOwnRefused;
	unsigned bringsLet;
	unsigned voiceWords;
	unsigned voicePraised;
	unsigned voiceKept;
	unsigned noUnheard;
	unsigned scoldsUnheard;
	unsigned talkSaid;
	unsigned talkCries;
	unsigned talkNoRoom;
	unsigned talkAnswered;
	unsigned talkAsleep;
	unsigned talkTooSoon;
	unsigned fumbleAsked;
	unsigned touches;
	unsigned touchJoys;
	unsigned reachAngryHappy;
	unsigned rocks;
	unsigned rockJoys;
	unsigned rockTooSoon;
	unsigned joyRefused;
	unsigned takesLet;
	unsigned framesLying;
	unsigned framesLift;
	unsigned framesLay;
	unsigned framesSeated;
	unsigned putDownsBack;
	unsigned putDownsTummy;
	unsigned headUpRests;
	unsigned headDownRests;
	unsigned putDownsSit;
	unsigned framesSitting;
	unsigned seatDrops;
	unsigned seatGoalsLet;
	unsigned upSat;
	unsigned upCrawls;
	unsigned upCued;
	unsigned upBack;
	unsigned photos;
	unsigned kneelsLet;
	unsigned bellyCrawls;
	unsigned bellyIdles;
	unsigned flipsBack;
	unsigned flipsTummy;
	unsigned flipsSitting;
	unsigned flipsBusy;
	unsigned pressHeld;
	unsigned pressLifts;
	unsigned bathLifts;
	unsigned bathBlocked;
	unsigned framesBetween;
	unsigned lieStirs;
	unsigned noThrows;
	unsigned tooYoung;
	unsigned gripPractice;
	unsigned steadyKept, steadyDropped;
	unsigned floorPractice[2];
	unsigned leftInfancy;
	unsigned olderRefused;
	unsigned playsLet;
	unsigned playsInstead;
	unsigned toysLeft;
	unsigned framesPlay;
	unsigned sideTurns;
	unsigned lieRests;
	unsigned framesRest;
	unsigned lieDowns;
	unsigned lieUps;
	unsigned lieRuns;
	unsigned bigRuns;
	unsigned bigWaits;
	unsigned readDrops;
	unsigned readGoalsLet;
	unsigned readTrips;
	unsigned pageTurns;
	unsigned readJoys;
	unsigned readTooSoon;
	unsigned readAsleep;
	unsigned bottleWaits;
	unsigned bottleFails;
	unsigned hungerChecks;
	unsigned hungerAsleep;
	unsigned hungerCrying;
	unsigned hungerFeeding;
	unsigned hungerChance;
	unsigned hungerCries;
	unsigned chairFood;
	unsigned chairBottle;
	unsigned fussChecks;
	unsigned fussOther;
	unsigned fussBusy;
	unsigned fussChance;
	unsigned fusses;
	unsigned rollTried;
	unsigned rollsOwn[2];
	unsigned flipsOlder;
	unsigned sitTried;
	unsigned sitsOwn[2];
	unsigned fedDown;
	unsigned sleepsLying;
	unsigned framesFedLying;
	unsigned pushTried;
	unsigned pushesOwn[2];
	unsigned lieGoalsLet;
	unsigned framesLiePlay;
	unsigned throwsUngrabbable;
	unsigned loopDraws;
	unsigned loopTrips;
	unsigned unknownNames;
	unsigned faults;
};

bool infantstay_install(const InfantStayEnv &env, char *why, unsigned whyCap);

bool infantstay_holds(char *why, unsigned whyCap);

void infantstay_stats(InfantStayStats *s);

void infantstay_summary(char *out, unsigned cap);

extern "C" int __cdecl infantstay_addgoal_decide(void *gm, void *token, const void *ret);
int  infantstay_drop_id(void *baby, int id);
int  infantstay_suckle_kind(void *sprite);
#define INFANTSTAY_VOICE_DROP ((int)0x80000000)
extern "C" int __cdecl infantstay_voice_decide(void *baby, int concept);
extern "C" int __cdecl infantstay_disc_decide(void *baby);
void infantstay_talk_after(void *speaker, bool pendingBefore, const void *ret);
extern "C" int __cdecl infantstay_fumble_decide(void *baby, const void *ret, void *frame);
extern "C" int __cdecl infantstay_reach_type(void *frame, int type);
void infantstay_rocked(int ev, void *sprite, void *cursor);
extern "C" int __cdecl infantstay_lie_frame(void *sprite, int frame);
void infantstay_put_down(void *baby, int id);
int  infantstay_lie_side(void *baby);
void *infantstay_clicks_value(void);
int  infantstay_action_use(void *baby, int id);
void infantstay_page_turned(int ev, void *book);
void infantstay_photo_taken(int ev);
bool infantstay_kneel_open(void);
void infantstay_tick(void *baby);
extern "C" void __cdecl infantstay_todo_weigh(void *gm);
extern "C" void __cdecl infantstay_empty_kept(void *gm);

bool infantstay_may_hold(void *baby);
bool infantstay_holds_on(void *baby);
void infantstay_touched(void *baby);
bool infantstay_reaches(void *baby);
bool infantstay_sits(void *baby);
int  infantstay_happy(void *baby, void *cause);
int  infantstay_lies(void *baby);
int  infantstay_lie_wait(void *baby);
void infantstay_lie_done(void *baby);

void *infantstay_slot_value(unsigned slot);

struct BytePatch;
unsigned infantstay_byte_patches(const BytePatch **out, unsigned cap);
bool infantstay_goal_allowed(int goal);
bool infantstay_trip_allowed(int goal);
void infantstay_reset_lists(void);

void infantstay_remove(void);
