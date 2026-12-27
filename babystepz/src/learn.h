#pragma once

struct LearnEnv {
	void      **vtable;
	unsigned    nslots;
	unsigned    slotLearn;
	void       *nowLearn;
	unsigned    slotBiorhythms;
	void       *nowBiorhythms;
	unsigned    vslotGetPersonality;
	unsigned    vslotGetControlSprite;

	void *fnReinforce;
	void *fnTokenCtor;
	void *fnTokenDtor;
	void *fnDetach;
	void *fnGetGoal;
	void *fnGetTrainable;
	void *fnRelax;
	void *fnGetMatrix;
	void *fnGetGoalAttitudes;
	void *fnDvCopy;
	void *fnDvUpdate;
	void *fnDvDtor;
	void **cursorCell;
	void **emptyCell;

	unsigned offGoalManager;
	unsigned vslotGetActiveGoal;
	void    *fnInHostArea;
	void    *fnInHostAlpo;
	unsigned offStateTarget;
	unsigned offHeldUp;
	int      planTargetTrusted;

	unsigned offCurrentState;
	int      eatStates[8];
	unsigned nEatStates;
	unsigned vslotConcept;
	int      foodFirst, foodLast;
	int      planBetweenBites;
	bool   (*onFed)(void *baby, void *pers, void *food, int concept, unsigned positive, bool viaState,
	                int *value, int *inborn, bool *hasInborn);

	bool     learning, forgetting, likeFade, skipCursor;
	bool     skipHeld;
	bool     inHost;
	bool     offered;
	bool     food;
	double   forgetScale;
	unsigned likeFadeRatio;
	unsigned strongLikeRatio;
	int      strongLine;

	unsigned (*now)(void);
	void     (*log)(const char *fmt, ...);
	void     (*note)(const char *fmt, ...);

	void     (*onReinforce)(void *baby, void *s1, void *s2, unsigned positive, unsigned small_, const char *source);
	void     (*onInterval)(void *baby, unsigned intervalNo);
	void     (*onTick)(void *baby);
	unsigned (*passes)(void *baby, void *s1, void *s2, unsigned positive);
	bool     (*isInfant)(void *baby);
};

struct LearnStats {
	unsigned calls;
	unsigned reinforced;
	unsigned notTrainable;
	unsigned noGoal;
	unsigned cursorSkipped;
	unsigned cursorBeside;
	unsigned held;
	unsigned heldIsPlanSprite;
	unsigned heldOff;
	unsigned hostAbout;
	unsigned hostTarget;
	unsigned hostHeldUp;
	unsigned hostHeld;
	unsigned hostItself;
	unsigned hostPlanDone;
	unsigned hostNotNamed;
	unsigned hostSmall;
	unsigned hostFaults;
	unsigned offeredHeldUp;
	unsigned offeredHeld;
	unsigned offeredNothing;
	unsigned offeredFaults;
	unsigned heldIsSubject;
	unsigned fedState;
	unsigned fedBetweenBites;
	unsigned fedNotRecorded;
	unsigned heldIsFood;
	unsigned foodFaults;
	unsigned noPersonality;
	unsigned faults;
	unsigned bioCalls;
	unsigned inits;
	unsigned noAttitudes;
	unsigned relaxes;
	unsigned dislikesEased;
	unsigned likesFaded;
	unsigned strongLikesFaded;
	unsigned forgetFaults;
	unsigned infantSkipped;
};

bool learn_install(const LearnEnv &env, char *why, unsigned whyCap);

void *learn_slot_value(unsigned slot);

typedef void *(*LearnAbove)(unsigned slot, const void *current);

bool learn_holds(LearnAbove above, char *why, unsigned whyCap);

void learn_state(bool *learningLive, bool *forgettingLive);

void learn_stats(LearnStats *out);

bool learn_with_link(void *s, void (*fn)(void *ctx, const void *link), void *ctx);

bool learn_link_assign(void *link, void *s);

bool learn_teach(void *baby, int goal, void *s1, void *s2, unsigned positive, unsigned small_);

struct LearnPick {
	void       *food;
	int         concept;
	bool        viaState;
	int         state;
	const char *fedWhat;
	void       *host;
	void       *hostAbout;
	const char *hostWhat;
	void       *offered;
	const char *offeredWhat;
};
bool learn_pick(void *self, const void *tok, bool wantFed, bool wantHost, bool wantOffered, LearnPick *out);

void learn_remove(void);
