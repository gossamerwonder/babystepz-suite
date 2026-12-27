#pragma once

enum SocialPlan { SP_BRING = 0, SP_FACE, SP_THROW, SP_COUNT };

struct AffDesc { int type, modifier; };
enum { AFF_ENEMY = 0, AFF_NEUTRAL = 1, AFF_BUDDY = 2, AFF_TYPES = 3 };

#define AFF_ROLL_LO           1
#define AFF_ROLL_HI           16
#define AFF_ADJ_CHRZ          1
#define AFF_SAME_NEUTRAL_TO   8
#define AFF_SAME_BUDDY_TO     13
#define AFF_DIFF_NEUTRAL_TO   6
#define AFF_DIFF_BUDDY_TO     9

int social_affinity_type(int r, bool sameChrz);

struct SocialEnv {
	void      **vtable;
	unsigned    nslots;
	unsigned    slotGet;
	void       *nowGet;
	unsigned    slotSet;
	unsigned    slotStamp;
	void       *nowStamp;
	unsigned    vslotIsBaby;
	unsigned    vslotGetPersonality;
	void       *fnStrength;
	void       *planReturn[SP_COUNT];
	void      **emptyCell, **cursorCell;
	unsigned    offGuid;
	unsigned    offPetzInfo;
	unsigned    offRecords, offRecordCount, recordSize, offValue;

	void       *fnGetAffinity;
	void       *fnSetAffinity;
	void       *fnSetTempAffinity;
	void       *fnResetAffinity;
	void       *fnDoIKnow;
	void       *fnLearnAbout;
	void       *fnGetMatrix;
	void       *fnRand2;
	unsigned    vslotGetAdjValue;
	unsigned    offAffRows, offAffRowCount, affRowSize;
	unsigned    offAffRowPerm, offAffRowTemp, offAffRowFlag;
	bool      (*withLink)(void *s, void (*fn)(void *ctx, const void *link), void *ctx);

	unsigned    offThrows, offThrowCount;
	unsigned    offThrowTime;
	void       *genReturn;
	unsigned    offGoalManager;
	unsigned    gmSlotSearch;
	int         searchContext, searchEvent;
	int         stockWait;
	unsigned  (*wallNow)(void);

	bool        reads, meetings, plan[SP_COUNT], fromLearning, drift;
	bool        affinityRows;
	bool        grudgeInSave;
	bool        affinityLearnAbout;
	int         dislikeLine;
	int         dislikeRelease;
	unsigned    encounterGap;
	int         stepScale;
	unsigned    healRatio;
	unsigned    fadeRatio;
	unsigned    strongFadeRatio;
	int         strongLine;
	bool        throwTime;
	bool        throwTurn;
	bool        throwRestart;
	int         throwTurnMin;
	bool        moodFromBabies;
	bool      (*onDisliked)(void *baby, double fraction, bool least, double *amount);
	bool        moodFromLiked;
	int         likeLine;
	bool      (*onLiked)(void *baby, double fraction, double *amount);

	bool        followLiking;
	unsigned    offRecordGuid;
	bool        meanEyes;
	unsigned    slotLocomote;
	void       *nowLocomote;
	void       *faceSetOffReturn;
	unsigned    vslotEyesMean;
	unsigned    vslotTiredLevel;
	bool        playPartner;
	unsigned    slotPartner;
	void       *nowPartner;
	unsigned    vslotFeelOK;
	unsigned    vslotRelationship;
	unsigned    relSize, offRelType;
	unsigned    vslotDependent;
	unsigned    vslotBehindDoor;
	const void *fastList;
	unsigned    offListData, offListCount;
	int         partnerShare[3];
	unsigned    offTokenSprite2;
	unsigned    offTokenLink2;
	bool      (*assignLink)(void *link, void *s);
	unsigned  (*random)(void);

	unsigned  (*now)(void);
	void     *(*callerAbove)(unsigned slot);
	void      (*describe)(const void *s, char *out, unsigned cap);
	bool      (*isInfant)(void *baby);
	void      (*log)(const char *fmt, ...);
	void      (*note)(const char *fmt, ...);
};

struct SocialStats {
	unsigned reads;
	unsigned neverMet;
	unsigned firstReads;
	unsigned firstDislikes;
	unsigned toDislike, toLike;
	unsigned answeredZero;
	unsigned evicted;
	unsigned readFaults;
	unsigned stamps;
	unsigned byPlan[SP_COUNT];
	unsigned unknownCaller;
	unsigned planOff;
	unsigned notBaby;
	unsigned debounced;
	unsigned encounters[SP_COUNT];
	unsigned meetFaults;
	unsigned meetSteps, learnSteps;
	unsigned up, down;
	unsigned atLimit;
	unsigned notMet;
	unsigned odd;
	unsigned noPersonality;
	unsigned learnCalls;
	unsigned fromGoalSkipped;
	unsigned learnFaults;
	unsigned intervals;
	unsigned healed, faded, strongFaded;
	unsigned driftOdd;
	unsigned noPetzInfo;
	unsigned driftFaults;
	unsigned affStamps;
	unsigned affNotBaby;
	unsigned affUnknown;
	unsigned affNoRow;
	unsigned affHasRow;
	unsigned rolled[AFF_TYPES];
	unsigned keptTemporary;
	unsigned noLink;
	unsigned affNoPersonality;
	unsigned oddRows;
	unsigned affFaults;
	unsigned grudgeSet;
	unsigned grudgeRowRolled;
	unsigned grudgeNoRow;
	unsigned grudgeCleared;
	unsigned grudgeAtLoad;
	unsigned grudgeReleasedAtLoad;
	unsigned grudgeNoPersonality;
	unsigned grudgeFaults;
	unsigned throwStamps;
	unsigned throwTimeSet;
	unsigned throwTimeRefused;
	unsigned throwTimeFaults;
	unsigned turnReads;
	unsigned turnStockGoes;
	unsigned turnRequested;
	unsigned turnWaiting;
	unsigned turnS2;
	unsigned turnStockWaits;
	unsigned turnMutual;
	unsigned turnRestart;
	unsigned turnPartOff;
	unsigned turnNoManager;
	unsigned turnNested;
	unsigned turnFaults;
	unsigned moodNotPlan;
	unsigned moodSides;
	unsigned moodNotMet;
	unsigned moodLikes;
	unsigned moodDebounced;
	unsigned moodDropped;
	unsigned moodNotMoved;
	unsigned moodFaults;
	unsigned likeSides;
	unsigned likeNotMet;
	unsigned likeBelow;
	unsigned likeAtLine;
	unsigned likeDebounced;
	unsigned likeRaised;
	unsigned likeNotMoved;
	unsigned likeFaults;
	unsigned followWritten[AFF_TYPES];
	unsigned followSame;
	unsigned followNoRow;
	unsigned followUnread;
	unsigned followDrift;
	unsigned followNoPersonality;
	unsigned grudgeNotEnemy;
	unsigned grudgeNotEnemyCleared;
	unsigned followFaults;
	unsigned eyesCalls;
	unsigned eyesNotBaby, eyesNoPersonality, eyesNoRow, eyesNotEnemy;
	unsigned eyesMean;
	unsigned eyesFaults;
	unsigned partnerAsked;
	unsigned partnerChose[3];
	unsigned partnerNone;
	unsigned partnerEnemies;
	unsigned partnerDoor, partnerDependent, partnerNotOK;
	unsigned partnerOddList;
	unsigned bringAdds;
	unsigned bringSame;
	unsigned bringSwapped;
	unsigned bringDropped;
	unsigned bringNoLink;
	unsigned partnerFaults;
	unsigned infantPairs;
};

enum { PP_HAND = 0, PP_NEUTRAL, PP_LIKED, PP_POOLS };

bool social_install(const SocialEnv &env, char *why, unsigned whyCap);

void *social_slot_value(unsigned slot);

typedef void *(*SocialAbove)(unsigned slot, const void *current);
bool social_holds(SocialAbove above, char *why, unsigned whyCap);

void social_state(bool *reads, bool *meetings, bool *fromLearning, bool *drift);
void social_affinity_state(bool *rows, bool *grudge);
void social_throw_state(bool *throwTime, bool *turn, bool *restart);
bool social_mood_live(void);
bool social_mood_like_live(void);

#define SOCIAL_DISLIKE_BASE 0.5
bool social_affinity_for_pull(void *baby, void *other, double *aff);

bool social_liking_of(void *baby, void *other, int *raw, bool *dislikes);
bool social_liking_move(void *baby, void *other, int delta, const char *why, int *before, int *after, bool *dislikes);
void social_m411_state(bool *follow, bool *eyes, bool *partner);

bool social_bring_add(void *baby, void *token);

void social_partner_off(void);

int social_partner_pool(bool useLiking, int liking, bool dislikes, int type, int strongLine);

int social_partner_roll(const int share[PP_POOLS], const bool have[PP_POOLS], unsigned r);

int social_age_minutes(unsigned now, unsigned t);

void social_stats(SocialStats *out);

void social_reinforced(void *baby, void *s1, void *s2, unsigned positive, unsigned small_, const char *source);

void social_interval(void *baby, unsigned intervalNo);

void social_remove(void);

typedef void (*SocialStampCb)(void *self, void *other, int plan);
void social_set_stamp_cb(SocialStampCb cb);
bool social_stamp_live(void);
bool social_is_baby(void *s);
bool social_pair_view(void *self, void *other, int *raw, bool *dislikes, bool *grudge);
bool social_step_by(void *learner, void *target, int delta, const char *why);
