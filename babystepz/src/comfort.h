#pragma once

#include "mood.h"

#define CF_RATE_POINTS 5
#define CF_LIKE_POINTS 4

struct ComfortEnv {
	bool ending, calmStart, calmGift, comfort, accept, acceptAll, sadEyes, visit, self, lesson, selfLesson, happyGiverScaled;
	int  happyRecipient, happyDistress;
	int  calmRate75, calmRate100;
	int  checkS;
	int  rate[CF_RATE_POINTS];
	int  likePct[CF_LIKE_POINTS];
	int  needyShare, needyMax;
	int  gapS, pairCooldownS, pairFailS, giveUpS;
	int  takePriority;
	int  forceWaitS;
	int  acceptPriority, soothe, stepRecipient, stepRecipientCry, stepGiver, lowLikeMult;
	int  nurtureStep, goalPrefFloor, comfortMin;
	int  sadEyesW, sadEyesS;
	int  visitPct, visitHappy, visitStep, visitStepCry, visitSoothe, visitNurture;
	int  selfPct, selfSoothe;
	int  minStage, reachPx, busyPriority, tripPriority;
	int  forcePriority;
	int  carryPriority;

	unsigned offGoalManager, offGoals, offGoalCount, tokSize, offTokGoal, offTokPriority, offTokStatus, statusDelete;
	unsigned offTokLink1, offTokLink2, offTokSprite1, offTokSprite2, offPlanSprite1, offTokA, offTokB, offTokC, offTokMark;
	int      fetchMark;
	void    *fnTokenCtor, *fnTokenDtor, *fnAddGoal;
	bool   (*linkAssign)(void *link, void *s);
	int      goalBring, goalFace, goalPlay, visitScript, visitB;

	void    *fnEmoCtor, *fnEmoDtor;
	unsigned emoSize, offEmotions, emSlotAdd, offEmoType, offEmoLink1, offEmoLink2;
	unsigned offEmoPriority, offEmoStrength, offEmoLifetime, offEmoDecay, offEmoFlag;
	int      happyType, happyPriority, happyLifetime, happyDecay, happyFlag;

	unsigned vslotEyesSad, vslotEyesNormal, vslotTired, vslotSoothe, vslotStage, skillWalk, vslotAsleep, vslotGrabbing;
	unsigned vslotFavorite, vslotGetAdj, vslotGetRect;
	unsigned offCryStage, offCryConcept, offConcept, offHeldByHand, offState, offShift, offGuid;
	int      stateHeld;
	void    *fnInHostArea, *fnInHostAlpo;
	void   **herePtr;
	const void *fastList;
	void   **emptyCell, **cursorCell;

	int      (*nurturing)(void *baby);
	bool     (*nudgeNurturing)(void *baby, int hundredths);
	bool     (*moodOf)(void *baby, bool create, MoodParts *out);
	int      (*goalAttitude)(void *baby, int goal);
	bool     (*teach)(void *baby, int goal, void *s1, void *s2, unsigned positive, unsigned small_);
	int      (*isDoll)(void *s);
	bool     (*isBaby)(void *s);
	bool     (*pairView)(void *self, void *other, int *raw, bool *dislikes, bool *grudge);
	bool     (*stepBy)(void *learner, void *target, int delta, const char *why);
	bool   seekYields;
	const char *(*goalName)(int goal);
	const char *freeGoals;
	unsigned (*random)(void);
	unsigned (*nowMs)(void);
	void     (*log)(const char *fmt, ...);
	void     (*note)(const char *fmt, ...);
	void     (*describe)(const void *s, char *out, unsigned cap);
	bool     (*isInfant)(void *baby);
	bool     infantSmall;
	int      infantSmallMax;
	bool     (*infantHolds)(void *baby);
};

struct ComfortStats {
	unsigned ticks, looks, forced, forceWaited, forceLapsed;
	unsigned nurturerGate[12];
	unsigned candidates, rolled, rollsWon;
	unsigned tripsComfort, tripsGift, tripsVisit, tripsSelf, tripsRefused;
	unsigned noToy, giftNoTarget, delivered, failed, givenUp, carries;
	unsigned bringStamps, bringDisliked, bringEnded, bringDistress, faceStamps, visitsEnded;
	unsigned happy, happyFailed, steps, lessons, soothed, nurtureSteps, accepts, acceptsRaised, acceptsRefused, acceptsHeld, eyesSad, eyesRestored;
	unsigned selfHad;
	unsigned faults;
	unsigned infantNoVisit, infantNoTake;
	unsigned infantHanded, infantTooBig;
};

bool comfort_install(const ComfortEnv &env, char *why, unsigned whyCap);
bool comfort_live(void);

void comfort_on_stamp(void *self, void *other, int plan);
bool comfort_hand_ok(void *giver, void *recv, void *toy, int *priority, const char **why);
bool comfort_still_there(void *sprite);
void comfort_tick(void *baby);
void comfort_force(void);

int comfort_rate(const int rate[CF_RATE_POINTS], int nurturing);
int comfort_like_weight(const int likePct[CF_LIKE_POINTS], int liking);
int comfort_goal_factor(int attitude, int floorPct);
int comfort_gift_chance(int nurturing, int rate75, int rate100, int checkS);
int comfort_giver_happy(int nurturing, bool scaled);

void comfort_stats(ComfortStats *out);
const char *comfort_gate_name(unsigned i);
void comfort_remove(void);
