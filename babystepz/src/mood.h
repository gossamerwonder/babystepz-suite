#pragma once
#include "emotion.h"

#define MOOD_MAX_NAMES   48
#define MOOD_NAME_LEN    48

struct MoodEnv {
	unsigned    vslotIsBaby;
	unsigned    vslotBiorhythm;
	int         bioEnergy;
	int         bioFullness;
	int         bioSickness;
	int         tiredFrom, tiredScale;
	int         hungryFrom, hungryAt;
	unsigned    offOwner;
	unsigned    offBabyGoalManager;
	unsigned    offGoalName;
	unsigned    offGoalIndex;
	unsigned    offGuid;

	bool        fromEmotions;
	bool        fromBody;
	bool        needy;
	int         sickFrom;
	signed char valence[E1_MAX_TYPES];
	int         gain;
	unsigned    halfLife;
	int         bodyWeight;
	int         maxShift;
	const char *playGoals;
	const char *comfortGoals;
	int         dislikeStep;
	int         dislikeLeast;
	int         likeStep;

	unsigned  (*nowMs)(void);
	void      (*log)(const char *fmt, ...);
	void      (*note)(const char *fmt, ...);

	bool        fromDirt;
	int         bioDirt;
	int         dirtyFrom;
	bool      (*dirtOn)(void);
};

struct MoodStats {
	unsigned emotions;
	unsigned emotionsUp, emotionsDown;
	unsigned noValence;
	unsigned emotionsOff;
	unsigned asked;
	unsigned notBaby;
	unsigned noOwner;
	unsigned ownerMismatch;
	unsigned noGoal;
	unsigned indexMismatch;
	unsigned untouched;
	unsigned play, comfort;
	unsigned moved;
	long long termSum;
	unsigned bodyReads;
	unsigned capped;
	unsigned babies;
	unsigned faults;
	unsigned measured;
	int      lowest, highest;
	unsigned dislikes;
	unsigned dislikesLeast;
	unsigned dislikesRefused;
	double   dislikeSum;
	unsigned likes;
	unsigned likesRefused;
	double   likeSum;
	unsigned tempersSet;
	unsigned warmStarts;
	unsigned tempered;
};

struct MoodParts {
	int mood;
	int emotional;
	int body;
	int tired, hunger, sick;
	int energy, fullness, sickness;
	bool needy;
	bool capped;
	int temper;
	int used;
	int dirt, dirtiness;
};

bool mood_install(const MoodEnv &env, char *why, unsigned whyCap);

void mood_on_emotion(void *baby, int type, int strength);

bool mood_disliked(void *baby, double fraction, bool least, double *amount);

bool mood_liked(void *baby, double fraction, double *amount);

bool mood_set_temperament(void *baby, int points);
bool mood_warm_start(void *baby, double emotional);

int  mood_goal_term(void *goalManager, void *goal, int index);

bool mood_of(void *baby, bool create, MoodParts *out);

bool mood_live(void);

int  mood_name_group(const char *name);

void mood_stats(MoodStats *out);

void mood_unseen_names(char *out, unsigned cap);

void mood_remove(void);
